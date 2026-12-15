# Building

## Desktop (x86_64 Linux)
Needs: cmake, ninja, gcc/g++ (or clang), clang + lld (guest test libs), zlib, Boost headers.

    cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
    cmake --build build && ctest --test-dir build --output-on-failure

If Boost is not installed system-wide, point at a header-only copy with `-DBoost_INCLUDE_DIR=/path/to/boost-headers`.

## Android (NDK)
Tested with NDK r29. Guest test libraries are always built by the host/NDK clang for `armv7a` and are
independent of the target ABI.

    NDK=/path/to/android-ndk-r29
    for abi in arm64-v8a x86_64; do
      cmake -S . -B build-$abi -G Ninja -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_TOOLCHAIN_FILE=$NDK/build/cmake/android.toolchain.cmake \
        -DANDROID_ABI=$abi -DANDROID_PLATFORM=android-24 \
        -DBoost_INCLUDE_DIR=/path/to/boost-headers -DCMAKE_FIND_ROOT_PATH_MODE_INCLUDE=BOTH
      cmake --build build-$abi
    done

The `-DCMAKE_FIND_ROOT_PATH_MODE_INCLUDE=BOTH` is needed so the NDK toolchain file lets CMake see host Boost headers.

## Device smoke test
    scripts/device_smoke.sh build-arm64-v8a      # real arm64 phone: the arm64 JIT checkpoint
    scripts/device_smoke.sh build-x86_64         # x86_64 emulator / Waydroid

Pushes `test_m0`, `test_m1` and the guest images to `/data/local/tmp/widen-smoke` and runs them.

## Retarget an APK (targetSdkVersion)
Android 14 and newer refuse to install apps that target an old API level. Raise it in a copy of your APK:

    build/widen_retarget in.apk out.apk --target-sdk 34      # default 34; aligns and signs with a local debug key
    # needs apksigner (Android SDK build-tools, found via ANDROID_HOME or PATH) and keytool (a JDK)

The JSON on stdout (also `--report file.json`) records the old and the new value. The patched APK has a different signature,
so uninstall the original first (this deletes its data); see `docs/decisions.md` D11 for the behaviour changes to expect.

Shortcut for quick tests, without touching the APK (needs a device with developer options, Android 14+):

    adb install --bypass-low-target-sdk-block app.apk

This skips the install block only; it does not make an arm64-only device run 32-bit code, and it is for testing, not for users.
