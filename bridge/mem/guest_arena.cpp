#include "mem/guest_arena.h"

#include <stdexcept>

namespace bridge {

GuestArena::GuestArena(GuestMemory& mem, uint32_t base, uint32_t size)
    : mem_(mem), base_(base), size_(size) {
  if (!mem.map(base, size, kProtRead | kProtWrite)) throw std::runtime_error("cannot map arena");
}

uint32_t GuestArena::alloc(uint32_t size, uint32_t align) {
  std::lock_guard<std::mutex> lk(mu_);
  uint64_t start = (static_cast<uint64_t>(base_) + used_ + align - 1) & ~uint64_t(align - 1);
  uint64_t end = start + size;
  if (end > static_cast<uint64_t>(base_) + size_) return 0;
  used_ = static_cast<uint32_t>(end - base_);
  return static_cast<uint32_t>(start);
}

}  // namespace bridge
