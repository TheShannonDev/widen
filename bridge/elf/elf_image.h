// ARMv7 shared-object loader: maps PT_LOAD segments into guest memory, applies dynamic
// relocations, binds imports through a resolver, and runs constructors.
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "cpu/cpu_backend.h"
#include "elf/elf_file.h"
#include "mem/guest_arena.h"
#include "mem/guest_memory.h"

namespace bridge {

// Static TLS layout, ARM "variant I": the thread pointer addresses an 8-byte TCB, followed by
// the TLS blocks of all modules. Every thread gets its own copy of the blocks.
class TlsRegistry {
 public:
  // Registers a module's PT_TLS template (init image at `init_addr`). Returns the module id (1-based).
  uint32_t add_module(uint32_t init_addr, uint32_t filesz, uint32_t memsz, uint32_t align);
  uint32_t module_offset(uint32_t module_id) const;  // offset of the block from the thread pointer
  // Allocates and initialises a new thread block from `arena`; returns the thread pointer (0 on failure).
  uint32_t instantiate(GuestMemory& mem, GuestArena& arena) const;
  // Address of (module, offset) for the thread whose pointer is `tp` (what __tls_get_addr returns).
  uint32_t address(uint32_t tp, uint32_t module_id, uint32_t offset) const;

 private:
  struct Module { uint32_t init_addr, filesz, memsz, align, offset; };
  std::vector<Module> mods_;
  uint32_t end_ = 8;       // end of used static TLS space (starts after the 8-byte TCB)
  uint32_t max_align_ = 16;
};

// Returns the guest address for an imported symbol, or nullopt if it cannot be provided.
using SymbolResolver = std::function<std::optional<uint32_t>(const std::string& name, const ElfSym& sym)>;

struct LoadOptions {
  uint32_t hint_base = 0x40000000;  // preferred load address (page aligned)
};

class ElfImage {
 public:
  // Throws ElfError on malformed input, unsupported relocations or unresolved strong imports.
  static std::unique_ptr<ElfImage> load(GuestMemory& mem, TlsRegistry& tls, ElfFile file,
                                        const SymbolResolver& resolve, const LoadOptions& opts = {});

  const ElfFile& file() const { return file_; }
  uint32_t base() const { return base_; }
  uint32_t tls_module() const { return tls_module_; }  // 0 = no TLS segment
  // Guest address of an exported symbol (Thumb bit preserved), or nullopt.
  std::optional<uint32_t> find_symbol(const std::string& name) const;

  // Runs DT_INIT then DT_INIT_ARRAY on `cpu` (thread pointer must already be set).
  void run_init(CpuBackend& cpu, uint32_t sp) const;
  // Runs DT_FINI_ARRAY (reverse) then DT_FINI.
  void run_fini(CpuBackend& cpu, uint32_t sp) const;

 private:
  ElfImage(GuestMemory& mem, ElfFile f) : mem_(mem), file_(std::move(f)) {}
  void call_array(CpuBackend& cpu, uint32_t sp, uint32_t vaddr, uint32_t bytes, bool reverse) const;
  GuestMemory& mem_;
  ElfFile file_;
  uint32_t base_ = 0;  // load bias: guest address = base_ + vaddr
  uint32_t tls_module_ = 0;
};

}  // namespace bridge
