add_library(widen STATIC
  mem/guest_memory.cpp
  hle/trap_table.cpp
  cpu/cpu_backend.cpp
  cpu/dynarmic_backend.cpp
  mem/guest_arena.cpp
  elf/elf_file.cpp
  elf/elf_image.cpp
  elf/apk_zip.cpp
  hle/tls_shims.cpp
)
target_include_directories(widen PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
find_package(ZLIB REQUIRED)
target_link_libraries(widen PUBLIC dynarmic ZLIB::ZLIB)
target_compile_options(widen PRIVATE -Wall -Wextra)

# APK manifest/ZIP editing: standard library only, no dynarmic or zlib, so it can be reused inside an Android app.
add_library(widen_apk STATIC apk/axml.cpp apk/apk_rewrite.cpp)
target_include_directories(widen_apk PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(widen_apk PRIVATE -Wall -Wextra)
