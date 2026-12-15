# STATUS

**Current milestone: M0 (skeleton + CPU choice): code done, 2 checkpoints pending. Waiting for approval.**

## Done
- Repo layout, `.gitignore` (blocks apk/xapk/obb/dex/so/pvr), `CLAUDE.md`, plan in `docs/roadmap.md`.
- dynarmic (Vita3K fork, pinned) builds on desktop x86_64.
- `CpuBackend` interface + dynarmic backend, `GuestMemory` (4 GiB window), `TrapTable` (import -> `svc` stub).
- Tests (`ctest`): `m0_hello_arm`, `m0_hello_thumb` pass. They cover: add, import `puts` via trap, 64-bit math loop vs host,
  >4 args on the stack, unimplemented import -> clear error naming the symbol, CPU reusable after a fault.
  Guest images are built by us with clang+lld (ARM and Thumb).

## Pending in M0 (blocked by the environment, need the maintainer's call)
1. **NDK builds (x86_64 and arm64).** No NDK installed (`~/Android/Sdk` has no `ndk/`), `/home` has only ~2 GB free.
   Installing the NDK is roughly 1+ GB. Options: free disk space / install NDK to another disk, or I use /tmp (tmpfs, volatile).
2. **Device checkpoint (arm64 JIT).** Needs (1) plus `adb`. Until it passes, dynarmic arm64 is unverified (risk #1 of the plan).
3. Boost headers are not installed and there is no sudo; I used a header-only copy in scratch space
   (`-DBOOST_INCLUDEDIR=...`). `sudo dnf install boost-devel` would make this clean.
4. Patcher language: Python, confirmed (decisions.md D4). Confirmed.

## Known limitations / notes
- No arm cross-gcc and no qemu-user installed: guest tests are freestanding (clang+lld). C++ exceptions / pthread guest tests in M1
  need a runtime we write ourselves (decisions.md D5).
- Memory access goes through bounds-checked callbacks (slow); fastmem comes later.
- Repo licence not chosen yet (M6). Commits are authored as TheShannonDev (noreply email); nothing pushed.

## Missing imports per game
n/a (starts in M1).
