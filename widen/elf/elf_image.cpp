#include "elf/elf_image.h"

#include <elf.h>

#include <algorithm>
#include <cstring>

namespace widen {

// ---------------------------------------------------------------- TLS

static uint32_t align_up(uint32_t v, uint32_t a) { return (v + a - 1) & ~(a - 1); }

uint32_t TlsRegistry::add_module(uint32_t init_addr, uint32_t filesz, uint32_t memsz, uint32_t align) {
  if (align == 0) align = 1;
  uint32_t off = align_up(end_, align);
  mods_.push_back({init_addr, filesz, memsz, align, off});
  end_ = off + memsz;
  max_align_ = std::max(max_align_, align);
  return static_cast<uint32_t>(mods_.size());
}

uint32_t TlsRegistry::module_offset(uint32_t id) const { return mods_.at(id - 1).offset; }

uint32_t TlsRegistry::instantiate(GuestMemory& mem, GuestArena& arena) const {
  uint32_t tp = arena.alloc(end_, max_align_);  // arena memory is zero-filled (covers .tbss and the TCB)
  if (!tp) return 0;
  for (auto& m : mods_)
    if (m.filesz) mem.write(tp + m.offset, mem.host(m.init_addr), m.filesz);
  return tp;
}

uint32_t TlsRegistry::address(uint32_t tp, uint32_t id, uint32_t offset) const {
  return tp + mods_.at(id - 1).offset + offset;
}

// ---------------------------------------------------------------- loader

std::unique_ptr<ElfImage> ElfImage::load(GuestMemory& mem, TlsRegistry& tls, ElfFile file,
                                         const SymbolResolver& resolve, const LoadOptions& opts) {
  std::unique_ptr<ElfImage> img(new ElfImage(mem, std::move(file)));
  const ElfFile& f = img->file_;
  if (f.has_textrel) throw ElfError("DT_TEXTREL (text relocations) is not supported");

  const uint32_t span = f.max_vaddr - f.min_vaddr;
  uint32_t base = mem.find_free(span, opts.hint_base);
  if (!base) throw ElfError("no guest address space for the library");
  // Choose the bias so that min_vaddr lands on `base`.
  img->base_ = base - f.min_vaddr;
  if (!mem.map(base, span, kProtRead | kProtWrite)) throw ElfError("cannot map the library");
  // Release the mapping if anything below throws.
  struct Unmap {
    GuestMemory& m; uint32_t a, n; bool armed = true;
    ~Unmap() { if (armed) m.unmap(a, n); }
  } unmap_on_failure{mem, base, span};

  // 1. Copy file-backed bytes; the remainder (.bss) is already zero.
  for (auto& s : f.segments) {
    if (static_cast<uint64_t>(img->base_) + s.vaddr + s.memsz > 0xFFFFFFFFull) throw ElfError("segment overflow");
    std::memcpy(mem.host(img->base_ + s.vaddr), f.data().data() + s.offset, s.filesz);
  }

  // 2. TLS template (points at the init image inside the mapped library).
  if (f.tls.present)
    img->tls_module_ = tls.add_module(img->base_ + f.tls.vaddr, f.tls.filesz, f.tls.memsz, f.tls.align);

  // 3. Resolve every symbol the relocations reference (own definitions win, as with DT_SYMBOLIC).
  std::vector<std::string> unresolved;
  std::vector<std::optional<uint32_t>> sym_addr(f.symbols.size());
  std::vector<bool> sym_done(f.symbols.size(), false);
  auto symbol_value = [&](uint32_t idx) -> uint32_t {
    if (sym_done[idx]) return sym_addr[idx].value_or(0);
    sym_done[idx] = true;
    const ElfSym& s = f.symbols[idx];
    if (idx == 0) { sym_addr[idx] = 0; return 0; }
    if (!s.undefined()) {
      if (s.type == STT_TLS) sym_addr[idx] = s.value;                    // offset in the TLS block
      else if (s.shndx == SHN_ABS) sym_addr[idx] = s.value;
      else sym_addr[idx] = img->base_ + s.value;                         // keeps the Thumb bit
      return *sym_addr[idx];
    }
    // Undefined: exported by us after all (interposition within the same lib), else ask the resolver.
    if (auto r = resolve(s.name, s)) { sym_addr[idx] = *r; return *r; }
    if (s.weak()) { sym_addr[idx] = 0; return 0; }
    unresolved.push_back(s.name);
    sym_addr[idx] = 0;
    return 0;
  };
  // Prefer a definition in this very library over the resolver for undefined symbols it also exports.
  for (size_t i = 0; i < f.symbols.size(); ++i) {
    const ElfSym& s = f.symbols[i];
    if (s.undefined() && !s.name.empty())
      if (const ElfSym* own = f.find_export(s.name); own && own->type != STT_TLS) {
        sym_done[i] = true;
        sym_addr[i] = img->base_ + own->value;
      }
  }

  // 4. Apply relocations (REL: the addend is the value stored at the target).
  for (auto& r : f.relocs) {
    uint32_t P = img->base_ + r.offset;
    if (!mem.is_mapped(P, 4)) throw ElfError("relocation target outside the library");
    uint32_t* where = reinterpret_cast<uint32_t*>(mem.host(P));
    uint32_t A = *where;
    switch (r.type) {
      case R_ARM_NONE: break;
      case R_ARM_RELATIVE: *where = A + img->base_; break;
      case R_ARM_ABS32: *where = symbol_value(r.sym) + A; break;
      case R_ARM_REL32: *where = symbol_value(r.sym) + A - P; break;
      case R_ARM_GLOB_DAT:
      case R_ARM_JUMP_SLOT: *where = symbol_value(r.sym); break;
      case R_ARM_TLS_DTPMOD32:
        if (!img->tls_module_) throw ElfError("TLS relocation without PT_TLS");
        *where = img->tls_module_;  // only module-local TLS is supported
        break;
      case R_ARM_TLS_DTPOFF32: *where = A + symbol_value(r.sym); break;
      case R_ARM_TLS_TPOFF32:
        if (!img->tls_module_) throw ElfError("TLS relocation without PT_TLS");
        *where = A + symbol_value(r.sym) + tls.module_offset(img->tls_module_);
        break;
      default:
        throw ElfError("unsupported relocation type " + std::to_string(r.type) + " at 0x" +
                       [&] { char b[16]; std::snprintf(b, sizeof b, "%x", r.offset); return std::string(b); }());
    }
  }
  if (!unresolved.empty()) {
    std::string m = "unresolved imports:";
    for (auto& n : unresolved) m += " " + n;
    throw ElfError(m);
  }

  // 5. Final protections: union of the flags of segments touching each page.
  std::vector<int> pf(span / GuestMemory::kPageSize, 0);
  for (auto& s : f.segments) {
    int p = ((s.flags & PF_R) ? kProtRead : 0) | ((s.flags & PF_W) ? kProtWrite : 0) |
            ((s.flags & PF_X) ? kProtExec : 0);
    uint32_t first = (s.vaddr - f.min_vaddr) / GuestMemory::kPageSize;
    uint32_t last = (s.vaddr + s.memsz - 1 - f.min_vaddr) / GuestMemory::kPageSize;
    for (uint32_t pg = first; pg <= last && pg < pf.size(); ++pg) pf[pg] |= p;
  }
  for (size_t i = 0; i < pf.size();) {
    size_t j = i;
    while (j < pf.size() && pf[j] == pf[i]) ++j;
    mem.protect(base + static_cast<uint32_t>(i) * GuestMemory::kPageSize,
                static_cast<uint32_t>(j - i) * GuestMemory::kPageSize, pf[i]);
    i = j;
  }
  unmap_on_failure.armed = false;
  return img;
}

std::optional<uint32_t> ElfImage::find_symbol(const std::string& name) const {
  const ElfSym* s = file_.find_export(name);
  if (!s || s->type == STT_TLS) return std::nullopt;
  return base_ + s->value;
}

void ElfImage::call_array(CpuBackend& cpu, uint32_t sp, uint32_t vaddr, uint32_t bytes, bool reverse) const {
  uint32_t n = bytes / 4;
  for (uint32_t k = 0; k < n; ++k) {
    uint32_t i = reverse ? n - 1 - k : k;
    uint32_t fn;
    if (!mem_.read(base_ + vaddr + i * 4, &fn, 4)) throw ElfError("init/fini array unreadable");
    if (fn == 0 || fn == 0xFFFFFFFFu) continue;
    cpu.call(fn, {0, 0, 0}, sp);  // (argc, argv, envp) as bionic passes them
  }
}

void ElfImage::run_init(CpuBackend& cpu, uint32_t sp) const {
  if (file_.init) cpu.call(base_ + file_.init, {}, sp);
  call_array(cpu, sp, file_.init_array, file_.init_array_sz, false);
}

void ElfImage::run_fini(CpuBackend& cpu, uint32_t sp) const {
  call_array(cpu, sp, file_.fini_array, file_.fini_array_sz, true);
  if (file_.fini) cpu.call(base_ + file_.fini, {}, sp);
}

}  // namespace widen
