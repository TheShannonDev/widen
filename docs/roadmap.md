# Widen roadmap

Goal: run 32-bit ARMv7 Android native libraries on 64-bit-only devices. An arm64 shared library
(the Widen runtime) with the same name as the original loads the original ARMv7 `.so` as data, maps it like a
dynamic linker would, and executes it through a CPU JIT. Every imported system function is a 64-bit shim
(HLE: high-level emulation); no 32-bit libc is loaded.

## Golden rule
This repo contains nothing from any third-party app: no APK, `.so`, assets, Java classes or decompiled
snippets. Users supply their own APK; the patcher runs locally. CI never downloads or uses an app.
Tests use tiny ARM32 libraries written for this project.

## Architecture
```
patched APK (arm64-v8a)
 |- original classes.dex            (runs unchanged)
 |- lib/arm64-v8a/lib<Name>.so      <- Widen runtime, same name as the original lib
 |- lib/armeabi-v7a/lib<Name>.so    <- original, read as data by Widen
 '- assets/                         (unchanged)
```
Runtime: `JNI_OnLoad` of the Widen runtime finds the APK, reads the ARMv7 `.so`, maps segments, applies relocations,
binds imports to trap stubs, runs `init_array`, creates the guest environment and calls the guest `JNI_OnLoad`.
Native methods registered with the VM are thunks that marshal arguments into the guest.

Repo layout: `widen/{cpu,elf,mem,hle,gles,jni,entry}`, `patcher/`, `tests/{guest,host}`, `docs/`.

## Key technical points
- CPU engine behind `CpuBackend`: dynarmic (A32 frontend, 0BSD); Unicorn is a GPLv2 reserve, not used.
- Guest memory: a 4 GiB reserved window; guest pointer = 32-bit offset from the window base.
- Calling convention: armeabi-v7a is softfp (floats travel in integer registers; doubles in aligned pairs).
  Shims are generated from a signature DSL instead of hand-written marshalling. Variadics parse the format string.
- Imports become `svc #n; bx lr` stubs; unimplemented symbols log their name and fault.
- 32-bit layouts of pthread/stdio/stat types differ from the host: use host-side object tables keyed by guest address.
- Each guest thread gets its own CPU instance sharing the memory window.
- GLES: shims translate guest pointers to host pointers and forward to the host driver; compressed texture
  formats the GPU lacks (e.g. PVRTC) are decoded in the shim.
- JNI: fake `JNIEnv`/`JavaVM` tables in guest memory, handles mapped to real global refs, native method
  signatures discovered by reflection.

## Test strategy
1. Desktop Linux harness (no Android): loader, relocations, HLE, math, threads.
2. Android x86_64 (Waydroid or emulator): real Java/JNI/GL integration. The patcher needs a
   `--target x86_64` mode that adds the x86_64 runtime and removes the original x86 libs.
3. Real device, at checkpoints only: arm64 JIT smoke test (M0), GPU/texture formats and audio (M3),
   performance and thermals (M4), each new app, and before each release.

## Milestones (stop for approval after each)
- **M0** Skeleton, `CpuBackend`, dynarmic on desktop x86_64, NDK x86_64/arm64 builds, trivial guest
  with an import trap on desktop and device.
- **M1** ARMv7 ELF loader: segments, relocations, `init_array`, Thumb/ARM interworking, TLS. Test with
  our own guest libs; then list missing imports of a user-supplied library (local only).
- **M2** Basic HLE: libc, libm, pthread, stdio, dl, log, assets; signature generator; run guest
  `JNI_OnLoad` to completion. C++ exceptions and threads are validated here against the real library.
- **M3** GLES bridge, enough fake JNI, first frame; texture-format and audio checks.
- **M4** Playable first target: input, pause/resume, threads, saves, ads neutralised; measure fps/thermals.
- **M5** Remaining apps from the same engine; per-app notes in `docs/games.md` (symbol names only).
- **M6** Release: README, patcher guide, prebuilt runtime, CI without any app, licence.

## Patcher
`patcher patch --apk in.apk --out out.apk [--target arm64|x86_64] [--package-suffix .arm64]`
Python 3 stdlib only; calls external `zipalign` and `apksigner`. Steps: read the APK as a zip, identify the
game library (exports `JNI_OnLoad` and `Java_*`), add the Widen runtime and stub libs, keep `armeabi-v7a` and assets,
adjust the manifest if needed, align and sign with a local debug key, print a compatibility report
(imports Widen does not implement yet).

## Risks
1. dynarmic arm64 host backend stability (mitigation: pinned active fork, Unicorn reserve).
2. GPU lacks PVRTC (mitigation: decode in the shim).
3. 32-bit mutex/cond layouts (mitigation: host object table).
4. Java-side calls into removed ad libraries (mitigation: no-op stub exports or smali patch).
5. Integrity/licence checks in the app's Java code.
6. Sustained JIT performance and heat.

## Out of scope
Recompiling apps from source, distributing third-party binaries, bypassing purchases, static
ARMv7 -> AArch64 recompilation (plan B only).

## Later: generic converter
Nothing in the engine is app-specific. Possible phases: generic patcher with compatibility report and
XAPK/APKS support; an on-device patcher app; wider HLE coverage (OpenSL ES, EGL, zlib, libc++_shared,
sockets, more JNI). Limits: works best with self-contained apps; apps depending on Play Services, licence
checks or signature checks may break because the patched APK has a different signature.

## Phone app phase (not started; no GUI exists yet)
- Patcher screen option: one switch "Atualizar nível de API (targetSdk)" (English UI string: "Update API level (targetSdk)")
  with a numeric field, default 34. It calls the `widen_apk` library (`widen/apk/`, no desktop dependencies) through JNI,
  then signs with the on-device key. Nothing else about targetSdk is exposed in the first version.
