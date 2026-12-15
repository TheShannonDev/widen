// Read-only access to entries of a ZIP/APK (stored or deflated). ZIP64 is not supported.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "elf/elf_file.h"

namespace bridge {

class ZipArchive {
 public:
  explicit ZipArchive(const std::string& path);  // throws ElfError on failure
  std::vector<std::string> names() const;
  bool has(const std::string& name) const;
  std::vector<uint8_t> read(const std::string& name) const;

 private:
  struct Entry { std::string name; uint32_t method, csize, usize, local_off; };
  std::vector<uint8_t> data_;
  std::vector<Entry> entries_;
};

}  // namespace bridge
