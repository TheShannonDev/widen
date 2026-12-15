cmake_minimum_required(VERSION 3.20)
project(arm32_so_bridge LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Boost headers are needed by dynarmic (header-only parts). Pass -DBOOST_INCLUDEDIR=... if
# they are not installed system-wide.
find_package(Boost 1.57 REQUIRED)

set(DYNARMIC_TESTS OFF CACHE BOOL "" FORCE)
set(DYNARMIC_FRONTENDS "A32" CACHE STRING "" FORCE)
set(DYNARMIC_USE_BUNDLED_EXTERNALS ON CACHE BOOL "" FORCE)
set(DYNARMIC_WARNINGS_AS_ERRORS OFF CACHE BOOL "" FORCE)
set(DYNARMIC_USE_PRECOMPILED_HEADERS OFF CACHE BOOL "" FORCE)
add_subdirectory(third_party/dynarmic EXCLUDE_FROM_ALL)

add_subdirectory(bridge)

include(CTest)
if(BUILD_TESTING)
  add_subdirectory(tests)
endif()

add_executable(elfinfo tools/elfinfo.cpp)
target_link_libraries(elfinfo PRIVATE bridge)
