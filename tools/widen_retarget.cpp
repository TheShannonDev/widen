// widen_retarget: raises android:targetSdkVersion of an APK so current Android versions accept it, then aligns
// (zipalign semantics, done by widen_apk) and signs it with a local debug key through apksigner (which uses apksig).
//
//   widen_retarget in.apk out.apk [--target-sdk N] [--keystore ks] [--apksigner path] [--no-sign] [--report r.json]
//
// Desktop front end only: the manifest/ZIP logic lives in widen/apk/ (standard library only) for reuse in an app.
#include <spawn.h>
#include <sys/wait.h>
#include <zlib.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include "apk/apk_rewrite.h"
#include "apk/axml.h"

extern char** environ;
namespace fs = std::filesystem;

static std::vector<uint8_t> inflate_raw(const uint8_t* d, size_t csize, size_t usize) {
  std::vector<uint8_t> out(usize);
  z_stream s{};
  if (inflateInit2(&s, -15) != Z_OK) throw widen::apk::ZipError("inflateInit failed");
  s.next_in = const_cast<uint8_t*>(d); s.avail_in = uint32_t(csize);
  s.next_out = out.data(); s.avail_out = uint32_t(usize);
  int rc = inflate(&s, Z_FINISH);
  inflateEnd(&s);
  if (rc != Z_STREAM_END) throw widen::apk::ZipError("cannot inflate the manifest");
  return out;
}

static int run(const std::vector<std::string>& argv) {
  std::vector<char*> a;
  for (auto& s : argv) a.push_back(const_cast<char*>(s.c_str()));
  a.push_back(nullptr);
  pid_t pid;
  if (posix_spawnp(&pid, a[0], nullptr, nullptr, a.data(), environ) != 0) return -1;
  int st = 0;
  waitpid(pid, &st, 0);
  return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static std::string find_tool(const char* name, const std::string& explicit_path, const char* env) {
  if (!explicit_path.empty()) return explicit_path;
  if (const char* e = std::getenv(env)) return e;
  std::vector<std::string> roots;
  for (const char* v : {"ANDROID_HOME", "ANDROID_SDK_ROOT"}) if (const char* r = std::getenv(v)) roots.push_back(r);
  if (const char* h = std::getenv("HOME")) roots.push_back(std::string(h) + "/Android/Sdk");
  for (auto& r : roots) {
    std::string best;
    std::error_code ec;
    for (auto& d : fs::directory_iterator(fs::path(r) / "build-tools", ec))
      if (fs::exists(d.path() / name) && d.path().string() > best) best = d.path().string();
    if (!best.empty()) return best + "/" + name;
  }
  return name;  // PATH
}

int main(int argc, char** argv) {
  std::string in, out, ks, signer, report;
  unsigned target = 34;
  bool sign = true;
  for (int i = 1; i < argc; ++i) {
    std::string a = argv[i];
    auto val = [&]() -> std::string { if (i + 1 >= argc) { std::fprintf(stderr, "missing value for %s\n", a.c_str()); std::exit(2); } return argv[++i]; };
    if (a == "--target-sdk") target = unsigned(std::strtoul(val().c_str(), nullptr, 10));
    else if (a == "--keystore") ks = val();
    else if (a == "--apksigner") signer = val();
    else if (a == "--report") report = val();
    else if (a == "--no-sign") sign = false;
    else if (in.empty()) in = a;
    else if (out.empty()) out = a;
    else { std::fprintf(stderr, "unexpected argument %s\n", a.c_str()); return 2; }
  }
  if (in.empty() || out.empty() || target < 1 || target > 1000) {
    std::fprintf(stderr, "usage: widen_retarget in.apk out.apk [--target-sdk N] [--keystore ks] [--apksigner path] [--no-sign] [--report r.json]\n");
    return 2;
  }
  try {
    std::ifstream f(in, std::ios::binary);
    if (!f) throw std::runtime_error("cannot open " + in);
    std::vector<uint8_t> apk{std::istreambuf_iterator<char>(f), {}};
    auto manifest = widen::apk::read_entry(apk, "AndroidManifest.xml", inflate_raw);
    auto before = widen::apk::read_sdk(manifest);
    auto res = widen::apk::retarget(manifest, target);
    widen::apk::RewriteOptions opt;
    opt.replace["AndroidManifest.xml"] = manifest;
    auto result = widen::apk::rewrite_apk(apk, opt);
    { std::ofstream o(out, std::ios::binary | std::ios::trunc); o.write(reinterpret_cast<const char*>(result.data()), std::streamsize(result.size())); }

    bool signed_ok = false;
    if (sign) {
      if (ks.empty()) {
        const char* h = std::getenv("HOME");
        fs::path dir = fs::path(h ? h : ".") / ".widen";
        fs::create_directories(dir);
        ks = (dir / "debug.keystore").string();
      }
      if (!fs::exists(ks)) {
        std::fprintf(stderr, "creating local debug key %s\n", ks.c_str());
        if (run({"keytool", "-genkeypair", "-keystore", ks, "-alias", "widendebug", "-keyalg", "RSA", "-keysize", "2048", "-validity", "10000",
                 "-storepass", "android", "-keypass", "android", "-dname", "CN=Widen Debug"}) != 0)
          throw std::runtime_error("keytool failed");
      }
      std::string tool = find_tool("apksigner", signer, "WIDEN_APKSIGNER");
      if (run({tool, "sign", "--ks", ks, "--ks-key-alias", "widendebug", "--ks-pass", "pass:android", "--key-pass", "pass:android", out}) != 0)
        throw std::runtime_error("apksigner failed (" + tool + ")");
      signed_ok = true;
    }

    char buf[512];
    auto num = [](std::optional<uint32_t> v) { return v ? std::to_string(*v) : std::string("null"); };
    std::snprintf(buf, sizeof buf,
                  "{\"schema\":1,\"retarget\":{\"old_target_sdk\":%s,\"new_target_sdk\":%u,\"min_sdk\":%s,\"had_uses_sdk\":%s,"
                  "\"added_uses_sdk\":%s,\"added_attribute\":%s,\"aligned\":true,\"signed\":%s,\"signature\":\"local debug key\"}}\n",
                  num(res.old_target).c_str(), res.new_target, num(before.min_sdk).c_str(), before.has_uses_sdk ? "true" : "false",
                  res.added_uses_sdk ? "true" : "false", res.added_attribute ? "true" : "false", signed_ok ? "true" : "false");
    std::fputs(buf, stdout);
    if (!report.empty()) { std::ofstream r(report); r << buf; }
    return 0;
  } catch (const std::exception& e) {
    std::fprintf(stderr, "error: %s\n", e.what());
    return 1;
  }
}
