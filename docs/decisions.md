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
