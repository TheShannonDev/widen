add_executable(test_m0 test_m0.cpp)
target_link_libraries(test_m0 PRIVATE bridge)
add_dependencies(test_m0 guest_libs)
foreach(mode arm thumb)
  add_test(NAME m0_hello_${mode}
           COMMAND test_m0 ${GUEST_DIR}/hello_${mode}.elf)
endforeach()
