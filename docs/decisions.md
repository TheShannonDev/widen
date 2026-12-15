# Technical decisions

## D1. CPU engine: dynarmic, Vita3K fork, pinned (2026-12-15)
- Submodule `third_party/dynarmic` -> `Vita3K/dynarmic` @ `e6fc9c5d` (0BSD, pushed 2026-11, externals vendored).
  `azahar-emu/dynarmic` is the other active fork (last push 2026-09); upstream `merryhime/dynarmic` is gone (404).
- Everything sits behind `bridge::CpuBackend`; Unicorn (GPLv2) stays as a reserve and is NOT added now,
  so the repo licence is still free to choose (decide in M6).
- Status: x86_64 host backend verified (M0 tests). **arm64 host backend NOT verified yet** (needs NDK + phone,
  see STATUS.md). Decision is provisional until that checkpoint passes.

## D2. Import traps
Each import resolves to an ARM-mode stub `svc #idx ; bx lr` in a 512 KiB RWX region at 0xF0000000.
The SVC callback runs the 64-bit shim; `bx lr` then returns to the caller (ARM or Thumb, interworking is free).
`svc #0xFFFFFF` is "return to host", used by `CpuBackend::call`. Unimplemented imports log the symbol name and raise a guest fault.

## D3. Guest memory
4 GiB PROT_NONE window (+64 KiB slack), regions committed with `mmap(MAP_FIXED)`. M0 uses the memory callbacks
(bounds-checked); dynarmic `fastmem_pointer` is a later optimisation (M2/M4, measure first).

## D4. Patcher language: Python 3 (stdlib only)  [proposed]
zip rewrite + ELF `.dynsym` reading need no dependencies in Python; signing/zipalign call the Android build-tools.
Rust was the alternative; Python wins on iteration speed and because the heavy lifting is in the Java build tools anyway.
Revisit if the phone-side patcher (phase 3) needs a native binary.

## D5. Guest test libs: clang + lld, freestanding
The machine has no arm cross-gcc or sysroot (and no sudo). `clang --target=armv7a-linux-gnueabi -nostdlib` + `ld.lld`
builds ARM and Thumb test images with no libc. C++-with-exceptions / pthread tests (M1) need a libc/libc++ for the guest:
plan is freestanding tests with our own tiny runtime (own `__cxa_*`/unwinder stubs) unless a sysroot becomes available.

## D4 (confirmed 2026-12-15). Patcher: Python 3 stdlib only, calls external `apksigner` / `zipalign`.

## D5 (amended 2026-12-15). No guest mini-runtime for C++ exceptions / threads
Maintainer decision: do NOT build a mini runtime for C++-exception or pthread guest tests. M1 tests only segments,
relocations, init_array, Thumb/ARM interworking and TLS. Exceptions and threads are validated in M2 against the real
library, locally. (Supersedes the "own __cxa_*/unwinder stubs" plan of the first D5.)

## D6. Gate before M2
The device checkpoint (NDK x86_64 + arm64 builds, `adb`, arm64 JIT smoke test) must be done before M2 starts.
Maintainer frees disk space and installs boost-devel.

## D7. Git identity
Repo-local identity stays TheShannonDev (noreply email). No push without explicit confirmation.

## D8. ELF loader (M1)
- `ElfFile` parses (no side effects); `ElfImage::load` maps and relocates. Both live in `bridge/elf/`.
- Supported: ET_DYN ARMv7, PT_LOAD, REL (not RELA), DT_HASH or DT_GNU_HASH, DT_INIT/INIT_ARRAY/FINI/FINI_ARRAY,
  relocations NONE, ABS32, REL32, GLOB_DAT, JUMP_SLOT, RELATIVE, TLS_DTPMOD32/DTPOFF32/TPOFF32.
  Rejected with a clear error: RELA, Android packed relocs, RELR, TEXTREL, COPY, IRELATIVE.
- Symbol binding: a symbol the library itself defines wins (like DT_SYMBOLIC); otherwise the `SymbolResolver`
  decides. A weak import the resolver cannot provide becomes 0; a strong one fails the load, naming it.
  Data imports (e.g. `__stack_chk_guard`, `__sF`, `_ctype_`) are provided by the resolver as guest addresses; function
  imports resolve to trap stubs (D2).
- Final page protections are the union of the segment flags per page. GNU_RELRO is not re-protected yet.
- TLS: ARM variant I. Thread pointer = 8-byte TCB followed by every module's block; one `TlsRegistry` fixes the static
  layout, `instantiate()` makes a per-thread copy. TPIDRURO (`mrc p15,0,r,c13,c0,3`) is served by a CP15 coprocessor in the
  dynarmic backend; `__tls_get_addr` and `__aeabi_read_tp` are HLE shims. Only module-local TLS is supported (no TLS
  symbols imported from other libraries); fine for single-library apps, revisit if a bundled lib needs it.
- `GuestArena` is a bump allocator for loader-owned memory (thread blocks, data imports). It is NOT the guest `malloc` (M2).
- Constructors are called with (argc, argv, envp) = (0, 0, 0), as bionic does.
- Test gotcha: at -O2 clang's GlobalOpt evaluates simple static constructors at compile time and drops `init_array`,
  so the test library's counter is `volatile`.

## D9. Local-only checks against user-supplied APKs
`tools/elfinfo app.apk!* --load` maps the main native library without executing guest code and lists imports with no shim.
`tests/host/CMakeLists.txt` registers one `m1_local_*` test per APK found in `apk/` (git-ignored); CI has no `apk/`, so none run there.
Repo files never name a vendor or app; per-app results stay in `local/` (git-ignored).
