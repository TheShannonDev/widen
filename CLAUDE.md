# CLAUDE.md (Widen)

## Golden rule
This public repo contains NOTHING from the game vendor: no APK, no `.so`, no assets,
no Java classes, no decompiled snippets. Never commit `*.apk`, `*.xapk`, `*.obb`, `*.dex`, `*.so`
(outside `third_party/`). The user's own APKs live in `apk/` (git-ignored) and are only read locally.
CI and tests never use a game; tests use tiny ARM32 libs written by us (`tests/guest/`).

## Language
EVERYTHING in the repo is English: code, comments, docs, README, commit messages, test names. (Chat with the maintainer is in Portuguese; keep Portuguese out of files.)

## Git
Commits are authored as TheShannonDev (local repo config, noreply email). GitHub operations go
through the `TheShannonDev` gh account. Do not push or create releases without being asked.

## Workflow
Follow `docs/roadmap.md`. Stop at the end of each milestone: run tests, update `STATUS.md`,
log decisions in `docs/decisions.md`, wait for approval.

## Build / test (desktop x86_64)
    cmake -S . -B build -G Ninja && cmake --build build && ctest --test-dir build --output-on-failure
Guest test libs are built with clang (`--target=armv7a-linux-gnueabi`) + lld, freestanding
(no cross-gcc/sysroot needed).
