// elfinfo: inspect an ARMv7 shared object (a file, or `apk-path!lib/armeabi-v7a/libX.so`).
//   elfinfo <lib.so | app.apk!path/in/apk.so | app.apk!*> [--load]
// Prints needed libs, exports count and imports. With --load it also maps the library into the guest
// window WITHOUT running any guest code, binding every import to a trap stub, and reports which
// imports have no implementation in the bridge yet.
#include <cstdio>
#include <fstream>
#include <iterator>
#include <set>

#include "elf/apk_zip.h"
#include "elf/elf_image.h"
#include "hle/tls_shims.h"
#include "hle/trap_table.h"

using namespace bridge;

// "app.apk!*" selects the main native library: the largest lib/armeabi-v7a/*.so that exports JNI_OnLoad.
static std::vector<uint8_t> load_bytes(const std::string& spec) {
  auto bang = spec.find('!');
  if (bang != std::string::npos) {
    ZipArchive zip(spec.substr(0, bang));
    std::string entry = spec.substr(bang + 1);
    if (entry != "*") return zip.read(entry);
    std::vector<uint8_t> best;
    for (auto& n : zip.names()) {
      if (n.rfind("lib/armeabi-v7a/", 0) != 0 || n.size() < 4 || n.compare(n.size() - 3, 3, ".so") != 0) continue;
      auto bytes = zip.read(n);
      try {
        if (ElfFile(bytes).find_export("JNI_OnLoad") && bytes.size() > best.size()) best = std::move(bytes);
      } catch (const ElfError&) {}
    }
    if (best.empty()) throw ElfError("no armeabi-v7a library exporting JNI_OnLoad in the APK");
    return best;
  }
  std::ifstream f(spec, std::ios::binary);
  if (!f) throw ElfError("cannot open " + spec);
  return {std::istreambuf_iterator<char>(f), {}};
}

int main(int argc, char** argv) {
  if (argc < 2) { std::fprintf(stderr, "usage: elfinfo <lib.so | app.apk!entry> [--load]\n"); return 2; }
  bool do_load = argc > 2 && std::string(argv[2]) == "--load";
  try {
    ElfFile file(load_bytes(argv[1]));
    std::printf("soname: %s\n", file.soname.c_str());
    for (auto& n : file.needed) std::printf("needed: %s\n", n.c_str());
    auto imps = file.imports();
    std::printf("exports: %zu, imports: %zu, relocations: %zu, tls: %s\n", file.exports().size(), imps.size(),
                file.relocs.size(), file.tls.present ? "yes" : "no");
    if (!do_load) {
      for (auto& s : imps) std::printf("import: %s%s\n", s.name.c_str(), s.weak() ? " (weak)" : "");
      return 0;
    }
    GuestMemory mem;
    TlsRegistry tls;
    TrapTable traps(mem);
    register_tls_shims(traps, tls, mem);
    auto img = ElfImage::load(mem, tls, std::move(file),
                              [&](const std::string& name, const ElfSym&) -> std::optional<uint32_t> {
                                return traps.resolve(name);
                              });
    std::printf("loaded at 0x%08x (no guest code executed)\n", img->base());
    auto missing = traps.unimplemented();
    std::printf("missing imports: %zu\n", missing.size());
    for (auto& n : missing) std::printf("  %s\n", n.c_str());
  } catch (const std::exception& e) {
    std::fprintf(stderr, "error: %s\n", e.what());
    return 1;
  }
  return 0;
}
