add_executable(test_m0 test_m0.cpp)
target_link_libraries(test_m0 PRIVATE widen)
add_dependencies(test_m0 guest_libs)
foreach(mode arm thumb)
  add_test(NAME m0_hello_${mode}
           COMMAND test_m0 ${GUEST_DIR}/hello_${mode}.elf)
endforeach()

add_executable(test_m1 test_m1.cpp)
target_link_libraries(test_m1 PRIVATE widen)
add_dependencies(test_m1 guest_m1)
add_test(NAME m1_loader COMMAND test_m1 ${GUEST_DIR}/libm1.so ${GUEST_DIR}/libm1_gnuhash.so ${GUEST_DIR}/libm1_softtp.so --textrel=${GUEST_DIR}/libm1_textrel.so)

add_executable(test_axml test_axml.cpp)
target_link_libraries(test_axml PRIVATE widen_apk)
add_test(NAME apk_axml COMMAND test_axml)

# Local-only checks against APKs the developer put in apk/ (git-ignored). Never registered in CI,
# where the directory does not exist. Loads each game's main library without running any guest code.
file(GLOB LOCAL_APKS ${PROJECT_SOURCE_DIR}/apk/*.apk)
set(apk_index 0)
foreach(apk ${LOCAL_APKS})
  math(EXPR apk_index "${apk_index} + 1")
  add_test(NAME m1_local_${apk_index} COMMAND elfinfo "${apk}!*" --load)
  set_tests_properties(m1_local_${apk_index} PROPERTIES PASS_REGULAR_EXPRESSION "loaded at 0x|no native library for ARM")
endforeach()

find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
  add_test(NAME scan_insns_selftest
           COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/tools/check_scan_insns.py
                   $<TARGET_FILE:scan_insns> ${GUEST_DIR}/libscan_samples.so)
endif()
