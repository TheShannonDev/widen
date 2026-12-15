#include "mem/guest_memory.h"

#include <sys/mman.h>

#include <stdexcept>

namespace widen {

static int to_host_prot(int p) {
  int r = 0;
  if (p & kProtRead) r |= PROT_READ;
  if (p & kProtWrite) r |= PROT_WRITE;
  if (p & kProtExec) r |= PROT_EXEC;
  return r;
}

GuestMemory::GuestMemory() {
  // Reserve the window plus 64 KiB of slack so 32-bit accesses at the very top stay inside it.
  void* p = mmap(nullptr, kWindowSize + 0x10000, PROT_NONE,
                 MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
  if (p == MAP_FAILED) throw std::runtime_error("cannot reserve 4 GiB guest window");
  base_ = static_cast<uint8_t*>(p);
  page_table_ = new uint8_t*[1u << 20]();
}

void GuestMemory::set_pages(uint32_t addr, uint64_t len, bool present) {
  for (uint64_t a = addr; a < addr + len; a += kPageSize)
    page_table_[a >> 12] = present ? base_ + a : nullptr;
}

bool GuestMemory::accessible(uint32_t addr, uint64_t len) const {
  if (len == 0) return true;
  uint64_t last = static_cast<uint64_t>(addr) + len - 1;
  if (last >= kWindowSize) return false;
  for (uint64_t pg = addr >> 12; pg <= (last >> 12); ++pg)
    if (!page_table_[pg]) return false;
  return true;
}

GuestMemory::~GuestMemory() {
  delete[] page_table_;
  if (base_) munmap(base_, kWindowSize + 0x10000);
}

bool GuestMemory::map(uint32_t addr, uint32_t size, int prot) {
  if (addr % kPageSize) return false;
  uint64_t len = (static_cast<uint64_t>(size) + kPageSize - 1) & ~uint64_t(kPageSize - 1);
  if (len == 0 || addr + len > kWindowSize) return false;
  std::lock_guard<std::mutex> lk(mu_);
  for (auto& [s, l] : regions_)
    if (s < addr + len && addr < s + l) return false;
  void* r = mmap(base_ + addr, len, to_host_prot(prot),
                 MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED | MAP_NORESERVE, -1, 0);
  if (r == MAP_FAILED) return false;
  regions_[addr] = len;
  set_pages(addr, len, (prot & (kProtRead | kProtWrite)) != 0);
  return true;
}

bool GuestMemory::protect(uint32_t addr, uint32_t size, int prot) {
  uint64_t len = (static_cast<uint64_t>(size) + kPageSize - 1) & ~uint64_t(kPageSize - 1);
  std::lock_guard<std::mutex> lk(mu_);
  if (!covered_locked(addr, len)) return false;
  if (mprotect(base_ + addr, len, to_host_prot(prot)) != 0) return false;
  set_pages(addr, len, (prot & (kProtRead | kProtWrite)) != 0);
  return true;
}

void GuestMemory::unmap(uint32_t addr, uint32_t size) {
  uint64_t len = (static_cast<uint64_t>(size) + kPageSize - 1) & ~uint64_t(kPageSize - 1);
  std::lock_guard<std::mutex> lk(mu_);
  auto it = regions_.find(addr);
  if (it == regions_.end() || it->second != len) return;  // only whole regions for now
  mmap(base_ + addr, len, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED | MAP_NORESERVE, -1, 0);
  regions_.erase(it);
  set_pages(addr, len, false);
}

uint32_t GuestMemory::find_free(uint32_t size, uint32_t hint) const {
  std::lock_guard<std::mutex> lk(mu_);
  uint64_t len = (static_cast<uint64_t>(size) + kPageSize - 1) & ~uint64_t(kPageSize - 1);
  uint64_t cand = (static_cast<uint64_t>(hint) + kPageSize - 1) & ~uint64_t(kPageSize - 1);
  for (auto& [s, l] : regions_) {
    if (s + l <= cand) continue;
    if (cand + len <= s) break;
    cand = (static_cast<uint64_t>(s) + l + kPageSize - 1) & ~uint64_t(kPageSize - 1);
  }
  if (cand + len > kWindowSize - kPageSize) return 0;
  return static_cast<uint32_t>(cand);
}

bool GuestMemory::covered_locked(uint32_t addr, uint64_t len) const {
  uint64_t cur = addr, end = cur + len;
  while (cur < end) {
    auto it = regions_.upper_bound(static_cast<uint32_t>(cur));
    if (it == regions_.begin()) return false;
    --it;
    uint64_t rend = static_cast<uint64_t>(it->first) + it->second;
    if (cur >= rend) return false;
    cur = rend;
  }
  return true;
}

bool GuestMemory::is_mapped(uint32_t addr, uint64_t len) const {
  std::lock_guard<std::mutex> lk(mu_);
  return covered_locked(addr, len);
}

bool GuestMemory::read(uint32_t addr, void* dst, size_t len) const {
  if (!is_mapped(addr, len)) return false;
  std::memcpy(dst, base_ + addr, len);
  return true;
}

bool GuestMemory::write(uint32_t addr, const void* src, size_t len) {
  if (!is_mapped(addr, len)) return false;
  std::memcpy(base_ + addr, src, len);
  return true;
}

bool GuestMemory::read_cstring(uint32_t addr, std::string& out, size_t max_len) const {
  out.clear();
  for (size_t i = 0; i < max_len; ++i) {
    char c;
    if (!read(addr + static_cast<uint32_t>(i), &c, 1)) return false;
    if (!c) return true;
    out.push_back(c);
  }
  return false;
}

}  // namespace widen
