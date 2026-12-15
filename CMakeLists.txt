cmake_minimum_required(VERSION 3.20)
project(widen LANGUAGES C CXX)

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

add_subdirectory(widen)

include(CTest)
if(BUILD_TESTING)
  add_subdirectory(tests)
endif()

add_executable(elfinfo tools/elfinfo.cpp)
target_link_libraries(elfinfo PRIVATE widen)

# Static instruction-family census; links dynarmic's internal frontend headers on purpose.
find_package(ZLIB REQUIRED)
add_executable(widen_retarget tools/widen_retarget.cpp)
target_link_libraries(widen_retarget PRIVATE widen_apk ZLIB::ZLIB)

add_executable(scan_insns tools/scan_insns.cpp)
target_link_libraries(scan_insns PRIVATE widen)
target_include_directories(scan_insns PRIVATE third_party/dynarmic/src third_party/dynarmic/externals/mcl/include
                           third_party/dynarmic/externals/fmt/include ${Boost_INCLUDE_DIRS})
