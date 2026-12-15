#include "mem/guest_heap.h"

#include <cstring>
#include <stdexcept>

namespace widen {

static uint32_t round16(uint32_t v) { return (v + 15) & ~15u; }

GuestHeap::GuestHeap(GuestMemory& mem, uint32_t base, uint32_t size)
    : mem_(mem), base_(base), end_(base + size), top_(base) {
  if (!mem.map(base, size, kProtRead | kProtWrite)) throw std::runtime_error("cannot map guest heap");
}

uint32_t GuestHeap::alloc_locked(uint32_t size, uint32_t align) {
  size = round16(size ? size : 1);
  if (align < 16) align = 16;
  // Best fit among the free blocks that can hold an aligned `size`.
  for (auto it = free_by_size_.lower_bound(size); it != free_by_size_.end(); ++it) {
    uint32_t start = it->second, bsize = it->first;
    uint32_t aligned = (start + align - 1) & ~(align - 1);
    if (aligned + size > start + bsize) continue;
    free_by_size_.erase(it);
    free_by_addr_.erase(start);
    if (aligned > start) release_locked(start, aligned - start);
    uint32_t tail = start + bsize - (aligned + size);
    if (tail) release_locked(aligned + size, tail);
    live_[aligned] = size;
    live_bytes_ += size;
    return aligned;
  }
  uint32_t aligned = (top_ + align - 1) & ~(align - 1);
  if (static_cast<uint64_t>(aligned) + size > end_) return 0;
  if (aligned > top_) release_locked(top_, aligned - top_);
  top_ = aligned + size;
  live_[aligned] = size;
  live_bytes_ += size;
  return aligned;
}

void GuestHeap::release_locked(uint32_t addr, uint32_t size) {
  // Coalesce with neighbours.
  auto next = free_by_addr_.lower_bound(addr);
  if (next != free_by_addr_.end() && addr + size == next->first) {
    size += next->second;
    for (auto r = free_by_size_.equal_range(next->second); r.first != r.second; ++r.first)
      if (r.first->second == next->first) { free_by_size_.erase(r.first); break; }
    next = free_by_addr_.erase(next);
  }
  if (next != free_by_addr_.begin()) {
    auto prev = std::prev(next);
    if (prev->first + prev->second == addr) {
      addr = prev->first;
      size += prev->second;
      for (auto r = free_by_size_.equal_range(prev->second); r.first != r.second; ++r.first)
        if (r.first->second == prev->first) { free_by_size_.erase(r.first); break; }
      free_by_addr_.erase(prev);
    }
  }
  // A free block touching the bump pointer just lowers it.
  if (addr + size == top_) { top_ = addr; return; }
  free_by_addr_[addr] = size;
  free_by_size_.emplace(size, addr);
}

uint32_t GuestHeap::malloc(uint32_t size) {
  std::lock_guard<std::mutex> lk(mu_);
  return alloc_locked(size, 16);
}

uint32_t GuestHeap::calloc(uint32_t n, uint32_t size) {
  uint64_t total = static_cast<uint64_t>(n) * size;
  if (total > 0x7FFFFFFF) return 0;
  uint32_t a = malloc(static_cast<uint32_t>(total));
  if (a) std::memset(mem_.host(a), 0, static_cast<size_t>(total));
  return a;
}

uint32_t GuestHeap::memalign(uint32_t align, uint32_t size) {
  if (align == 0 || (align & (align - 1))) return 0;
  std::lock_guard<std::mutex> lk(mu_);
  return alloc_locked(size, align);
}

bool GuestHeap::free(uint32_t addr) {
  if (!addr) return true;
  std::lock_guard<std::mutex> lk(mu_);
  auto it = live_.find(addr);
  if (it == live_.end()) return false;
  uint32_t size = it->second;
  live_.erase(it);
  live_bytes_ -= size;
  release_locked(addr, size);
  return true;
}

uint32_t GuestHeap::realloc(uint32_t addr, uint32_t size) {
  if (!addr) return malloc(size);
  if (size == 0) { free(addr); return 0; }
  uint32_t old = usable_size(addr);
  if (!old) return 0;
  if (round16(size) <= old) return addr;
  uint32_t n = malloc(size);
  if (!n) return 0;
  std::memcpy(mem_.host(n), mem_.host(addr), old);
  free(addr);
  return n;
}

uint32_t GuestHeap::usable_size(uint32_t addr) const {
  std::lock_guard<std::mutex> lk(mu_);
  auto it = live_.find(addr);
  return it == live_.end() ? 0 : it->second;
}

size_t GuestHeap::live_blocks() const { std::lock_guard<std::mutex> lk(mu_); return live_.size(); }
size_t GuestHeap::live_bytes() const { std::lock_guard<std::mutex> lk(mu_); return live_bytes_; }

}  // namespace widen
