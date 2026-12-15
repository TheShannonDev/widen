add_library(bridge STATIC
  mem/guest_memory.cpp
  hle/trap_table.cpp
  cpu/cpu_backend.cpp
  cpu/dynarmic_backend.cpp
)
target_include_directories(bridge PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(bridge PUBLIC dynarmic)
target_compile_options(bridge PRIVATE -Wall -Wextra)
