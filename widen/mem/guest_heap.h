// malloc/free for the guest, living inside a region of the guest window. Metadata is kept on the
// host side, so guest code cannot corrupt the allocator, and freed blocks are coalesced.
#pragma once
#include <cstdint>
#include <map>
#include <mutex>
#include <unordered_map>

#include "mem/guest_memory.h"

namespace widen {

class GuestHeap {
 public:
  GuestHeap(GuestMemory& mem, uint32_t base, uint32_t size);
  uint32_t malloc(uint32_t size);                       // 0 on failure; 16-byte aligned
  uint32_t calloc(uint32_t n, uint32_t size);
  uint32_t realloc(uint32_t addr, uint32_t size);
  uint32_t memalign(uint32_t align, uint32_t size);
  bool free(uint32_t addr);                             // false if addr is not a live block
  uint32_t usable_size(uint32_t addr) const;            // 0 if unknown
  size_t live_blocks() const;
  size_t live_bytes() const;

 private:
  uint32_t alloc_locked(uint32_t size, uint32_t align);
  void release_locked(uint32_t addr, uint32_t size);
  GuestMemory& mem_;
  uint32_t base_, end_, top_;
  mutable std::mutex mu_;
  std::map<uint32_t, uint32_t> free_by_addr_;           // start -> size
  std::multimap<uint32_t, uint32_t> free_by_size_;      // size -> start
  std::unordered_map<uint32_t, uint32_t> live_;         // start -> size
  size_t live_bytes_ = 0;
};

}  // namespace widen
