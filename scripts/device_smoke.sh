#!/usr/bin/env bash
# Runs the bridge's own tests on a connected Android device (or emulator) via adb.
# Uses only guest code written for this project (tests/guest); no third-party app is involved.
#
#   scripts/device_smoke.sh <android-build-dir> [adb-serial]
#
# <android-build-dir> is a CMake build made with the NDK toolchain (see docs/building.md).
set -u
BUILD="${1:?usage: device_smoke.sh <android-build-dir> [adb-serial]}"
ADB=(adb)
[ -n "${2:-}" ] && ADB=(adb -s "$2")
DIR=/data/local/tmp/bridge-smoke

if ! "${ADB[@]}" get-state >/dev/null 2>&1; then
  echo "no device: connect one with USB debugging and accept the prompt (adb devices)"; exit 3
fi
echo "device: $("${ADB[@]}" shell getprop ro.product.model | tr -d '\r') abi=$("${ADB[@]}" shell getprop ro.product.cpu.abi | tr -d '\r') android=$("${ADB[@]}" shell getprop ro.build.version.release | tr -d '\r')"

"${ADB[@]}" shell "rm -rf $DIR && mkdir -p $DIR" || exit 1
for f in tests/host/test_m0 tests/host/test_m1 tests/guest/hello_arm.elf tests/guest/hello_thumb.elf \
         tests/guest/libm1.so tests/guest/libm1_gnuhash.so tests/guest/libm1_softtp.so; do
  "${ADB[@]}" push -q "$BUILD/$f" "$DIR/" || { echo "missing $BUILD/$f"; exit 1; }
done
"${ADB[@]}" shell "chmod +x $DIR/test_m0 $DIR/test_m1"

rc=0
run() {  # run <label> <command...>
  local label="$1"; shift
  out=$("${ADB[@]}" shell "cd $DIR && $* 2>&1; echo EXIT=\$?" | tr -d '\r')
  code=$(printf '%s\n' "$out" | sed -n 's/^EXIT=//p' | tail -1)
  printf '%-22s exit=%s\n' "$label" "$code"
  [ "$code" = 0 ] || { printf '%s\n' "$out" | sed 's/^/    /'; rc=1; }
}
run m0_hello_arm   ./test_m0 hello_arm.elf
run m0_hello_thumb ./test_m0 hello_thumb.elf
run m1_loader      ./test_m1 libm1.so libm1_gnuhash.so libm1_softtp.so
[ $rc = 0 ] && echo "ALL PASSED" || echo "FAILURES (see above)"
exit $rc
