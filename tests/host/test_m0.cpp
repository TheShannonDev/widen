// M0: run a trivial ARM32 / Thumb guest on the CPU backend; imports become traps.
// The guest is a static ELF built by us; here we only copy its PT_LOAD segments.
#include <elf.h>

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

#include "cpu/cpu_backend.h"
#include "hle/trap_table.h"
#include "mem/guest_memory.h"

using namespace bridge;

static int failures = 0;
#define CHECK(c)                                                           \
  do {                                                                     \
    if (!(c)) {                                                            \
      std::fprintf(stderr, "CHECK failed %s:%d: %s\n", __FILE__, __LINE__, #c); \
      ++failures;                                                          \
    }                                                                      \
  } while (0)

static std::map<std::string, uint32_t> load_static_elf(GuestMemory& mem, const std::string& path) {
  std::ifstream f(path, std::ios::binary);
  std::vector<uint8_t> d((std::istreambuf_iterator<char>(f)), {});
  if (d.size() < sizeof(Elf32_Ehdr)) { std::fprintf(stderr, "cannot read %s\n", path.c_str()); std::exit(2); }
  auto* eh = reinterpret_cast<Elf32_Ehdr*>(d.data());
  auto* ph = reinterpret_cast<Elf32_Phdr*>(d.data() + eh->e_phoff);
  for (int i = 0; i < eh->e_phnum; ++i) {
    if (ph[i].p_type != PT_LOAD) continue;
    uint32_t start = ph[i].p_vaddr & ~0xFFFu;
    uint32_t end = (ph[i].p_vaddr + ph[i].p_memsz + 0xFFF) & ~0xFFFu;
    if (!mem.is_mapped(start, end - start)) mem.map(start, end - start, kProtRead | kProtWrite | kProtExec);
    mem.write(ph[i].p_vaddr, d.data() + ph[i].p_offset, ph[i].p_filesz);
  }
  std::map<std::string, uint32_t> syms;
  auto* sh = reinterpret_cast<Elf32_Shdr*>(d.data() + eh->e_shoff);
  for (int i = 0; i < eh->e_shnum; ++i) {
    if (sh[i].sh_type != SHT_SYMTAB) continue;
    auto* st = reinterpret_cast<Elf32_Sym*>(d.data() + sh[i].sh_offset);
    const char* strs = reinterpret_cast<const char*>(d.data() + sh[sh[i].sh_link].sh_offset);
    for (size_t k = 0; k < sh[i].sh_size / sizeof(Elf32_Sym); ++k)
      if (ELF32_ST_TYPE(st[k].st_info) == STT_FUNC) syms[strs + st[k].st_name] = st[k].st_value;  // bit0 = Thumb
  }
  return syms;
}

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  GuestMemory mem;
  mem.map(0x7F000000, 0x100000, kProtRead | kProtWrite);  // stack
  const uint32_t sp = 0x7F100000;

  TrapTable traps(mem);
  std::string captured;
  traps.register_shim("puts", [&](CpuBackend& c) {
    mem.read_cstring(c.reg(R0), captured);
    c.set_reg(R0, 1);
  });
  // The guest ELF was linked against stub addresses base+8 (puts) and base+16 (unimpl_import),
  // so resolve in that order.
  CHECK(traps.resolve("puts") == TrapTable::kDefaultBase + 8);
  CHECK(traps.resolve("unimpl_import") == TrapTable::kDefaultBase + 16);

  auto cpu = make_dynarmic_backend(mem);
  traps.attach(*cpu);
  auto syms = load_static_elf(mem, argv[1]);
  CHECK(syms.count("entry") && syms.count("mix") && syms.count("use_missing"));

  // 1. add + import trap
  uint32_t r = cpu->call(syms["entry"], {40, 2}, sp);
  CHECK(r == 42);
  CHECK(captured == "hello from arm32");

  // 2. 64-bit arithmetic in a loop: compare with host
  uint32_t lo = cpu->call(syms["mix"], {1000}, sp);
  uint32_t hi = cpu->reg(R1);
  unsigned long long acc = 0x123456789abcdefULL;
  for (unsigned i = 0; i < 1000; ++i) acc = acc * 6364136223846793005ULL + 1442695040888963407ULL;
  CHECK(lo == (uint32_t)acc && hi == (uint32_t)(acc >> 32));

  // 3. 5 args exercise the stack path of call() (entry ignores extras)
  CHECK(cpu->call(syms["entry"], {1, 2, 3, 4, 5, 6}, sp) == 3);

  // 4. unimplemented import: clear error naming the symbol, no crash
  bool threw = false;
  try {
    cpu->call(syms["use_missing"], {7}, sp);
  } catch (const GuestFault& e) {
    threw = std::string(e.what()).find("unimpl_import") != std::string::npos;
  }
  CHECK(threw);
  auto missing = traps.unimplemented();
  CHECK(missing.size() == 1 && missing[0] == "unimpl_import");

  // 5. the CPU is still usable after a fault
  CHECK(cpu->call(syms["entry"], {1, 1}, sp) == 2);

  std::printf("%s: %s\n", argv[1], failures ? "FAIL" : "ok");
  return failures ? 1 : 0;
}
