#include "elf/apk_zip.h"

#include <zlib.h>

#include <cstring>
#include <fstream>
#include <iterator>

namespace bridge {
namespace {
uint16_t u16(const std::vector<uint8_t>& d, size_t o) {
  if (o + 2 > d.size()) throw ElfError("zip: truncated");
  return d[o] | (d[o + 1] << 8);
}
uint32_t u32(const std::vector<uint8_t>& d, size_t o) {
  if (o + 4 > d.size()) throw ElfError("zip: truncated");
  return d[o] | (d[o + 1] << 8) | (d[o + 2] << 16) | (uint32_t(d[o + 3]) << 24);
}
}  // namespace

ZipArchive::ZipArchive(const std::string& path) {
  std::ifstream f(path, std::ios::binary);
  if (!f) throw ElfError("cannot open " + path);
  data_.assign(std::istreambuf_iterator<char>(f), {});
  if (data_.size() < 22) throw ElfError("zip: too small");
  size_t eocd = std::string::npos;
  for (size_t i = data_.size() - 22, lim = data_.size() > 70000 ? data_.size() - 70000 : 0;; --i) {
    if (u32(data_, i) == 0x06054b50) { eocd = i; break; }
    if (i == lim) break;
  }
  if (eocd == std::string::npos) throw ElfError("zip: no end-of-central-directory");
  uint32_t n = u16(data_, eocd + 10), cd = u32(data_, eocd + 16);
  if (n == 0xFFFF || cd == 0xFFFFFFFFu) throw ElfError("zip: ZIP64 not supported");
  size_t p = cd;
  for (uint32_t i = 0; i < n; ++i) {
    if (u32(data_, p) != 0x02014b50) throw ElfError("zip: bad central directory");
    Entry e;
    e.method = u16(data_, p + 10);
    e.csize = u32(data_, p + 20);
    e.usize = u32(data_, p + 24);
    uint32_t nl = u16(data_, p + 28), xl = u16(data_, p + 30), cl = u16(data_, p + 32);
    e.local_off = u32(data_, p + 42);
    if (p + 46 + nl > data_.size()) throw ElfError("zip: truncated");
    e.name.assign(reinterpret_cast<const char*>(&data_[p + 46]), nl);
    entries_.push_back(std::move(e));
    p += 46 + nl + xl + cl;
  }
}

std::vector<std::string> ZipArchive::names() const {
  std::vector<std::string> v;
  for (auto& e : entries_) v.push_back(e.name);
  return v;
}

bool ZipArchive::has(const std::string& name) const {
  for (auto& e : entries_) if (e.name == name) return true;
  return false;
}

std::vector<uint8_t> ZipArchive::read(const std::string& name) const {
  for (auto& e : entries_) {
    if (e.name != name) continue;
    if (u32(data_, e.local_off) != 0x04034b50) throw ElfError("zip: bad local header");
    size_t start = e.local_off + 30 + u16(data_, e.local_off + 26) + u16(data_, e.local_off + 28);
    if (start + e.csize > data_.size()) throw ElfError("zip: entry outside the file");
    std::vector<uint8_t> out(e.usize);
    if (e.method == 0) {
      if (e.csize != e.usize) throw ElfError("zip: size mismatch");
      std::memcpy(out.data(), &data_[start], e.usize);
    } else if (e.method == 8) {
      z_stream z{};
      if (inflateInit2(&z, -MAX_WBITS) != Z_OK) throw ElfError("zip: inflateInit failed");
      z.next_in = const_cast<uint8_t*>(&data_[start]);
      z.avail_in = e.csize;
      z.next_out = out.data();
      z.avail_out = e.usize;
      int r = inflate(&z, Z_FINISH);
      inflateEnd(&z);
      if (r != Z_STREAM_END || z.total_out != e.usize) throw ElfError("zip: inflate failed for " + name);
    } else {
      throw ElfError("zip: unsupported compression method");
    }
    return out;
  }
  throw ElfError("zip: no entry " + name);
}

}  // namespace bridge
