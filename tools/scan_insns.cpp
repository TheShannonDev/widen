// scan_insns: static instruction-family census for ARMv7 native libraries.
//
//   scan_insns <lib.so | app.apk> [--json] [--names]
//
// For an APK every lib/armeabi-v7a/*.so (and lib/armeabi/*.so) is scanned. The tool counts instructions
// per family (VFP, NEON, atomics, coprocessor, direct SVC, ARMv8 AArch32 crypto / CRC / other) and lists
// the instructions the pinned dynarmic fork does NOT cover. "Covered" is decided by running dynarmic's own
// translator on each distinct encoding: an instruction is uncovered when it falls back to the interpreter
// or is translated to an Undefined/Unpredictable/Decode-error exception.
//
// Code discovery: function boundaries come from .ARM.exidx; the ARM/Thumb mode of each function comes from
// .dynsym (Thumb bit) when known and otherwise from decoding the function both ways and keeping the mode with
// the lower share of undecodable words. Literal pools therefore show up as "undecodable"; that bucket is
// reported separately and is not counted as unsupported code. Only code is read: nothing is executed.
//
// --json prints a stable machine-readable report meant to be embedded in the patcher's compatibility report.
#include <algorithm>
#include <csetjmp>
#include <csignal>
#include <unistd.h>
#include <fcntl.h>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <boost/variant/get.hpp>
#include <vector>

#include <mcl/bit/swap.hpp>

#include "dynarmic/frontend/A32/a32_ir_emitter.h"
#include "dynarmic/frontend/A32/a32_location_descriptor.h"
#include "dynarmic/frontend/A32/decoder/arm.h"
#include "dynarmic/frontend/A32/decoder/asimd.h"
#include "dynarmic/frontend/A32/decoder/thumb16.h"
#include "dynarmic/frontend/A32/decoder/thumb32.h"
#include "dynarmic/frontend/A32/decoder/vfp.h"
#include "dynarmic/frontend/A32/translate/a32_translate.h"
#include "dynarmic/frontend/A32/translate/impl/a32_translate_impl.h"
#include "dynarmic/interface/A32/config.h"
#include "dynarmic/ir/basic_block.h"
#include "dynarmic/ir/opcodes.h"
#include "dynarmic/ir/terminal.h"

#include "elf/apk_zip.h"
#include "elf/elf_file.h"

namespace A32 = Dynarmic::A32;
namespace IR = Dynarmic::IR;
using widen::ElfFile;
using V = A32::TranslatorVisitor;

