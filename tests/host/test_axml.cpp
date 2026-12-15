// Unit tests for widen/apk: AXML targetSdkVersion editing and APK rewriting. Every input is generated here; no
// third-party APK or manifest is used. The reader below is independent of the library's parser on purpose.
#include <cstdio>
#include <string>
#include <vector>

#include "apk/apk_rewrite.h"
#include "apk/axml.h"

using namespace widen::apk;

static int failures = 0;
#define CHECK(c)                                                                   \
  do {                                                                             \
    if (!(c)) { std::fprintf(stderr, "CHECK failed %s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } \
  } while (0)
#define CHECK_EQ(a, b)                                                                                               \
  do {                                                                                                               \
    auto va_ = (a); auto vb_ = (b);                                                                                  \
    if (!(va_ == vb_)) { std::fprintf(stderr, "CHECK_EQ failed %s:%d:\n  got:      %s\n  expected: %s\n", __FILE__, __LINE__, std::string(va_).c_str(), std::string(vb_).c_str()); ++failures; } \
  } while (0)

using Bytes = std::vector<uint8_t>;
static void p16(Bytes& b, uint32_t v) { b.push_back(v & 0xFF); b.push_back((v >> 8) & 0xFF); }
static void p32(Bytes& b, uint32_t v) { p16(b, v & 0xFFFF); p16(b, v >> 16); }
static uint32_t r16(const Bytes& b, size_t o) { return b[o] | (b[o + 1] << 8); }
static uint32_t r32(const Bytes& b, size_t o) { return r16(b, o) | (r16(b, o + 2) << 16); }

// ---------------------------------------------------------------- generator (written from the AXML format description)
struct Attr { uint32_t ns, name; int type; uint32_t data; };  // type 0x10 int, 0x03 string (data = string index)
struct El { uint32_t name; std::vector<Attr> attrs; };

static Bytes build_axml(bool utf8, const std::vector<std::string>& strings, const std::vector<uint32_t>& resmap,
                        const std::vector<El>& elements /* flat list, each start immediately followed by its end unless nested */,
                        const std::vector<int>& shape /* +1 = start element i, -1 = end */, uint32_t ns_prefix, uint32_t ns_uri) {
  Bytes data; std::vector<uint32_t> offs;
  for (auto& s : strings) {
    offs.push_back(uint32_t(data.size()));
    if (utf8) { data.push_back(uint8_t(s.size())); data.push_back(uint8_t(s.size())); data.insert(data.end(), s.begin(), s.end()); data.push_back(0); }
    else { p16(data, uint32_t(s.size())); for (char c : s) p16(data, uint8_t(c)); p16(data, 0); }
  }
  while (data.size() % 4) data.push_back(0);
  Bytes pool;
  p16(pool, 1); p16(pool, 28); p32(pool, uint32_t(28 + 4 * strings.size() + data.size()));
  p32(pool, uint32_t(strings.size())); p32(pool, 0); p32(pool, utf8 ? 0x100 : 0);
  p32(pool, uint32_t(28 + 4 * strings.size())); p32(pool, 0);
  for (auto o : offs) p32(pool, o);
  pool.insert(pool.end(), data.begin(), data.end());

  Bytes f;
  p16(f, 3); p16(f, 8); p32(f, 0);
  f.insert(f.end(), pool.begin(), pool.end());
  p16(f, 0x180); p16(f, 8); p32(f, 8 + 4 * uint32_t(resmap.size()));
  for (auto id : resmap) p32(f, id);
  p16(f, 0x100); p16(f, 16); p32(f, 24); p32(f, 1); p32(f, 0xFFFFFFFF); p32(f, ns_prefix); p32(f, ns_uri);
  size_t next = 0;
  std::vector<size_t> stack;
  for (int s : shape) {
    if (s > 0) {
      const El& e = elements[next]; stack.push_back(next++);
      p16(f, 0x102); p16(f, 16); p32(f, uint32_t(36 + 20 * e.attrs.size())); p32(f, 2); p32(f, 0xFFFFFFFF);
      p32(f, 0xFFFFFFFF); p32(f, e.name); p16(f, 20); p16(f, 20); p16(f, uint32_t(e.attrs.size())); p16(f, 0); p16(f, 0); p16(f, 0);
      for (auto& a : e.attrs) {
        p32(f, a.ns); p32(f, a.name); p32(f, a.type == 3 ? a.data : 0xFFFFFFFF);
        p16(f, 8); f.push_back(0); f.push_back(uint8_t(a.type)); p32(f, a.data);
      }
    } else {
      const El& e = elements[stack.back()]; stack.pop_back();
      p16(f, 0x103); p16(f, 16); p32(f, 24); p32(f, 3); p32(f, 0xFFFFFFFF); p32(f, 0xFFFFFFFF); p32(f, e.name);
    }
  }
  p16(f, 0x101); p16(f, 16); p32(f, 24); p32(f, 9); p32(f, 0xFFFFFFFF); p32(f, ns_prefix); p32(f, ns_uri);
  f[4] = uint8_t(f.size()); f[5] = uint8_t(f.size() >> 8); f[6] = uint8_t(f.size() >> 16); f[7] = uint8_t(f.size() >> 24);
  return f;
}

// Pool layout used by every variant (attribute names first, as aapt does): the resource map covers the first 4.
//  0 versionCode  1 versionName  2 minSdkVersion  3 label | 4 android | 5 <ns uri> | 6 manifest | 7 package
//  8 com.example.test | 9 uses-sdk | 10 application | 11 1.0
static const char* kUri = "http://schemas.android.com/apk/res/android";
static std::vector<std::string> base_strings() {
  return {"versionCode", "versionName", "minSdkVersion", "label", "android", kUri, "manifest", "package", "com.example.test",
          "uses-sdk", "application", "1.0"};
}
static const std::vector<uint32_t> kRes{0x0101021b, 0x0101021c, 0x0101020c, 0x01010001};

enum Variant { kBoth, kMinOnly, kNone };
static Bytes make_manifest(Variant v, bool utf8) {
  std::vector<El> els;
  std::vector<int> shape;
  els.push_back({6, {{0xFFFFFFFF, 7, 3, 8}, {5, 0, 0x10, 7}, {5, 1, 3, 11}}});  // manifest: package, versionCode=7, versionName="1.0"
  shape.push_back(1);
  if (v != kNone) {
    El u{9, {{5, 2, 0x10, 8}}};
    // For kBoth the target attribute needs its own name string: put it at the end of the resource-mapped prefix.
    els.push_back(u); shape.push_back(1); shape.push_back(-1);
  }
  els.push_back({10, {{5, 3, 3, 8}}});  // application label="com.example.test" (a string reference)
  shape.push_back(1); shape.push_back(-1); shape.push_back(-1);
  return build_axml(utf8, base_strings(), kRes, els, shape, 4, 5);
}

static Bytes make_manifest_with_target(bool utf8, uint32_t target) {
  // Strings: the target name is inserted at index 3 (inside the mapped prefix) so indices of later strings differ from base.
  std::vector<std::string> s{"versionCode", "versionName", "minSdkVersion", "targetSdkVersion", "label", "android", kUri, "manifest",
                             "package", "com.example.test", "uses-sdk", "application", "1.0"};
  std::vector<uint32_t> res{0x0101021b, 0x0101021c, 0x0101020c, 0x01010270, 0x01010001};
  std::vector<El> els;
  els.push_back({7, {{0xFFFFFFFF, 8, 3, 9}, {6, 0, 0x10, 7}, {6, 1, 3, 12}}});
  els.push_back({10, {{6, 2, 0x10, 8}, {6, 3, 0x10, target}}});
  els.push_back({11, {{6, 4, 3, 9}}});
  return build_axml(utf8, s, res, els, {1, 1, -1, 1, -1, -1}, 5, 6);
}

// ---------------------------------------------------------------- independent reader: one line per element
static std::string dump(const Bytes& f) {
  CHECK(f.size() == r32(f, 4));
  std::vector<std::string> strs; std::vector<uint32_t> res;
  std::string out;
  size_t pos = 8;
  while (pos < f.size()) {
    uint32_t type = r16(f, pos), size = r32(f, pos + 4);
    if (type == 1) {
      uint32_t n = r32(f, pos + 8), flags = r32(f, pos + 16), sstart = r32(f, pos + 20);
      for (uint32_t i = 0; i < n; ++i) {
        size_t p = pos + sstart + r32(f, pos + 28 + 4 * i);
        std::string s;
        if (flags & 0x100) { p += 2; size_t len = f[p - 1]; for (size_t k = 0; k < len; ++k) s += char(f[p + k]); }
        else { size_t len = r16(f, p); for (size_t k = 0; k < len; ++k) s += char(r16(f, p + 2 + 2 * k)); }
        strs.push_back(s);
      }
    } else if (type == 0x180) {
      for (size_t o = pos + 8; o < pos + size; o += 4) res.push_back(r32(f, o));
    } else if (type == 0x102) {
      out += strs.at(r32(f, pos + 20)) + "[";
      uint32_t cnt = r16(f, pos + 28);
      for (uint32_t i = 0; i < cnt; ++i) {
        size_t a = pos + 36 + 20 * i;
        uint32_t name = r32(f, a + 4);
        std::string n = strs.at(name), id;
        char b[16]; if (name < res.size()) { std::snprintf(b, sizeof b, "@%x", res[name]); id = b; }
        out += (i ? "," : "") + n + id + "=";
        out += f[a + 15] == 3 ? "\"" + strs.at(r32(f, a + 16)) + "\"" : std::to_string(r32(f, a + 16));
      }
      out += "]\n";
    }
    pos += size;
  }
  return out;
}

static const std::string kHead = "manifest[package=\"com.example.test\",versionCode@101021b=7,versionName@101021c=\"1.0\"]\n";

int main() {
  for (bool utf8 : {false, true}) {
    std::printf("-- %s pool\n", utf8 ? "UTF-8" : "UTF-16");

    // 1. attribute present: edited in place, same size, all else untouched
    {
      Bytes m = make_manifest_with_target(utf8, 10);
      Bytes orig = m;
      auto info = read_sdk(m);
      CHECK(info.has_uses_sdk && info.min_sdk == 8u && info.target_sdk == 10u);
      auto r = retarget(m, 34);
      CHECK(r.old_target == 10u && r.new_target == 34u && !r.added_attribute && !r.added_uses_sdk);
      CHECK(m.size() == orig.size());
      size_t diff = 0; for (size_t i = 0; i < m.size(); ++i) diff += m[i] != orig[i];
      CHECK(diff <= 4);  // only the 32-bit value (the type/size/raw words were already int-dec)
      CHECK_EQ(dump(m), kHead + "uses-sdk[minSdkVersion@101020c=8,targetSdkVersion@1010270=34]\napplication[label@1010001=\"com.example.test\"]\n");
      auto after = read_sdk(m);
      CHECK(after.min_sdk == 8u && after.target_sdk == 34u);
      // idempotent
      auto r2 = retarget(m, 34);
      CHECK(r2.old_target == 34u);
    }
    // 2. <uses-sdk> without the attribute: attribute and its name string are added, later string indices shift
    {
      Bytes m = make_manifest(kMinOnly, utf8);
      CHECK_EQ(dump(m), kHead + "uses-sdk[minSdkVersion@101020c=8]\napplication[label@1010001=\"com.example.test\"]\n");
      auto r = retarget(m, 34);
      CHECK(!r.old_target && r.added_attribute && !r.added_uses_sdk);
      CHECK_EQ(dump(m), kHead + "uses-sdk[minSdkVersion@101020c=8,targetSdkVersion@1010270=34]\napplication[label@1010001=\"com.example.test\"]\n");
      auto info = read_sdk(m);
      CHECK(info.min_sdk == 8u && info.target_sdk == 34u);
    }
    // 3. no <uses-sdk> at all: the element is created as the first child of the root
    {
      Bytes m = make_manifest(kNone, utf8);
      CHECK(!read_sdk(m).has_uses_sdk);
      auto r = retarget(m, 31);
      CHECK(!r.old_target && r.added_uses_sdk && r.added_attribute);
      CHECK_EQ(dump(m), kHead + "uses-sdk[targetSdkVersion@1010270=31]\napplication[label@1010001=\"com.example.test\"]\n");
      auto info = read_sdk(m);
      CHECK(info.has_uses_sdk && !info.min_sdk && info.target_sdk == 31u);
      // a second pass edits the element just created
      auto r2 = retarget(m, 34);
      CHECK(r2.old_target == 31u && !r2.added_uses_sdk);
      CHECK_EQ(dump(m), kHead + "uses-sdk[targetSdkVersion@1010270=34]\napplication[label@1010001=\"com.example.test\"]\n");
    }
  }

  // 4. malformed input is rejected, never crashes
  {
    Bytes bad{1, 2, 3};
    bool threw = false; try { read_sdk(bad); } catch (const AxmlError&) { threw = true; }
    CHECK(threw);
    Bytes m = make_manifest(kNone, false);
    for (size_t cut : {size_t(10), size_t(40), m.size() - 5}) {
      Bytes t(m.begin(), m.begin() + cut);
      threw = false; try { retarget(t, 34); } catch (const AxmlError&) { threw = true; }
      CHECK(threw);
    }
  }

  // 5. APK rewrite: replaced entry, dropped signature files, zipalign-style alignment, untouched entries byte-identical
  {
    struct E { std::string name; Bytes data; uint16_t method; };
    std::vector<E> es{{"AndroidManifest.xml", {1, 2, 3}, 0}, {"META-INF/MANIFEST.MF", {'x'}, 0}, {"META-INF/CERT.SF", {'y'}, 0},
                      {"META-INF/CERT.RSA", {'z'}, 0}, {"classes.dex", Bytes(100, 7), 0}, {"lib/armeabi-v7a/libx.so", Bytes(300, 9), 0},
                      {"res/a.png", Bytes(10, 5), 0}, {"resources.arsc", Bytes(33, 3), 0}};
    Bytes z; std::vector<size_t> offs;
    for (auto& e : es) {
      offs.push_back(z.size());
      p32(z, 0x04034B50); p16(z, 20); p16(z, 0); p16(z, e.method); p16(z, 0); p16(z, 0x21);
      p32(z, crc32(e.data.data(), e.data.size())); p32(z, uint32_t(e.data.size())); p32(z, uint32_t(e.data.size()));
      p16(z, uint32_t(e.name.size())); p16(z, 0); z.insert(z.end(), e.name.begin(), e.name.end()); z.insert(z.end(), e.data.begin(), e.data.end());
    }
    size_t cd = z.size();
    for (size_t i = 0; i < es.size(); ++i) {
      auto& e = es[i];
      p32(z, 0x02014B50); p16(z, 20); p16(z, 20); p16(z, 0); p16(z, e.method); p16(z, 0); p16(z, 0x21);
      p32(z, crc32(e.data.data(), e.data.size())); p32(z, uint32_t(e.data.size())); p32(z, uint32_t(e.data.size()));
      p16(z, uint32_t(e.name.size())); p16(z, 0); p16(z, 0); p16(z, 0); p16(z, 0); p32(z, 0); p32(z, uint32_t(offs[i]));
      z.insert(z.end(), e.name.begin(), e.name.end());
    }
    size_t cdsize = z.size() - cd;
    p32(z, 0x06054B50); p16(z, 0); p16(z, 0); p16(z, uint32_t(es.size())); p16(z, uint32_t(es.size())); p32(z, uint32_t(cdsize)); p32(z, uint32_t(cd)); p16(z, 0);

    RewriteOptions o;
    o.replace["AndroidManifest.xml"] = Bytes{9, 9, 9, 9, 9};
    Bytes out = rewrite_apk(z, o);
    CHECK(read_entry(out, "AndroidManifest.xml") == (Bytes{9, 9, 9, 9, 9}));
    CHECK(read_entry(out, "classes.dex") == Bytes(100, 7));
    CHECK(read_entry(out, "resources.arsc") == Bytes(33, 3));
    for (const char* gone : {"META-INF/MANIFEST.MF", "META-INF/CERT.SF", "META-INF/CERT.RSA"}) {
      bool threw = false; try { read_entry(out, gone); } catch (const ZipError&) { threw = true; }
      CHECK(threw);
    }
    // alignment: walk the local headers of the output
    size_t p = 0; int seen = 0;
    while (r32(out, p) == 0x04034B50) {
      uint32_t csize = r32(out, p + 18); size_t nl = r16(out, p + 26), xl = r16(out, p + 28);
      std::string name(out.begin() + p + 30, out.begin() + p + 30 + nl);
      size_t data = p + 30 + nl + xl;
      uint32_t want = name.rfind("lib/", 0) == 0 ? 16384 : 4;
      if (data % want) { std::fprintf(stderr, "%s data at %zu not aligned to %u\n", name.c_str(), data, want); ++failures; }
      ++seen; p = data + csize;
    }
    CHECK(seen == 5);
  }

  std::printf("%s\n", failures ? "FAIL" : "ok");
  return failures ? 1 : 0;
}
