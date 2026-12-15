// Guest address space: a 4 GiB virtual window reserved PROT_NONE; pages are committed on demand.
// A guest pointer is a 32-bit offset; the host pointer is base() + offset.
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>
#include <mutex>
#include <string>

namespace widen {

enum Prot : int { kProtNone = 0, kProtRead = 1, kProtWrite = 2, kProtExec = 4 };

class GuestMemory {
 public:
  GuestMemory();
  ~GuestMemory();
  GuestMemory(const GuestMemory&) = delete;
  GuestMemory& operator=(const GuestMemory&) = delete;

  static constexpr uint64_t kWindowSize = 1ull << 32;
  static constexpr uint32_t kPageSize = 4096;

  uint8_t* base() const { return base_; }

  // Commit [addr, addr+size) (page-rounded) with the given protection. addr must be page aligned.
  // The memory is zero-filled. Returns false if the range overlaps an existing mapping.
  bool map(uint32_t addr, uint32_t size, int prot);
  // Finds a free, page-aligned range of `size` bytes at or above `hint` (below the 4 GiB top).
  // Returns 0 on failure. Does not reserve it; call map() right after.
  uint32_t find_free(uint32_t size, uint32_t hint = 0x10000) const;
  bool protect(uint32_t addr, uint32_t size, int prot);
  void unmap(uint32_t addr, uint32_t size);

  // True when every byte of [addr, addr+len) lies in a mapped region.
  bool is_mapped(uint32_t addr, uint64_t len) const;

  uint8_t* host(uint32_t addr) const { return base_ + addr; }

  // Page table consumed by the CPU backend for inline guest memory access: one host pointer per
  // 4 KiB page (nullptr = unmapped or PROT_NONE). Writes to read-only pages are not trapped.
  uint8_t** page_table() { return page_table_; }
  // Lock-free "is this range accessible" check on the page table (used by fallback callbacks).
  bool accessible(uint32_t addr, uint64_t len) const;

  // Checked accessors (return false on unmapped ranges).
  bool read(uint32_t addr, void* dst, size_t len) const;
  bool write(uint32_t addr, const void* src, size_t len);
  bool read_cstring(uint32_t addr, std::string& out, size_t max_len = 1 << 20) const;

 private:
  uint8_t* base_ = nullptr;
  uint8_t** page_table_ = nullptr;  // 1 << 20 entries
  void set_pages(uint32_t addr, uint64_t len, bool present);
  mutable std::mutex mu_;
  std::map<uint32_t, uint64_t> regions_;  // start -> length (page multiples, merged lazily)
  bool covered_locked(uint32_t addr, uint64_t len) const;
};

}  // namespace widen
