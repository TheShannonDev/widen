// Parser for ARMv7 ELF shared objects (ET_DYN). Pure data: nothing is mapped or executed.
// Used both by the loader and by tools that only want the import/export lists.
#pragma once
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

namespace widen {

class ElfError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

struct ElfSym {
  std::string name;
  uint32_t value = 0;  // st_value as stored (bit 0 set = Thumb function)
  uint32_t size = 0;
  uint8_t type = 0;    // STT_*
  uint8_t bind = 0;    // STB_*
  uint16_t shndx = 0;  // SHN_UNDEF => import
  bool undefined() const { return shndx == 0; }
  bool weak() const { return bind == 2; }
};

struct ElfReloc {
  uint32_t offset;  // r_offset (vaddr, relative to load bias)
  uint32_t type;    // R_ARM_*
  uint32_t sym;     // index into dynsym
};

struct ElfSegment {
  uint32_t vaddr, memsz, offset, filesz, flags, align;  // PT_LOAD
};

struct ElfTls {
  bool present = false;
  uint32_t vaddr = 0, filesz = 0, memsz = 0, align = 1;
};

class ElfFile {
 public:
  // Takes ownership of the bytes. Throws ElfError on anything malformed or unsupported.
  explicit ElfFile(std::vector<uint8_t> data);

  const std::vector<uint8_t>& data() const { return data_; }
  std::string soname;
  std::vector<std::string> needed;
  std::vector<ElfSym> symbols;          // .dynsym, index = symbol number
  std::vector<ElfReloc> relocs;         // DT_REL followed by DT_JMPREL
  std::vector<ElfSegment> segments;     // PT_LOAD, in file order
  ElfTls tls;
  bool has_textrel = false;                  // DT_TEXTREL present: the loader refuses such libraries
  uint32_t text_end = 0;                     // end vaddr of .text from section headers (0 = unknown)
  uint32_t exidx_vaddr = 0, exidx_size = 0;  // PT_ARM_EXIDX (C++ unwind index), 0 = none
  uint32_t init = 0, fini = 0;          // DT_INIT / DT_FINI (vaddr, 0 = none)
  uint32_t init_array = 0, init_array_sz = 0, fini_array = 0, fini_array_sz = 0;
  uint32_t min_vaddr = 0, max_vaddr = 0;  // page-aligned span of all PT_LOAD
  uint32_t entry_dynamic = 0;

  std::vector<ElfSym> imports() const;  // undefined, named
  std::vector<ElfSym> exports() const;  // defined, named
  const ElfSym* find_export(const std::string& name) const;

  // Pointer into the file image for [vaddr, vaddr+len) of a PT_LOAD segment (file-backed part).
  const uint8_t* at_vaddr(uint32_t vaddr, uint32_t len) const;

 private:
  void parse();
  std::vector<uint8_t> data_;
};

// ARM relocation types handled by the loader.
enum : uint32_t {
  R_ARM_NONE = 0, R_ARM_ABS32 = 2, R_ARM_REL32 = 3, R_ARM_COPY = 20, R_ARM_GLOB_DAT = 21,
  R_ARM_JUMP_SLOT = 22, R_ARM_RELATIVE = 23, R_ARM_TLS_DTPMOD32 = 17, R_ARM_TLS_DTPOFF32 = 18,
  R_ARM_TLS_TPOFF32 = 19, R_ARM_IRELATIVE = 160,
};

}  // namespace widen
