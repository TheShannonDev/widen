// M1: ARMv7 ELF loader. Loads libm1.so (written for this project) and checks segments, relocations,
// init_array, ARM/Thumb interworking and TLS by executing its functions on the CPU backend.
#include <cstdio>
#include <fstream>
#include <iterator>
#include <set>
#include <string>
#include <vector>

#include "elf/elf_image.h"
#include "hle/tls_shims.h"
#include "hle/trap_table.h"

using namespace widen;

static int failures = 0;
#define CHECK(c)                                                                     \
  do {                                                                               \
    if (!(c)) {                                                                      \
      std::fprintf(stderr, "CHECK failed %s:%d: %s\n", __FILE__, __LINE__, #c);      \
      ++failures;                                                                    \
    }                                                                                \
  } while (0)

static std::string join(const std::set<std::string>& v) {
  std::string r;
  for (auto& x : v) r += (r.empty() ? "" : ", ") + x;
  return "{" + r + "}";
}

// Exact set comparison; on mismatch prints expected, obtained and the difference.
static void check_set(const char* what, const std::set<std::string>& expected, const std::set<std::string>& got) {
  if (expected == got) return;
  std::fprintf(stderr, "CHECK failed: %s\n  expected: %s\n  obtained: %s\n", what, join(expected).c_str(), join(got).c_str());
  for (auto& x : got) if (!expected.count(x)) std::fprintf(stderr, "  unexpected extra: %s\n", x.c_str());
  for (auto& x : expected) if (!got.count(x)) std::fprintf(stderr, "  missing: %s\n", x.c_str());
  ++failures;
}

static std::vector<uint8_t> slurp(const std::string& p) {
  std::ifstream f(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(f), {}};
}

static bool load_fails_with(const std::vector<uint8_t>& bytes, const std::string& needle) {
  GuestMemory mem;
  TlsRegistry tls;
  try {
    ElfImage::load(mem, tls, ElfFile(bytes), [](const std::string&, const ElfSym&) { return std::optional<uint32_t>(0x1000); });
  } catch (const ElfError& e) {
    return std::string(e.what()).find(needle) != std::string::npos;
  }
  return false;
}

static void run_suite(const std::string& path) {
  std::printf("-- %s\n", path.c_str());
  GuestMemory mem;
  GuestArena arena(mem, 0x20000000, 0x1000000);  // thread blocks, data imports
  mem.map(0x7F000000, 0x100000, kProtRead | kProtWrite);
  const uint32_t sp = 0x7F100000;
  TlsRegistry tls;
  TrapTable traps(mem);
  register_tls_shims(traps, tls, mem);
  traps.register_shim("imp_add", [](CpuBackend& c) { c.set_reg(R0, c.reg(R0) + c.reg(R1)); });
  uint32_t imp_data_addr = arena.alloc(4, 4);
  uint32_t seventy_seven = 77;
  mem.write(imp_data_addr, &seventy_seven, 4);

  // ---- parser-level checks (nothing mapped)
  ElfFile parsed(slurp(path));
  CHECK(parsed.soname == "libm1.so");
  CHECK(parsed.needed.empty());
  std::set<std::string> imps;
  for (auto& s : parsed.imports()) imps.insert(s.name);
  // The "softtp" flavour reads the thread pointer through __aeabi_read_tp; the others use mrc p15.
  std::set<std::string> expected_imports{"imp_add", "imp_data", "weak_missing", "__tls_get_addr"};
  if (path.find("softtp") != std::string::npos) expected_imports.insert("__aeabi_read_tp");
  check_set("imports of the guest library", expected_imports, imps);
  CHECK(parsed.find_export("call_add") && parsed.find_export("counter"));
  CHECK(parsed.tls.present && parsed.tls.memsz >= 0x18 && parsed.tls.filesz == 8);

  // ---- load
  auto img = ElfImage::load(mem, tls, ElfFile(slurp(path)),
      [&](const std::string& name, const ElfSym& s) -> std::optional<uint32_t> {
        if (name == "imp_data") return imp_data_addr;      // data import
        if (name == "weak_missing") return std::nullopt;   // weak + unresolved -> 0
        (void)s;
        return traps.resolve(name);
      });
  CHECK(img->base() != 0 && img->tls_module() == 1);

  auto cpu = make_dynarmic_backend(mem);
  traps.attach(*cpu);
  auto fn = [&](const char* name) {
    auto a = img->find_symbol(name);
    if (!a) { std::fprintf(stderr, "missing symbol %s\n", name); ++failures; return 0u; }
    return *a;
  };
  auto call = [&](const char* name, std::initializer_list<uint32_t> args) { return cpu->call(fn(name), args, sp); };

  // ---- BSS is zero before anything runs; thread block + constructors
  uint32_t tp1 = tls.instantiate(mem, arena);
  CHECK(tp1 != 0 && tp1 % 16 == 0);
  cpu->set_thread_pointer(tp1);
  CHECK(call("bss_is_zero", {}) == 1);
  img->run_init(*cpu, sp);
  CHECK(call("get_counter", {}) == 210);  // (5 + 100) * 2: ARM ctor then Thumb ctor, in order

  // ---- relocations
  CHECK(call("call_add", {3, 4}) == 7);              // JUMP_SLOT -> trap -> shim
  CHECK(call("read_imp_direct", {}) == 77);          // GLOB_DAT to a data import
  CHECK(call("read_imp_via_ptr", {}) == 77);         // ABS32 against an import
  CHECK(call("call_via_table", {0, 21}) == 42);      // table entry 0: ARM function
  CHECK(call("call_via_table", {1, 21}) == 42);      // table entry 1: Thumb function (bit 0 set)
  CHECK(call("get_hidden", {}) == 11);
  CHECK(call("self_call", {5}) == 11);               // PLT call to an own symbol
  CHECK(call("weak_is_null", {}) == 1);
  CHECK(call("thumb_calls_arm", {5}) == 1010);       // Thumb -> ARM through the PLT
  std::string msg;
  CHECK(mem.read_cstring(call("get_message", {}), msg) && msg == "m1 core");
  uint64_t expect = 0;
  for (int i = 0; i < 200000; ++i) expect += (unsigned char)i;
  CHECK(call("bss_roundtrip", {}) == (uint32_t)expect);

  // ---- TLS
  CHECK(call("read_tp", {}) == tp1);                 // mrc p15 reads the thread pointer
  CHECK(call("get_tls_ie", {}) == 7);                // initial-exec, .tdata
  CHECK(call("get_tls_gd", {}) == 9);                // general-dynamic via __tls_get_addr
  CHECK(call("tls_zero_sum", {}) == 0);              // .tbss
  call("set_tls_ie", {100});
  call("set_tls_gd", {200});
  call("tls_zero_set", {5});
  uint32_t tp2 = tls.instantiate(mem, arena);
  CHECK(tp2 && tp2 != tp1);
  cpu->set_thread_pointer(tp2);                      // "another thread": fresh copy of the template
  CHECK(call("get_tls_ie", {}) == 7);
  CHECK(call("get_tls_gd", {}) == 9);
  CHECK(call("tls_zero_sum", {}) == 0);
  CHECK(call("read_tp", {}) == tp2);
  cpu->set_thread_pointer(tp1);                      // back: values persisted per thread
  CHECK(call("get_tls_ie", {}) == 100);
  CHECK(call("get_tls_gd", {}) == 200);
  CHECK(call("tls_zero_sum", {}) == 5);

  img->run_fini(*cpu, sp);  // no destructors in this lib: must be a no-op
  CHECK(traps.unimplemented().empty());
  if (path.find("softtp") != std::string::npos) CHECK(traps.has_shim("__aeabi_read_tp") && parsed.find_export("get_tls_ie"));
}

int main(int argc, char** argv) {
  std::string textrel;
  std::vector<std::string> libs;
  for (int i = 1; i < argc; ++i) {
    std::string a = argv[i];
    if (a.rfind("--textrel=", 0) == 0) textrel = a.substr(10);
    else libs.push_back(a);
  }
  if (libs.empty()) return 2;
  for (auto& l : libs) run_suite(l);

  // ---- DT_TEXTREL: relocations that patch the executable segment itself. The loader relocates before the final
  // page protections, so the library must load, the code pages must carry the relocated addresses and it must run.
  if (!textrel.empty()) {
    std::printf("-- %s\n", textrel.c_str());
    ElfFile parsed(slurp(textrel));
    CHECK(parsed.has_textrel);
    CHECK(parsed.imports().empty());
    GuestMemory mem;
    mem.map(0x7F000000, 0x100000, kProtRead | kProtWrite);
    TlsRegistry tls;
    auto img = ElfImage::load(mem, tls, ElfFile(slurp(textrel)),
        [](const std::string&, const ElfSym&) -> std::optional<uint32_t> { return std::nullopt; });
    TrapTable traps(mem);  // also provides the return-to-host stub that cpu->call() returns into
    auto cpu = make_dynarmic_backend(mem);
    traps.attach(*cpu);
    const uint32_t sp = 0x7F100000;
    auto call_abs = img->find_symbol("call_abs"), counter = img->find_symbol("g_counter");
    CHECK(call_abs && counter);
    if (call_abs && counter) {
      // The first relocated literal in the code points at g_counter: find it by scanning the code page.
      bool found = false;
      for (uint32_t a = *call_abs & ~1u; a < (*call_abs & ~1u) + 64; a += 4) {
        uint32_t v = 0; mem.read(a, &v, 4);
        if (v == *counter) found = true;
      }
      CHECK(found);
      CHECK(cpu->call(*call_abs, {}, sp) == 11);  // fp() -> bump -> 1; 1 * 10 + g_counter(1)
      CHECK(cpu->call(*call_abs, {}, sp) == 22);
    }
  }

  // ---- malformed / unsupported inputs are rejected with clear errors
  auto good = slurp(libs[0]);
  auto bad = good;
  bad.resize(100);
  CHECK(load_fails_with(bad, "outside the file") || load_fails_with(bad, "ELF"));
  bad = good; bad[0] = 'X';
  CHECK(load_fails_with(bad, "not an ELF"));
  bad = good; bad[4] = 2;  // ELFCLASS64
  CHECK(load_fails_with(bad, "32-bit"));
  bad = good; bad[18] = 3; bad[19] = 0;  // EM_386
  CHECK(load_fails_with(bad, "not an ARM"));
  bad = good; bad[16] = 2;  // ET_EXEC
  CHECK(load_fails_with(bad, "ET_DYN"));
  CHECK(load_fails_with({}, "ELF"));

  std::printf("%s\n", failures ? "FAIL" : "ok");
  return failures ? 1 : 0;
}
