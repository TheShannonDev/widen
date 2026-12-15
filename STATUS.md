# STATUS

## Since the gate (before M2)
- Backend: dynarmic page-table fast path, global exclusive monitor (`atomic_ref` exclusive stores).
- `tools/scan_insns` added (D10) with a self-test; run on the 15 local APKs, results in `local/scan/` (git-ignored).
  Main findings: no direct-SVC/coprocessor use beyond decoding noise; dynarmic gaps are SHA1, VMULL.P64, Thumb CRC32, which
  appear only as probable data-in-code. Four games ship only `lib/armeabi` (ARMv5/6) code; one has no native libs.
- Loader: DT_TEXTREL now supported (7 of 15 local APKs need it); `m1_loader` covers it with our own guest lib.
- Retarget (`--target-sdk`): `widen/apk/` library + `tools/widen_retarget` (D11). Unit test `apk_axml` (generated manifests, both string
  pool encodings, three cases, truncation, ZIP alignment). Also run on all 15 local APKs: `aapt2` reads the result as target 34,
  `apksigner verify` and `zipalign -c -P 16 4` pass. No GUI exists yet; the app switch is noted in `docs/roadmap.md`.
- `ctest`: 20/20 (now incl. `apk_axml`); before that 19/19 on desktop (9 generic + 10 local-only `m1_local_*`, one per APK in `apk/`; `elfinfo app.apk!*` now falls back to
  `lib/armeabi` and to libraries without `JNI_OnLoad`).

**Current state: M1 approved (2026-12-15). Gate before M2 (device checkpoint): PASSED on the device, waiting for the maintainer's approval before M2.**

## Gate: NDK builds + device checkpoint (D6)
| Item | Result |
|---|---|
| NDK r29, `x86_64` build (API 24) | OK: widen, dynarmic (x64 backend), tests and `elfinfo` compile and link |
| NDK r29, `arm64-v8a` build (API 24) | OK: same targets with the dynarmic **arm64** backend compile and link; binaries verified AArch64 |
| arm64 JIT smoke test on the phone (SM-S942B, Android 17, arm64-v8a): `m0_hello_arm`, `m0_hello_thumb`, `m1_loader` | **PASSED** (all exit 0; `scripts/device_smoke.sh`). The dynarmic arm64 backend runs ARM and Thumb guests, relocations, constructors and TLS correctly |
| x86_64 on Android (emulator/Waydroid) | not run (an AVD exists but was not started; not requested) |

First device run: `m1_loader` failed one check, the guest library's import set. Cause: the NDK clang compiles
initial-exec TLS with a call to `__aeabi_read_tp`, the desktop clang reads TPIDRURO (`mrc`), so the NDK-built guest had one
more import. The loader was right (it reported the real import list); every functional check had passed. Fix, without
loosening the check: the test now prints expected/obtained/difference for set mismatches, the main guest libs pin
`-mtp=cp15` (identical import set with any compiler), and a new `libm1_softtp.so` (`-mtp=soft`) is checked against its exact
expected set including `__aeabi_read_tp`, so that shim is exercised for real. Re-run on the device: all pass.
(The `[widen] unimplemented import 'unimpl_import'` line in the M0 output is expected: that test triggers it on purpose.)

Still not done: x86_64-on-Android (emulator/Waydroid) run; performance/thermal numbers (M4).

Notes from the gate:
- The NDK lives in tmpfs scratch space (`/home` still has ~2 GB free), so it disappears on reboot; builds were done there.
- Fixed: guest test images are now linked `-no-pie` (the NDK clang defaults to PIE, which broke the freestanding guest link).
- Boost is still not system-installed (`boost-devel` pending); NDK builds also need `-DCMAKE_FIND_ROOT_PATH_MODE_INCLUDE=BOTH`.


## M1 results
- `widen/elf/`: `ElfFile` (parser), `ElfImage` (loader), `TlsRegistry`, `ZipArchive` (APK entry reader, zlib).
  `widen/hle/tls_shims`: `__tls_get_addr`, `__aeabi_read_tp`. CP15 TPIDRURO in the dynarmic backend.
