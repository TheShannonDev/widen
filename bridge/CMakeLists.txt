add_library(bridge STATIC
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
target_include_directories(bridge PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
find_package(ZLIB REQUIRED)
target_link_libraries(bridge PUBLIC dynarmic ZLIB::ZLIB)
target_compile_options(bridge PRIVATE -Wall -Wextra)
