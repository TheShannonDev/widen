# Technical decisions

## D1. CPU engine: dynarmic, Vita3K fork, pinned (2026-12-15)
- Submodule `third_party/dynarmic` -> `Vita3K/dynarmic` @ `e6fc9c5d` (0BSD, pushed 2026-11, externals vendored).
  `azahar-emu/dynarmic` is the other active fork (last push 2026-09); upstream `merryhime/dynarmic` is gone (404).
- Everything sits behind `widen::CpuBackend`; Unicorn (GPLv2) stays as a reserve and is NOT added now,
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
- `ElfFile` parses (no side effects); `ElfImage::load` maps and relocates. Both live in `widen/elf/`.
- Supported: ET_DYN ARMv7, PT_LOAD, REL (not RELA), DT_HASH or DT_GNU_HASH, DT_INIT/INIT_ARRAY/FINI/FINI_ARRAY,
  relocations NONE, ABS32, REL32, GLOB_DAT, JUMP_SLOT, RELATIVE, TLS_DTPMOD32/DTPOFF32/TPOFF32.
  Rejected with a clear error: RELA, Android packed relocs, RELR, COPY, IRELATIVE.
  DT_TEXTREL is supported: the whole span is mapped RW, relocated, and only then given its final protections, so
  relocations that patch code pages need no special case (7 of the 15 local APKs have it; test `libm1_textrel.so`).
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

## D10. scan_insns (instruction-family scanner)
`tools/scan_insns <lib.so|app.apk> [--json] [--names]` counts instructions per family (BASE, VFP, NEON, ATOMIC, COPROCESSOR,
SVC_DIRECT, ARMV8_CRYPTO, ARMV8_CRC, ARMV8_OTHER, DIV, BARRIER, UNDECODABLE) and lists what the pinned dynarmic fork cannot
translate. JSON schema 1 is meant to feed the patcher's compatibility report.
- It uses dynarmic's own decoders and `A32::TranslateSingleInstruction`. "Not covered" means the translator would fall back to the
  interpreter or raise Undefined/Unpredictable/DecodeError (reason is reported; dynarmic `ASSERT` aborts are caught per instruction
  as `translator-assertion`).
- Function bounds: `.ARM.exidx` plus dynsym FUNC symbols; code ends at `.text` end (section headers) or at `.ARM.exidx`.
  ARM/Thumb mode: the symbol's Thumb bit when present, else the mode with the lower share of suspicious instructions (undecodable,
  SVC, coprocessor, not covered); ambiguous functions take the mode of the nearest unambiguous neighbour. Against functions whose
  symbol gives the truth the heuristic agrees 97-99 percent of the time (`--names` prints the agreement).
- Known noise: literal pools are skipped (ARM/Thumb LDR literal targets) but TBB/TBH jump tables and embedded data are not, so
  "unpredictable/undefined" and SVC counts are upper bounds. Treat families and coverage as a screening tool, not a verdict.
- Findings about the fork: it implements AES, SHA256 and ARM-mode CRC32; it does NOT cover SHA1, VMULL.P64 or Thumb-mode CRC32.
  Encodings for those were derived by assembling with clang and are verified by `tests/guest/scan_samples.s` + `check_scan_insns.py`.
- Widen supports only CP15 TPIDRURW/TPIDRURO (c13,c0,{2,3}) among coprocessor accesses; the report flags the rest.

## D11. Retarget (targetSdkVersion) and re-signing
- `--target-sdk N` (default 34) edits only `android:targetSdkVersion` in the binary `AndroidManifest.xml`, without apktool.
  Logic lives in `widen/apk/` (`widen_apk` library: C++ standard library only, no zlib, no filesystem or process code, so an
  Android app can reuse it through JNI). `tools/widen_retarget` is the desktop front end: edit manifest, rewrite and align the ZIP
  (zipalign semantics done in `widen_apk`: stored entries 4-byte aligned, stored `.so` 16 KiB aligned like `zipalign -P 16`),
  then sign through the SDK `apksigner` (which is apksig) with a local debug key (`~/.widen/debug.keystore`, created with
  `keytool`). The result is printed as JSON (`retarget.old_target_sdk`, `new_target_sdk`, ...) for the compatibility report.
  The Python patcher of D4 will call this tool until it has its own binding; it does not exist yet.
- The edit is in place when the attribute exists (same file size). If `<uses-sdk>` lacks the attribute it is inserted at its
  resource-id position (the string pool grows; string indices after the resource-mapped prefix shift and every reference is
  rewritten). If there is no `<uses-sdk>` one is created as the first child of `<manifest>`. Styled strings in the manifest are
  refused. Checked against `aapt2`-built manifests and every local APK (`aapt2 dump badging`, `apksigner verify`, `zipalign -c`).
- **Re-signing breaks updating over the original app.** The patched APK is signed with a different key (and usually a different
  package name, see the patcher plan), so Android refuses to install it over the original: the user must uninstall first, which
  deletes the app's data. Back up saves before patching. Apps that check their own signature, or rely on Play licensing or
  Play Services sign-in, may stop working.
- **Raising targetSdkVersion changes runtime behaviour**, because Android gates compatibility shims on it. Expect differences in
  storage (scoped storage: no raw access to `/sdcard`, files under the app's own directories still work), runtime permissions
  (must be requested at run time; old apps never ask), background execution and services, cleartext HTTP (blocked by default
  from targetSdk 28), implicit-intent and exported-component rules (from 31), and notification permission (33). A game that
  worked at its old target can therefore fail only because of the retarget; the compatibility list notes when `--target-sdk`
  was needed. The default of 34 is the lowest value current Android versions accept without the low-target-SDK block; use the
  lowest value that installs if a game misbehaves.
- Quick test path without retargeting: `adb install --bypass-low-target-sdk-block app.apk` (see `docs/building.md`).