namespace {
bool g_names = false;
int g_diag_fd = 2;  // real stderr (fd 2 is silenced while scanning)

enum class Family { Base, VFP, NEON, Atomic, Coproc, Svc, V8Crypto, V8Crc, V8Other, Div, Barrier, Undecodable };
const char* family_name(Family f) {
  switch (f) {
    case Family::Base: return "BASE";
    case Family::VFP: return "VFP";
    case Family::NEON: return "NEON";
    case Family::Atomic: return "ATOMIC";
    case Family::Coproc: return "COPROCESSOR";
    case Family::Svc: return "SVC_DIRECT";
    case Family::V8Crypto: return "ARMV8_CRYPTO";
    case Family::V8Crc: return "ARMV8_CRC";
    case Family::V8Other: return "ARMV8_OTHER";
    case Family::Div: return "DIV";
    case Family::Barrier: return "BARRIER";
    case Family::Undecodable: return "UNDECODABLE";
  }
  return "?";
}

// ARMv8 AArch32 crypto / PMULL.P64 encodings (derived by assembling with clang; operands masked out).
// ARM values are the raw word; Thumb values use (first halfword << 16 | second halfword).
struct RawPat { const char* name; uint32_t value, mask; };
const RawPat kCryptoArm[] = {
  {"AESE", 0xF3B00300, 0xFFFF1FF1}, {"AESD", 0xF3B00340, 0xFFFF1FF1}, {"AESMC", 0xF3B00380, 0xFFFF1FF1},
  {"AESIMC", 0xF3B003C0, 0xFFFF1FF1}, {"SHA1C", 0xF2000C40, 0xFFF11FF1}, {"SHA1P", 0xF2100C40, 0xFFF11FF1},
  {"SHA1M", 0xF2200C40, 0xFFF11FF1}, {"SHA1H", 0xF3B902C0, 0xFFFF1FF1}, {"SHA1SU0", 0xF2300C40, 0xFFF11FF1},
  {"SHA1SU1", 0xF3BA0380, 0xFFFF1FF1}, {"SHA256H", 0xF3000C40, 0xFFF11FF1}, {"SHA256H2", 0xF3100C40, 0xFFF11FF1},
  {"SHA256SU0", 0xF3BA03C0, 0xFFFF1FF1}, {"SHA256SU1", 0xF3200C40, 0xFFF11FF1}, {"VMULL.P64", 0xF2A00E00, 0xFFB00F50},
};
const RawPat kCryptoThumb[] = {
  {"AESE", 0xFFB00300, 0xFFFF1FF1}, {"AESD", 0xFFB00340, 0xFFFF1FF1}, {"AESMC", 0xFFB00380, 0xFFFF1FF1},
  {"AESIMC", 0xFFB003C0, 0xFFFF1FF1}, {"SHA1C", 0xEF000C40, 0xFFF11FF1}, {"SHA1P", 0xEF100C40, 0xFFF11FF1},
  {"SHA1M", 0xEF200C40, 0xFFF11FF1}, {"SHA1H", 0xFFB902C0, 0xFFFF1FF1}, {"SHA1SU0", 0xEF300C40, 0xFFF11FF1},
  {"SHA1SU1", 0xFFBA0380, 0xFFFF1FF1}, {"SHA256H", 0xFF000C40, 0xFFF11FF1}, {"SHA256H2", 0xFF100C40, 0xFFF11FF1},
  {"SHA256SU0", 0xFFBA03C0, 0xFFFF1FF1}, {"SHA256SU1", 0xFF200C40, 0xFFF11FF1}, {"VMULL.P64", 0xEFA00E00, 0xFFB00F50},
  // The dynarmic fork only has an ARM-mode CRC32 decoder; Thumb CRC32/CRC32C (b/h/w) is matched here.
  {"CRC32", 0xFAC0F080, 0xFFE0F0C0},
};

bool starts_with(const std::string& s, const char* p) { return s.rfind(p, 0) == 0; }

Family family_of_name(const std::string& n, Family source) {
  static const std::set<std::string> atomic = {"LDREX", "STREX", "LDREXB", "STREXB", "LDREXH", "STREXH", "LDREXD",
                                               "STREXD", "CLREX", "SWP", "SWPB"};
  static const std::set<std::string> v8other = {"LDA", "LDAB", "LDAH", "LDAEX", "LDAEXB", "LDAEXH", "LDAEXD", "STL",
                                                "STLB", "STLH", "STLEX", "STLEXB", "STLEXH", "STLEXD", "SEVL", "HLT",
                                                "VSEL", "VMAXNM", "VMINNM", "VRINTN", "VRINTX", "VRINTA", "VRINTZ",
                                                "VRINTM", "VRINTP", "VRINTR", "VCVTA", "VCVTN", "VCVTP", "VCVTM"};
  static const std::set<std::string> coproc = {"CDP", "LDC", "STC", "MCR", "MCRR", "MRC", "MRRC"};
  if (n == "CRC32" || n == "CRC32C") return Family::V8Crc;
  if (starts_with(n, "AES") || starts_with(n, "SHA")) return Family::V8Crypto;
  if (atomic.count(n)) return Family::Atomic;
  if (v8other.count(n)) return Family::V8Other;
  if (coproc.count(n)) return Family::Coproc;
  if (n == "SVC") return Family::Svc;
  if (n == "SDIV" || n == "UDIV") return Family::Div;
  if (n == "DMB" || n == "DSB" || n == "ISB") return Family::Barrier;
  if (source == Family::VFP) return Family::VFP;
  if (source == Family::NEON) return Family::NEON;
  return Family::Base;
}

struct Decoded {
  Family family = Family::Undecodable;
  std::string name;       // matcher name, "?" when undecodable
  unsigned size = 4;      // bytes
  bool decodable = false;
};

bool thumb16(uint16_t first) { return first < 0xE800; }
uint32_t convert_asimd(uint32_t t) {
  if ((t & 0xEF000000) == 0xEF000000) return 0xF2000000 | (((t >> 28) & 1) << 24) | (t & 0x00FFFFFF);
  if ((t & 0xFF000000) == 0xF9000000) return 0xF4000000 | (t & 0x00FFFFFF);
  return 0xF7F0A000;
}
bool maybe_vfp_asimd(uint32_t t) { return (t & 0xEC000000) == 0xEC000000 || (t & 0xFF100000) == 0xF9000000; }

// `raw` is the little-endian memory word at the instruction address (Thumb: first halfword in the low half).
Decoded decode(bool thumb, uint32_t raw) {
  Decoded d;
  auto set = [&](const char* n, Family src) {
    d.name = n; d.family = family_of_name(n, src); d.decodable = true;
  };
  if (!thumb) {
    d.size = 4;
    for (auto& p : kCryptoArm)
      if ((raw & p.mask) == p.value) { d.name = p.name; d.family = Family::V8Crypto; d.decodable = true; return d; }
    if (auto m = A32::DecodeVFP<V>(raw)) set(m->get().GetName(), Family::VFP);
    else if (auto m2 = A32::DecodeASIMD<V>(raw)) set(m2->get().GetName(), Family::NEON);
    else if (auto m3 = A32::DecodeArm<V>(raw)) set(m3->get().GetName(), Family::Base);
    else d.name = "?";
    return d;
  }
  uint16_t first = static_cast<uint16_t>(raw);
  if (thumb16(first)) {
    d.size = 2;
    if (auto m = A32::DecodeThumb16<V>(first)) set(m->get().GetName(), Family::Base);
    else d.name = "?";
    return d;
  }
  d.size = 4;
  uint32_t t = mcl::bit::swap_halves_32(raw);  // first halfword high
  for (auto& p : kCryptoThumb)
    if ((t & p.mask) == p.value) {
      d.name = p.name;
      d.family = std::strcmp(p.name, "CRC32") == 0 ? Family::V8Crc : Family::V8Crypto;
      d.decodable = true;
      return d;
    }
  if (maybe_vfp_asimd(t)) {
    if (auto m = A32::DecodeVFP<V>(t)) { set(m->get().GetName(), Family::VFP); return d; }
    uint32_t c = convert_asimd(t);
    if (auto m = A32::DecodeASIMD<V>(c)) { set(m->get().GetName(), Family::NEON); return d; }
  }
  if (auto m = A32::DecodeThumb32<V>(t)) set(m->get().GetName(), Family::Base);
  else d.name = "?";
  return d;
}

// Does dynarmic's translator handle this instruction (no interpreter fallback, no undefined/unpredictable)?
enum class Cover { Yes, Interpret, Undefined, Unpredictable, DecodeError, Assertion };
const char* cover_reason(Cover c) {
  switch (c) {
    case Cover::Yes: return "covered";
    case Cover::Interpret: return "interpreter-fallback";
    case Cover::Undefined: return "undefined";
    case Cover::Unpredictable: return "unpredictable";
    case Cover::DecodeError: return "decode-error";
    case Cover::Assertion: return "translator-assertion";
  }
  return "?";
}

// Some encodings (e.g. unpredictable forms that name PC) trip an ASSERT inside dynarmic's translator, which
// would abort a real run. Catch the SIGABRT per instruction and report it as "translator-assertion".
sigjmp_buf g_abort_jmp;
volatile sig_atomic_t g_in_translate = 0;
void on_abort(int) { if (g_in_translate) siglongjmp(g_abort_jmp, 1); signal(SIGABRT, SIG_DFL); raise(SIGABRT); }

Cover translate_cover_unguarded(bool thumb, uint32_t raw);

Cover translate_cover(bool thumb, uint32_t raw) {
  if (sigsetjmp(g_abort_jmp, 1)) { g_in_translate = 0; return Cover::Assertion; }
  g_in_translate = 1;
  Cover c = translate_cover_unguarded(thumb, raw);
  g_in_translate = 0;
  return c;
}

Cover translate_cover_unguarded(bool thumb, uint32_t raw) {
  A32::PSR cpsr;
  cpsr.T(thumb);
  A32::LocationDescriptor loc{0x1000, cpsr, A32::FPSCR{}};
  IR::Block block{loc};
  A32::TranslateSingleInstruction(block, loc, raw);
  if (block.HasTerminal()) {
    IR::Terminal term = block.GetTerminal();
    if (boost::get<IR::Term::Interpret>(&term)) return Cover::Interpret;
  }
  for (const auto& inst : block) {
    if (inst.GetOpcode() != IR::Opcode::A32ExceptionRaised) continue;
    switch (static_cast<A32::Exception>(inst.GetArg(1).GetU64())) {
      case A32::Exception::UndefinedInstruction: return Cover::Undefined;
      case A32::Exception::UnpredictableInstruction: return Cover::Unpredictable;
      case A32::Exception::DecodeError: return Cover::DecodeError;
      default: break;  // BKPT, hints, ... are fine
    }
  }
  return Cover::Yes;
}

struct Func { uint32_t start, end; bool thumb; bool known; bool ambiguous; };

struct Stats {
  uint64_t total = 0;
  std::map<Family, uint64_t> by_family;
  struct Unsup { std::string name; Family family; bool thumb; Cover why; uint64_t count = 0, functions = 0; uint32_t addr = 0, raw = 0; uint32_t last_func = ~0u; };
  std::map<std::string, Unsup> unsupported;   // key: mode + name + reason
  uint64_t undecodable = 0;
  std::vector<std::pair<uint32_t, uint32_t>> undecodable_samples;
  struct Cop { std::string op; unsigned cp, opc1, crn, crm, opc2; uint64_t count = 0; };
  std::map<std::string, Cop> coproc;
  std::map<unsigned, uint64_t> svc_imm;
  struct NameStat { Family family; Cover cover; uint64_t count = 0; };
  std::map<std::string, NameStat> names;      // "A:NAME" / "T:NAME"; filled for every decodable instruction
  uint64_t pool_words = 0, validated = 0, validated_ok = 0;
  uint64_t functions = 0, thumb_funcs = 0, arm_funcs = 0, ambiguous_funcs = 0, known_mode_funcs = 0;
  uint64_t scanned_bytes = 0, exec_bytes = 0;
};

std::string hex(uint32_t v) { char b[16]; std::snprintf(b, sizeof b, "0x%08x", v); return b; }

struct Report { std::string lib; Stats st; };

Report scan_library(const std::string& lib_name, std::vector<uint8_t> bytes) {
  ElfFile elf(std::move(bytes));
  Report rep;
  rep.lib = lib_name;
  Stats& st = rep.st;

  // Executable file-backed bytes by vaddr.
  struct Seg { uint32_t vaddr, size; const uint8_t* data; };
  std::vector<Seg> exec;
  for (auto& s : elf.segments)
    if (s.flags & 1 /*PF_X*/) { exec.push_back({s.vaddr, s.filesz, elf.data().data() + s.offset}); }
  for (auto& s : exec) {
    uint32_t end = s.vaddr + s.size;
    if (elf.text_end > s.vaddr && elf.text_end < end) end = elf.text_end;
    else if (!elf.text_end && elf.exidx_vaddr > s.vaddr && elf.exidx_vaddr < end) end = elf.exidx_vaddr;
    st.exec_bytes += end - s.vaddr;  // bytes of code, not of the whole segment
  }
  auto read32 = [&](uint32_t addr, uint32_t& out) -> bool {
    for (auto& s : exec)
      if (addr >= s.vaddr && addr + 4 <= s.vaddr + s.size) { std::memcpy(&out, s.data + (addr - s.vaddr), 4); return true; }
    return false;
  };
  auto read16 = [&](uint32_t addr, uint16_t& out) -> bool {
    for (auto& s : exec)
      if (addr >= s.vaddr && addr + 2 <= s.vaddr + s.size) { std::memcpy(&out, s.data + (addr - s.vaddr), 2); return true; }
    return false;
  };
  // The executable segment also holds .ARM.extab / .ARM.exidx / .rodata. Code ends at the end of .text when
  // section headers exist, otherwise at the start of .ARM.exidx (extab and rodata come after the code).
  auto exec_end = [&](uint32_t addr) -> uint32_t {
    for (auto& s : exec)
      if (addr >= s.vaddr && addr < s.vaddr + s.size) {
        uint32_t end = s.vaddr + s.size;
        if (elf.text_end > addr && elf.text_end < end) end = elf.text_end;
        else if (!elf.text_end && elf.exidx_vaddr > addr && elf.exidx_vaddr < end) end = elf.exidx_vaddr;
        return end;
      }
    return addr;
  };

  // Known-mode function starts from .dynsym (bit 0 = Thumb).
  std::map<uint32_t, bool> sym_mode;
  for (auto& s : elf.symbols)
    if (!s.undefined() && s.type == 2 /*STT_FUNC*/) sym_mode[s.value & ~1u] = (s.value & 1) != 0;

  // Function starts from .ARM.exidx (prel31 offsets).
  std::vector<uint32_t> starts;
  if (elf.exidx_size) {
    const uint8_t* ex = elf.at_vaddr(elf.exidx_vaddr, elf.exidx_size);
    for (uint32_t i = 0; i + 8 <= elf.exidx_size; i += 8) {
      int32_t off; std::memcpy(&off, ex + i, 4);
      off = (off << 1) >> 1;  // sign-extend prel31
      starts.push_back(elf.exidx_vaddr + i + off);
    }
  }
  for (auto& [a, m] : sym_mode) starts.push_back(a);
  std::sort(starts.begin(), starts.end());
  starts.erase(std::unique(starts.begin(), starts.end()), starts.end());
  std::vector<Func> funcs;
  for (size_t i = 0; i < starts.size(); ++i) {
    uint32_t a = starts[i];
    uint32_t limit = exec_end(a);
    if (limit == a) continue;  // not in an executable segment
    uint32_t e = (i + 1 < starts.size()) ? std::min(starts[i + 1], limit) : limit;
    if (e > a) funcs.push_back({a, e, false, false, false});
  }

  std::map<std::pair<bool, uint32_t>, Cover> cover_cache;
  auto cover_of = [&](bool thumb, uint32_t raw) {
    auto it = cover_cache.find({thumb, raw});
    if (it != cover_cache.end()) return it->second;
    Cover c = translate_cover(thumb, raw);
    cover_cache[{thumb, raw}] = c;
    return c;
  };

  // Literal-pool words referenced by LDR/VLDR (literal): data, not code. Found by a first decode pass.
  auto pool_targets = [&](const Func& f, bool thumb) {
    std::set<uint32_t> pools;
    uint32_t a = f.start;
    while (a < f.end) {
      uint32_t raw = 0;
      if (thumb) {
        uint16_t h1;
        if (!read16(a, h1)) break;
        raw = h1;
        if (!thumb16(h1)) { uint16_t h2; if (!read16(a + 2, h2)) break; raw |= static_cast<uint32_t>(h2) << 16; }
        uint32_t base = (a + 4) & ~3u;
        if (thumb16(h1)) {
          if ((h1 & 0xF800) == 0x4800) pools.insert(base + (h1 & 0xFF) * 4);
          a += 2;
        } else {
          uint16_t h2 = raw >> 16;
          if ((h1 & 0xFF7F) == 0xF85F || (h1 & 0xFF7F) == 0xF81F || (h1 & 0xFF7F) == 0xF83F ||
              (h1 & 0xFF7F) == 0xF91F || (h1 & 0xFF7F) == 0xF93F) {
            uint32_t imm = h2 & 0xFFF;
            pools.insert((h1 & 0x80) ? base + imm : base - imm);
          } else if ((h1 & 0xFF7F) == 0xED1F) {
            uint32_t imm = (h2 & 0xFF) * 4;
            pools.insert((h1 & 0x80) ? base + imm : base - imm);
          }
          a += 4;
        }
      } else {
        if (!read32(a, raw)) break;
        uint32_t base = a + 8;
        if ((raw & 0x0E5F0000) == 0x041F0000 && (raw & 0x01000000)) {  // LDR/LDRB (literal), P=1, W=0
          uint32_t imm = raw & 0xFFF;
          pools.insert((raw & 0x00800000) ? base + imm : base - imm);
        } else if ((raw & 0x0F7F0E00) == 0x0D1F0A00) {                 // VLDR (literal)
          uint32_t imm = (raw & 0xFF) * 4;
          pools.insert((raw & 0x00800000) ? base + imm : base - imm);
        }
        a += 4;
      }
    }
    return pools;
  };

  // Walk a function in one mode; calls `fn(addr, raw, Decoded)`. Words in `pools` are skipped.
  auto walk = [&](const Func& f, bool thumb, const std::set<uint32_t>& pools, auto&& fn) {
    uint32_t a = f.start;
    while (a < f.end) {
      if (pools.count(a & ~3u)) { a = (a & ~3u) + 4; continue; }
      uint32_t raw = 0;
      if (thumb) {
        uint16_t h1;
        if (!read16(a, h1)) break;
        raw = h1;
        if (!thumb16(h1)) { uint16_t h2; if (!read16(a + 2, h2)) break; raw |= static_cast<uint32_t>(h2) << 16; }
      } else if (!read32(a, raw)) break;
      Decoded d = decode(thumb, raw);
      if (a + d.size > f.end && thumb) break;
      fn(a, raw, d);
      a += d.size;
    }
  };

  // Mode inference. Compiler-generated code in the right mode has (almost) no undecodable words, direct
  // SVCs, coprocessor accesses or instructions dynarmic refuses; in the wrong mode it is full of them.
  auto infer = [&](const Func& f) {
    uint64_t bad[2] = {0, 0}, n[2] = {0, 0};
    for (int m = 0; m < 2; ++m) {
      auto pools = pool_targets(f, m == 1);
      walk(f, m == 1, pools, [&](uint32_t, uint32_t raw, const Decoded& d) {
        ++n[m];
        if (!d.decodable || d.family == Family::Svc || d.family == Family::Coproc || cover_of(m == 1, raw) != Cover::Yes) ++bad[m];
      });
    }
    double r_arm = n[0] ? double(bad[0]) / n[0] : 1.0, r_thumb = n[1] ? double(bad[1]) / n[1] : 1.0;
    return std::make_pair(r_thumb <= r_arm, std::abs(r_thumb - r_arm) < 0.05);
  };
  // Phase 1: decode every function both ways. Phase 2: an ambiguous function (both modes look equally
  // plausible, typical for very short functions) takes the mode of the nearest unambiguous neighbour, because
  // functions of one compilation unit are laid out together and share a mode. Symbols are ground truth.
  std::vector<std::pair<bool, bool>> inferred(funcs.size());
  for (size_t i = 0; i < funcs.size(); ++i) inferred[i] = infer(funcs[i]);
  std::vector<bool> smoothed(funcs.size());
  for (size_t i = 0; i < funcs.size(); ++i) {
    smoothed[i] = inferred[i].first;
    if (!inferred[i].second) continue;
    for (size_t d = 1; d < 64; ++d) {
      if (i >= d && !inferred[i - d].second) { smoothed[i] = inferred[i - d].first; break; }
      if (i + d < funcs.size() && !inferred[i + d].second) { smoothed[i] = inferred[i + d].first; break; }
    }
  }
  for (size_t i = 0; i < funcs.size(); ++i) {
    Func& f = funcs[i];
    auto it = sym_mode.find(f.start);
    if (it != sym_mode.end()) {
      ++st.validated;
      if (smoothed[i] == it->second) ++st.validated_ok;
      else if (g_names) dprintf(g_diag_fd, "mode-mismatch @0x%x size=%u truth=%s\n", f.start, f.end - f.start, it->second ? "thumb" : "arm");
      f.thumb = it->second; f.known = true;
    } else {
      f.thumb = smoothed[i];
      f.ambiguous = inferred[i].second;
    }
  }

  for (auto& f : funcs) {
    ++st.functions;
    (f.thumb ? st.thumb_funcs : st.arm_funcs)++;
    if (f.known) ++st.known_mode_funcs;
    if (f.ambiguous) ++st.ambiguous_funcs;
    st.scanned_bytes += f.end - f.start;
    auto pools = pool_targets(f, f.thumb);
    st.pool_words += pools.size();
    walk(f, f.thumb, pools, [&](uint32_t a, uint32_t raw, const Decoded& d) {
      ++st.total;
      if (!d.decodable) {
        ++st.undecodable;
        ++st.by_family[Family::Undecodable];
        if (st.undecodable_samples.size() < 8) st.undecodable_samples.push_back({a, raw});
        return;
      }
      ++st.by_family[d.family];
      if (d.family == Family::Svc) {
        unsigned imm = f.thumb ? (raw & 0xFF) : (raw & 0xFFFFFF);
        ++st.svc_imm[imm];
      }
      if (d.family == Family::Coproc) {
        // Only the fields needed to judge support: coprocessor number and (for MRC/MCR) register selectors.
        unsigned cp, opc1 = 0, crn = 0, crm = 0, opc2 = 0;
        uint32_t t = f.thumb ? mcl::bit::swap_halves_32(raw) : raw;
        cp = (t >> 8) & 0xF;
        if (d.name == "MRC" || d.name == "MCR") { opc1 = (t >> 21) & 7; crn = (t >> 16) & 0xF; crm = t & 0xF; opc2 = (t >> 5) & 7; }
        char key[96];
        std::snprintf(key, sizeof key, "%s p%u %u c%u c%u %u", d.name.c_str(), cp, opc1, crn, crm, opc2);
        auto& c = st.coproc[key];
        c.op = d.name; c.cp = cp; c.opc1 = opc1; c.crn = crn; c.crm = crm; c.opc2 = opc2; ++c.count;
      }
      Cover cv = cover_of(f.thumb, raw);
      {
        auto& ns = st.names[std::string(f.thumb ? "T:" : "A:") + d.name];
        if (ns.count == 0) { ns.family = d.family; ns.cover = cv; }
        ++ns.count;
      }
      if (cv != Cover::Yes) {
        std::string k = std::string(f.thumb ? "T:" : "A:") + d.name + ":" + cover_reason(cv);
        auto& u = st.unsupported[k];
        if (u.count == 0) { u.name = d.name; u.family = d.family; u.thumb = f.thumb; u.why = cv; u.addr = a; u.raw = raw; }
        ++u.count;
        if (u.last_func != f.start) { ++u.functions; u.last_func = f.start; }
      }
    });
  }
  return rep;
}

// ----------------------------------------------------------------------------------- output

std::string json_str(const std::string& s) {
  std::string o = "\"";
  for (char c : s) { if (c == '"' || c == '\\') o += '\\'; o += c; }
  return o + "\"";
}

bool widen_supports_cp15(const Stats::Cop& c) {
  // CP15 TPIDRURW/TPIDRURO reads/writes (c13,c0,{2,3}) are implemented in the CPU backend.
  return c.cp == 15 && c.opc1 == 0 && c.crn == 13 && c.crm == 0 && (c.opc2 == 2 || c.opc2 == 3) &&
         (c.op == "MRC" || c.op == "MCR");
}

void print_json(const std::vector<Report>& reps) {
  std::printf("{\"schema\":1,\"tool\":\"scan_insns\",\"libs\":[");
  for (size_t i = 0; i < reps.size(); ++i) {
    const Stats& s = reps[i].st;
    std::printf("%s{\"name\":%s,\"instructions\":%llu,\"functions\":%llu,\"thumb_functions\":%llu,\"arm_functions\":%llu,"
                "\"mode_known_from_symbols\":%llu,\"mode_ambiguous\":%llu,\"literal_pool_words_skipped\":%llu,\"exec_bytes\":%llu,\"scanned_bytes\":%llu,",
                i ? "," : "", json_str(reps[i].lib).c_str(), (unsigned long long)s.total, (unsigned long long)s.functions,
                (unsigned long long)s.thumb_funcs, (unsigned long long)s.arm_funcs, (unsigned long long)s.known_mode_funcs,
                (unsigned long long)s.ambiguous_funcs, (unsigned long long)s.pool_words, (unsigned long long)s.exec_bytes, (unsigned long long)s.scanned_bytes);
    std::printf("\"families\":{");
    bool first = true;
    for (Family f : {Family::Base, Family::VFP, Family::NEON, Family::Atomic, Family::Coproc, Family::Svc, Family::V8Crypto,
                     Family::V8Crc, Family::V8Other, Family::Div, Family::Barrier, Family::Undecodable}) {
      auto it = s.by_family.find(f);
      std::printf("%s\"%s\":%llu", first ? "" : ",", family_name(f), (unsigned long long)(it == s.by_family.end() ? 0 : it->second));
      first = false;
    }
    std::printf("},\"unsupported_by_dynarmic\":[");
    first = true;
    for (auto& [k, u] : s.unsupported) {
      std::printf("%s{\"name\":%s,\"family\":\"%s\",\"mode\":\"%s\",\"reason\":\"%s\",\"count\":%llu,\"functions\":%llu,\"example_addr\":\"%s\",\"example_encoding\":\"%s\"}",
                  first ? "" : ",", json_str(u.name).c_str(), family_name(u.family), u.thumb ? "thumb" : "arm", cover_reason(u.why),
                  (unsigned long long)u.count, (unsigned long long)u.functions, hex(u.addr).c_str(), hex(u.raw).c_str());
      first = false;
    }
    std::printf("],\"coprocessor_accesses\":[");
    first = true;
    for (auto& [k, c] : s.coproc) {
      std::printf("%s{\"op\":\"%s\",\"cp\":%u,\"opc1\":%u,\"crn\":%u,\"crm\":%u,\"opc2\":%u,\"count\":%llu,\"supported_by_widen\":%s}",
                  first ? "" : ",", c.op.c_str(), c.cp, c.opc1, c.crn, c.crm, c.opc2, (unsigned long long)c.count,
                  widen_supports_cp15(c) ? "true" : "false");
      first = false;
    }
    std::printf("],\"svc_direct\":[");
    first = true;
    for (auto& [imm, n] : s.svc_imm) { std::printf("%s{\"imm\":%u,\"count\":%llu}", first ? "" : ",", imm, (unsigned long long)n); first = false; }
    std::printf("],\"undecodable_samples\":[");
    for (size_t k = 0; k < s.undecodable_samples.size(); ++k)
      std::printf("%s{\"addr\":\"%s\",\"word\":\"%s\"}", k ? "," : "", hex(s.undecodable_samples[k].first).c_str(), hex(s.undecodable_samples[k].second).c_str());
    std::printf("]}");
  }
  std::printf("]}\n");
}

void print_text(const std::vector<Report>& reps) {
  for (auto& r : reps) {
    const Stats& s = r.st;
    std::printf("== %s\n", r.lib.c_str());
    if (g_names)
      std::printf("   mode heuristic vs symbol-known functions: %llu/%llu agree\n", (unsigned long long)s.validated_ok, (unsigned long long)s.validated);
    std::printf("   %llu instructions in %llu functions (%llu Thumb, %llu ARM; mode from symbols: %llu, ambiguous: %llu); "
                "scanned %llu of %llu executable bytes\n",
                (unsigned long long)s.total, (unsigned long long)s.functions, (unsigned long long)s.thumb_funcs,
                (unsigned long long)s.arm_funcs, (unsigned long long)s.known_mode_funcs, (unsigned long long)s.ambiguous_funcs,
                (unsigned long long)s.scanned_bytes, (unsigned long long)s.exec_bytes);
    for (Family f : {Family::Base, Family::VFP, Family::NEON, Family::Atomic, Family::Coproc, Family::Svc, Family::V8Crypto,
                     Family::V8Crc, Family::V8Other, Family::Div, Family::Barrier, Family::Undecodable}) {
      auto it = s.by_family.find(f);
      std::printf("   %-13s %10llu\n", family_name(f), (unsigned long long)(it == s.by_family.end() ? 0 : it->second));
    }
    if (s.unsupported.empty()) std::printf("   not covered by dynarmic: none\n");
    else {
      std::printf("   NOT covered by dynarmic:\n");
      for (auto& [k, u] : s.unsupported)
        std::printf("     %-10s %-5s %-22s x%-6llu in %llu funcs, e.g. %s: %s\n", u.name.c_str(), u.thumb ? "thumb" : "arm", cover_reason(u.why),
                    (unsigned long long)u.count, (unsigned long long)u.functions, hex(u.addr).c_str(), hex(u.raw).c_str());
    }
    if (g_names)
      for (auto& [k, n] : s.names)
        std::printf("   name %-14s %-13s %-22s x%llu\n", k.c_str(), family_name(n.family), cover_reason(n.cover), (unsigned long long)n.count);
    for (auto& [k, c] : s.coproc)
      std::printf("   coprocessor: %s p%u opc1=%u c%u c%u opc2=%u x%llu  widen: %s\n", c.op.c_str(), c.cp, c.opc1, c.crn, c.crm, c.opc2,
                  (unsigned long long)c.count, widen_supports_cp15(c) ? "supported" : "NOT implemented");
    for (auto& [imm, n] : s.svc_imm) std::printf("   direct svc #%u x%llu\n", imm, (unsigned long long)n);
  }
}

}  // namespace

