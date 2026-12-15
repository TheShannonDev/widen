# Guest test libraries are built with clang + lld, freestanding: no ARM sysroot needed.
find_program(CLANG clang REQUIRED)
find_program(LLD ld.lld REQUIRED)
find_program(OBJCOPY_BIN NAMES llvm-objcopy objcopy)

set(GUEST_OUT ${CMAKE_CURRENT_BINARY_DIR})
set(GUEST_COMMON --target=armv7a-linux-gnueabi -mfloat-abi=softfp -mfpu=vfpv3-d16 -O2
    -ffreestanding -fno-builtin -fno-stack-protector -fno-pic -fno-pie -no-pie -fuse-ld=lld -nostdlib)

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

# ---- M1: shared objects (ET_DYN) exercising the loader --------------------------------------
set(M1_SO ${GUEST_OUT}/libm1.so)
set(M1_SRC ${CMAKE_CURRENT_SOURCE_DIR}/m1)
# -mtp=cp15 is pinned: the default differs between compilers (the NDK clang calls __aeabi_read_tp,
# the desktop clang reads TPIDRURO directly), which would change the library's import set.
set(M1_CC ${CLANG} --target=armv7a-linux-gnueabi -mfloat-abi=softfp -mfpu=vfpv3-d16 -O2 -fPIC
    -ffreestanding -fno-builtin -fno-stack-protector)
add_custom_command(
  OUTPUT ${M1_SO}
  COMMAND ${M1_CC} -marm   -c ${M1_SRC}/core.c  -o ${GUEST_OUT}/m1_core.o
  COMMAND ${M1_CC} -mthumb -c ${M1_SRC}/thumb.c -o ${GUEST_OUT}/m1_thumb.o
  COMMAND ${M1_CC} -mtp=cp15 -marm -c ${M1_SRC}/tls.c -o ${GUEST_OUT}/m1_tls.o
  COMMAND ${M1_CC} -mtp=soft -marm -c ${M1_SRC}/tls.c -o ${GUEST_OUT}/m1_tls_soft.o
  COMMAND ${CLANG} --target=armv7a-linux-gnueabi -fuse-ld=lld -nostdlib -shared
          -Wl,-soname,libm1.so -Wl,--hash-style=sysv -Wl,--build-id=none
          ${GUEST_OUT}/m1_core.o ${GUEST_OUT}/m1_thumb.o ${GUEST_OUT}/m1_tls.o -o ${M1_SO}
  DEPENDS ${M1_SRC}/core.c ${M1_SRC}/thumb.c ${M1_SRC}/tls.c
  VERBATIM)
# Same code, GNU hash table: exercises the other symbol-count path.
set(M1_SO_GNU ${GUEST_OUT}/libm1_gnuhash.so)
add_custom_command(
  OUTPUT ${M1_SO_GNU}
  COMMAND ${CLANG} --target=armv7a-linux-gnueabi -fuse-ld=lld -nostdlib -shared
          -Wl,-soname,libm1.so -Wl,--hash-style=gnu -Wl,--build-id=none
          ${GUEST_OUT}/m1_core.o ${GUEST_OUT}/m1_thumb.o ${GUEST_OUT}/m1_tls.o -o ${M1_SO_GNU}
  DEPENDS ${M1_SO}
  VERBATIM)
# Same library with software thread-pointer reads: imports __aeabi_read_tp, exercising that shim.
set(M1_SO_SOFT ${GUEST_OUT}/libm1_softtp.so)
add_custom_command(
  OUTPUT ${M1_SO_SOFT}
  COMMAND ${CLANG} --target=armv7a-linux-gnueabi -fuse-ld=lld -nostdlib -shared
          -Wl,-soname,libm1.so -Wl,--hash-style=sysv -Wl,--build-id=none
          ${GUEST_OUT}/m1_core.o ${GUEST_OUT}/m1_thumb.o ${GUEST_OUT}/m1_tls_soft.o -o ${M1_SO_SOFT}
  DEPENDS ${M1_SO}
  VERBATIM)
# Text relocations (DT_TEXTREL): non-PIC code with absolute literal pools, -z notext. The loader must apply them.
set(M1_SO_TEXTREL ${GUEST_OUT}/libm1_textrel.so)
add_custom_command(
  OUTPUT ${M1_SO_TEXTREL}
  COMMAND ${CLANG} --target=armv7a-linux-gnueabi -O2 -fno-pic -ffreestanding -marm -mno-movt
          -c ${M1_SRC}/textrel.c -o ${GUEST_OUT}/m1_textrel.o
  COMMAND ${CLANG} --target=armv7a-linux-gnueabi -fuse-ld=lld -nostdlib -shared -Wl,-z,notext
          -Wl,--hash-style=sysv -Wl,--build-id=none ${GUEST_OUT}/m1_textrel.o -o ${M1_SO_TEXTREL}
  DEPENDS ${M1_SRC}/textrel.c
  VERBATIM)
add_custom_target(guest_m1 ALL DEPENDS ${M1_SO} ${M1_SO_GNU} ${M1_SO_SOFT} ${M1_SO_TEXTREL})

# ---- scan_insns self-test library: one instruction of each family, ARM and Thumb --------------
set(SCAN_SO ${GUEST_OUT}/libscan_samples.so)
add_custom_command(
  OUTPUT ${SCAN_SO}
  COMMAND ${CLANG} --target=armv8a-linux-gnueabihf -march=armv8-a+crypto+crc -c
          ${CMAKE_CURRENT_SOURCE_DIR}/scan_samples.s -o ${GUEST_OUT}/scan_samples.o
  COMMAND ${CLANG} --target=armv8a-linux-gnueabihf -fuse-ld=lld -nostdlib -shared -Wl,--hash-style=sysv
          ${GUEST_OUT}/scan_samples.o -o ${SCAN_SO}
  DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/scan_samples.s
  VERBATIM)
add_custom_target(guest_scan ALL DEPENDS ${SCAN_SO})
