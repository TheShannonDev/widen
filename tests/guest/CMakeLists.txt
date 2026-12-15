# Guest test libraries are built with clang + lld, freestanding: no ARM sysroot needed.
find_program(CLANG clang REQUIRED)
find_program(LLD ld.lld REQUIRED)
find_program(OBJCOPY_BIN NAMES llvm-objcopy objcopy)

set(GUEST_OUT ${CMAKE_CURRENT_BINARY_DIR})
set(GUEST_COMMON --target=armv7a-linux-gnueabi -mfloat-abi=softfp -mfpu=vfpv3-d16 -O2
    -ffreestanding -fno-builtin -fno-stack-protector -fno-pic -fuse-ld=lld -nostdlib)

# Flat images (ARM and Thumb) for M0: text at 0x10000, imports at fixed stub addresses
# patched in by the test via the symbol table output (see nm map below).
foreach(mode arm thumb)
  if(mode STREQUAL arm)
    set(isa -marm)
  else()
    set(isa -mthumb)
  endif()
  add_custom_command(
    OUTPUT ${GUEST_OUT}/hello_${mode}.elf
    COMMAND ${CLANG} ${GUEST_COMMON} ${isa}
            -Wl,-Ttext=0x10000 -Wl,--defsym=puts=0xF0000008 -Wl,--defsym=unimpl_import=0xF0000010
            -Wl,-e,entry -Wl,--build-id=none
            ${CMAKE_CURRENT_SOURCE_DIR}/hello.c -o ${GUEST_OUT}/hello_${mode}.elf
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/hello.c
    VERBATIM)
  list(APPEND GUEST_ARTIFACTS ${GUEST_OUT}/hello_${mode}.elf)
endforeach()
add_custom_target(guest_libs ALL DEPENDS ${GUEST_ARTIFACTS})
set(GUEST_DIR ${GUEST_OUT} PARENT_SCOPE)
