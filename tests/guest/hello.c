// Tiny freestanding ARM32 guest used by the M0 test. Not from any game.
// Flat image linked at 0x10000; `entry` is the first function, `puts` is an import
// resolved by the test to a trap stub.
int puts(const char *s);
int unimpl_import(int x);

__attribute__((section(".text.entry"), noinline))
int entry(int a, int b) {
  puts("hello from arm32");
  return a + b;
}

__attribute__((noinline)) int use_missing(int x) { return unimpl_import(x) + 1; }

// 64-bit math + a loop, to exercise more than trivial codegen.
__attribute__((noinline)) unsigned long long mix(unsigned n) {
  unsigned long long acc = 0x123456789abcdefULL;
  for (unsigned i = 0; i < n; ++i) acc = acc * 6364136223846793005ULL + 1442695040888963407ULL;
  return acc;
}