// Developer aid: scan_insns --ir arm|thumb 0xWORD  dumps the IR dynarmic produces for one instruction.
int dump_ir(int argc, char** argv) {
  if (argc < 4) return 2;
  bool thumb = std::string(argv[2]) == "thumb";
  uint32_t raw = static_cast<uint32_t>(std::strtoul(argv[3], nullptr, 0));
  A32::PSR cpsr;
  cpsr.T(thumb);
  A32::LocationDescriptor loc{0x1000, cpsr, A32::FPSCR{}};
  IR::Block block{loc};
  A32::TranslateSingleInstruction(block, loc, raw);
  std::printf("%s\n", IR::DumpBlock(block).c_str());
  return 0;
}

int main(int argc, char** argv) {
  if (argc >= 2 && std::string(argv[1]) == "--ir") return dump_ir(argc, argv);
  struct sigaction sa{};
  sa.sa_handler = on_abort;
  sigaction(SIGABRT, &sa, nullptr);
  if (argc < 2) { std::fprintf(stderr, "usage: scan_insns <lib.so | app.apk> [--json]\n"); return 2; }
  bool json = false;
  for (int i = 2; i < argc; ++i) {
    if (std::string(argv[i]) == "--json") json = true;
    else if (std::string(argv[i]) == "--names") g_names = true;
  }
  std::string path = argv[1];
  std::vector<Report> reps;
  int saved_err = dup(2);
  g_diag_fd = saved_err;
  int devnull = open("/dev/null", O_WRONLY);
  try {
    dup2(devnull, 2);  // dynarmic prints "assertion failed" for each trapped assertion
    bool is_apk = path.size() > 4 && (path.compare(path.size() - 4, 4, ".apk") == 0);
    if (is_apk) {
      widen::ZipArchive zip(path);
      for (auto& n : zip.names()) {
        bool abi = n.rfind("lib/armeabi-v7a/", 0) == 0 || n.rfind("lib/armeabi/", 0) == 0;
        if (!abi || n.size() < 4 || n.compare(n.size() - 3, 3, ".so") != 0) continue;
        reps.push_back(scan_library(n.substr(n.rfind('/') + 1), zip.read(n)));
      }
      if (reps.empty()) throw widen::ElfError("no armeabi-v7a libraries in the APK");
    } else {
      std::ifstream f(path, std::ios::binary);
      if (!f) throw widen::ElfError("cannot open " + path);
      std::vector<uint8_t> d((std::istreambuf_iterator<char>(f)), {});
      reps.push_back(scan_library(path.substr(path.rfind('/') + 1), std::move(d)));
    }
  } catch (const std::exception& e) {
    dup2(saved_err, 2);
    std::fprintf(stderr, "error: %s\n", e.what());
    return 1;
  }
  dup2(saved_err, 2);
  json ? print_json(reps) : print_text(reps);
  return 0;
}
