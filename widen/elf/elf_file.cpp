#include "elf/elf_file.h"

#include <elf.h>

#include <cstring>

namespace widen {
namespace {

// Dynamic tags not in <elf.h> on every libc.
constexpr uint32_t DT_ANDROID_REL_ = 0x6000000f;
constexpr uint32_t DT_ANDROID_RELA_ = 0x60000010;
constexpr uint32_t DT_RELR_ = 36;
constexpr uint32_t DT_GNU_HASH_ = 0x6ffffef5;

template <typename T>
const T* span_at(const std::vector<uint8_t>& d, uint64_t off, uint64_t count = 1) {
  if (off + sizeof(T) * count > d.size()) throw ElfError("ELF: structure outside the file");
  return reinterpret_cast<const T*>(d.data() + off);
}

}  // namespace

ElfFile::ElfFile(std::vector<uint8_t> data) : data_(std::move(data)) { parse(); }

const uint8_t* ElfFile::at_vaddr(uint32_t vaddr, uint32_t len) const {
  for (auto& s : segments) {
    if (vaddr >= s.vaddr && static_cast<uint64_t>(vaddr) + len <= static_cast<uint64_t>(s.vaddr) + s.filesz) {
      uint64_t off = static_cast<uint64_t>(s.offset) + (vaddr - s.vaddr);
      if (off + len > data_.size()) throw ElfError("ELF: segment outside the file");
      return data_.data() + off;
    }
  }
  throw ElfError("ELF: address 0x" + std::to_string(vaddr) + " not file-backed");
}

void ElfFile::parse() {
  auto* eh = span_at<Elf32_Ehdr>(data_, 0);
  if (std::memcmp(eh->e_ident, ELFMAG, SELFMAG) != 0) throw ElfError("not an ELF file");
  if (eh->e_ident[EI_CLASS] != ELFCLASS32 || eh->e_ident[EI_DATA] != ELFDATA2LSB)
    throw ElfError("not a 32-bit little-endian ELF");
  if (eh->e_machine != EM_ARM) throw ElfError("not an ARM ELF");
  if (eh->e_type != ET_DYN) throw ElfError("not a shared object (ET_DYN)");
  if (eh->e_phentsize != sizeof(Elf32_Phdr)) throw ElfError("bad program header size");
  auto* ph = span_at<Elf32_Phdr>(data_, eh->e_phoff, eh->e_phnum);

  uint32_t dyn_off = 0, dyn_sz = 0;
  uint64_t lo = ~0ull, hi = 0;
  for (int i = 0; i < eh->e_phnum; ++i) {
    const Elf32_Phdr& p = ph[i];
    if (p.p_type == PT_LOAD) {
      if (p.p_filesz > p.p_memsz) throw ElfError("PT_LOAD filesz > memsz");
      span_at<uint8_t>(data_, p.p_offset, p.p_filesz);
      segments.push_back({p.p_vaddr, p.p_memsz, p.p_offset, p.p_filesz, p.p_flags, p.p_align});
      lo = std::min<uint64_t>(lo, p.p_vaddr & ~0xFFFull);
      hi = std::max<uint64_t>(hi, (uint64_t(p.p_vaddr) + p.p_memsz + 0xFFF) & ~0xFFFull);
    } else if (p.p_type == PT_DYNAMIC) {
      dyn_off = p.p_offset;
      dyn_sz = p.p_filesz;
      entry_dynamic = p.p_vaddr;
    } else if (p.p_type == 0x70000001 /* PT_ARM_EXIDX */) {
      exidx_vaddr = p.p_vaddr;
      exidx_size = p.p_filesz;
    } else if (p.p_type == PT_TLS) {
      tls = {true, p.p_vaddr, p.p_filesz, p.p_memsz, p.p_align ? p.p_align : 1};
    }
  }
  if (segments.empty() || hi > 0xFFFF0000ull) throw ElfError("no loadable segments / span too large");
  min_vaddr = static_cast<uint32_t>(lo);
  max_vaddr = static_cast<uint32_t>(hi);
  if (!dyn_sz) throw ElfError("no PT_DYNAMIC");

  // Optional: section headers (may be stripped). Only used to find where code ends inside the
  // executable segment, which also holds .ARM.extab / .rodata.
  if (eh->e_shoff && eh->e_shentsize == sizeof(Elf32_Shdr) && eh->e_shnum && eh->e_shstrndx < eh->e_shnum &&
      eh->e_shoff + uint64_t(eh->e_shnum) * sizeof(Elf32_Shdr) <= data_.size()) {
    auto* sh = reinterpret_cast<const Elf32_Shdr*>(data_.data() + eh->e_shoff);
    const Elf32_Shdr& strsec = sh[eh->e_shstrndx];
    if (strsec.sh_offset + uint64_t(strsec.sh_size) <= data_.size()) {
      const char* names = reinterpret_cast<const char*>(data_.data() + strsec.sh_offset);
      for (int i = 0; i < eh->e_shnum; ++i) {
        if (sh[i].sh_name >= strsec.sh_size) continue;
        if (std::strncmp(names + sh[i].sh_name, ".text", strsec.sh_size - sh[i].sh_name) == 0 && sh[i].sh_type == SHT_PROGBITS)
          text_end = sh[i].sh_addr + sh[i].sh_size;
      }
    }
  }

  uint32_t symtab = 0, strtab = 0, strsz = 0, hash = 0, gnu_hash = 0;
  uint32_t rel = 0, relsz = 0, jmprel = 0, pltrelsz = 0, pltrel = DT_REL;
  std::vector<uint32_t> needed_off;
  uint32_t soname_off = ~0u;
  const Elf32_Dyn* dyn = span_at<Elf32_Dyn>(data_, dyn_off, dyn_sz / sizeof(Elf32_Dyn));
  for (size_t i = 0; i < dyn_sz / sizeof(Elf32_Dyn) && dyn[i].d_tag != DT_NULL; ++i) {
    uint32_t v = dyn[i].d_un.d_val;
    switch (static_cast<uint32_t>(dyn[i].d_tag)) {
      case DT_NEEDED: needed_off.push_back(v); break;
      case DT_SONAME: soname_off = v; break;
      case DT_SYMTAB: symtab = v; break;
      case DT_STRTAB: strtab = v; break;
      case DT_STRSZ: strsz = v; break;
      case DT_HASH: hash = v; break;
      case DT_GNU_HASH_: gnu_hash = v; break;
      case DT_REL: rel = v; break;
      case DT_RELSZ: relsz = v; break;
      case DT_JMPREL: jmprel = v; break;
      case DT_PLTRELSZ: pltrelsz = v; break;
      case DT_PLTREL: pltrel = v; break;
      case DT_INIT: init = v; break;
      case DT_FINI: fini = v; break;
      case DT_INIT_ARRAY: init_array = v; break;
      case DT_INIT_ARRAYSZ: init_array_sz = v; break;
      case DT_FINI_ARRAY: fini_array = v; break;
      case DT_FINI_ARRAYSZ: fini_array_sz = v; break;
      case DT_RELA: if (v) throw ElfError("DT_RELA relocations are not supported (ARM uses REL)"); break;
      case DT_ANDROID_REL_: case DT_ANDROID_RELA_:
        throw ElfError("Android packed relocations are not supported yet");
      case DT_RELR_: throw ElfError("DT_RELR relocations are not supported yet");
      case DT_TEXTREL: has_textrel = true; break;
      default: break;
    }
  }
  if (!symtab || !strtab) throw ElfError("missing DT_SYMTAB/DT_STRTAB");
  if (pltrel != DT_REL) throw ElfError("DT_PLTREL is not REL");

  auto str_at = [&](uint32_t off) -> std::string {
    if (off >= strsz) throw ElfError("string offset outside DT_STRSZ");
    const char* s = reinterpret_cast<const char*>(at_vaddr(strtab + off, 1));
    uint32_t max = strsz - off, n = 0;
    // The string must lie inside the file-backed part of its segment.
    while (n < max && s[n]) ++n;
    if (n == max) throw ElfError("unterminated string");
    return std::string(s, n);
  };
  for (auto o : needed_off) needed.push_back(str_at(o));
  if (soname_off != ~0u) soname = str_at(soname_off);

  // Symbol count: from DT_HASH.nchain, or by walking DT_GNU_HASH.
  uint32_t nsyms = 0;
  if (hash) {
    nsyms = reinterpret_cast<const uint32_t*>(at_vaddr(hash, 8))[1];
  } else if (gnu_hash) {
    auto* h = reinterpret_cast<const uint32_t*>(at_vaddr(gnu_hash, 16));
    uint32_t nbuckets = h[0], symoffset = h[1], bloom = h[2];
    const uint32_t* buckets = reinterpret_cast<const uint32_t*>(at_vaddr(gnu_hash + 16 + bloom * 4, nbuckets * 4));
    uint32_t last = 0;
    for (uint32_t i = 0; i < nbuckets; ++i) last = std::max(last, buckets[i]);
    if (last < symoffset) {
      nsyms = symoffset;
    } else {
      uint32_t chain_base = gnu_hash + 16 + bloom * 4 + nbuckets * 4;
      for (;;) {
        uint32_t v = *reinterpret_cast<const uint32_t*>(at_vaddr(chain_base + (last - symoffset) * 4, 4));
        ++last;
        if (v & 1) break;
      }
      nsyms = last;
    }
  } else {
    throw ElfError("no DT_HASH or DT_GNU_HASH");
  }
  if (nsyms > (1u << 20)) throw ElfError("implausible symbol count");
  auto* syms = reinterpret_cast<const Elf32_Sym*>(at_vaddr(symtab, nsyms * sizeof(Elf32_Sym)));
  symbols.reserve(nsyms);
  for (uint32_t i = 0; i < nsyms; ++i) {
    ElfSym s;
    s.name = syms[i].st_name ? str_at(syms[i].st_name) : std::string();
    s.value = syms[i].st_value;
    s.size = syms[i].st_size;
    s.type = ELF32_ST_TYPE(syms[i].st_info);
    s.bind = ELF32_ST_BIND(syms[i].st_info);
    s.shndx = syms[i].st_shndx;
    symbols.push_back(std::move(s));
  }

  auto read_rel = [&](uint32_t addr, uint32_t sz) {
    if (!sz) return;
    if (sz % sizeof(Elf32_Rel)) throw ElfError("bad relocation table size");
    auto* r = reinterpret_cast<const Elf32_Rel*>(at_vaddr(addr, sz));
    for (uint32_t i = 0; i < sz / sizeof(Elf32_Rel); ++i) {
      uint32_t sym = ELF32_R_SYM(r[i].r_info);
      if (sym >= nsyms) throw ElfError("relocation references symbol out of range");
      relocs.push_back({r[i].r_offset, ELF32_R_TYPE(r[i].r_info), sym});
    }
  };
  read_rel(rel, relsz);
  read_rel(jmprel, pltrelsz);
}

std::vector<ElfSym> ElfFile::imports() const {
  std::vector<ElfSym> out;
  for (auto& s : symbols)
    if (s.undefined() && !s.name.empty()) out.push_back(s);
  return out;
}

std::vector<ElfSym> ElfFile::exports() const {
  std::vector<ElfSym> out;
  for (auto& s : symbols)
    if (!s.undefined() && !s.name.empty() && s.bind != STB_LOCAL) out.push_back(s);
  return out;
}

const ElfSym* ElfFile::find_export(const std::string& name) const {
  for (auto& s : symbols)
    if (!s.undefined() && s.name == name) return &s;
  return nullptr;
}

}  // namespace widen