- `ctest` (9/9 pass; 3 are generic, 6 are local-only, see below):
  - `m1_loader` runs our own `libm1.so` (ARM + Thumb + TLS, built twice: SysV hash and GNU hash) and checks: parsing
    (soname, imports, exports, TLS template), failed load names the unresolved strong import, BSS zero + 200 KB BSS
    round trip, constructors in order (ARM then Thumb), JUMP_SLOT / GLOB_DAT / ABS32 / RELATIVE (ARM and Thumb entries in
    a function-pointer table), PLT call to an own symbol, Thumb->ARM interworking, weak unresolved = 0, initial-exec
    and general-dynamic TLS, per-thread TLS isolation across two thread pointers, `mrc p15` thread pointer, and rejection of
    truncated / non-ELF / 64-bit / non-ARM / ET_EXEC input. A mutation check confirmed the assertions fail when expected.
  - `m1_local_*` (only when `apk/` has APKs): loads each app's main library without executing any guest code.
- All six local APKs: main library loads (17k+ relocations applied each), no errors.
  Missing-import counts (no shims exist yet): 329, 338, 321, 314, 315, 321; 278 are common to all six, 386 distinct overall.
  Lists are in `local/missing/` (git-ignored).
- Finding for M2: five imports are **data objects**, not functions: `__sF`, `_ctype_`, `_tolower_tab_`, `_toupper_tab_`,
  `__stack_chk_guard`. The resolver must return guest addresses of real data for them.
- The real libraries use only REL, SysV hash, RELATIVE / JUMP_SLOT / GLOB_DAT / ABS32, `init_array`, no TLS, no packed relocs.

## Not covered by M1 tests (be aware)
- `R_ARM_REL32` as a *dynamic* relocation: implemented, but lld will not emit one for our test lib and the real libs have
  none, so it is untested.
- Final page protections (RX text / RW data) are applied but not asserted by a test.
- C++ exceptions and threads: deliberately deferred to M2 against the real library (D5). Exception unwinding needs
  `.ARM.exidx` lookup (`__aeabi_unwind_cpp_*`, `dl_unwind_find_exidx`): to be handled in M2.

## M0 (done earlier)
- Repo layout, `.gitignore` (blocks apk/xapk/obb/dex/so/pvr), `CLAUDE.md`, plan in `docs/roadmap.md`.
- dynarmic (Vita3K fork, pinned) builds on desktop x86_64.
- `CpuBackend` interface + dynarmic backend, `GuestMemory` (4 GiB window), `TrapTable` (import -> `svc` stub).
- Tests: `m0_hello_arm`, `m0_hello_thumb` pass. They cover: add, import `puts` via trap, 64-bit math loop vs host,
  >4 args on the stack, unimplemented import -> clear error naming the symbol, CPU reusable after a fault.
  Guest images are built by us with clang+lld (ARM and Thumb).

## Pending in M0 (environment; maintainer is freeing disk and installing boost-devel)
1. **NDK builds (x86_64 and arm64).** No NDK installed (`~/Android/Sdk` has no `ndk/`), `/home` has only ~2 GB free.
   Installing the NDK is roughly 1+ GB. Options: free disk space / install NDK to another disk, or I use /tmp (tmpfs, volatile).
2. **Device checkpoint (arm64 JIT).** Needs (1) plus `adb`. Until it passes, dynarmic arm64 is unverified (risk #1 of the plan).
3. Boost headers are not installed and there is no sudo; I used a header-only copy in scratch space
   (`-DBOOST_INCLUDEDIR=...`). `sudo dnf install boost-devel` would make this clean.
4. Patcher language: Python stdlib + external zipalign/apksigner (decided, D4).

## Known limitations / notes
- No arm cross-gcc and no qemu-user installed: guest tests are freestanding (clang+lld). No guest mini-runtime will be
  built for C++ exception / thread tests; those are validated in M2 against the real library (decisions.md D5).
- Memory access goes through bounds-checked callbacks (slow); fastmem comes later.
- Repo licence not chosen yet (M6). Commits are authored as TheShannonDev (noreply email); nothing pushed.

## Missing imports per game
Counts in the M1 section; full lists stay local (`local/missing/`, git-ignored).
