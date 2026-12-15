// Minimal bump allocator over a committed guest region (stacks, TLS blocks, loader scratch).
// The real malloc/free for the guest is HLE and arrives in M2.
#pragma once
#include <cstdint>
#include <mutex>

#include "mem/guest_memory.h"

namespace bridge {

class GuestArena {
 public:
  // Maps [base, base+size) read/write. Throws std::runtime_error on failure.
  GuestArena(GuestMemory& mem, uint32_t base, uint32_t size);
  // Returns a zeroed block, or 0 when exhausted. `align` must be a power of two.
  uint32_t alloc(uint32_t size, uint32_t align = 16);

 private:
  GuestMemory& mem_;
  std::mutex mu_;
  uint32_t base_, size_, used_ = 0;
};

}  // namespace bridge
