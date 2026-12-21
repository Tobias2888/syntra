cmake_minimum_required(VERSION 3.25)

project(SYNTRA VERSION 0.3.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(APPLE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")
endif()

option(SYNTRA_BUILD_TESTS "Build the test suite" ON)
option(SYNTRA_RTSAN "Build with clang RealtimeSanitizer (-fsanitize=realtime)" OFF)

# Compiler cache: ccache (Linux/macOS) or sccache (Windows/MSVC)
find_program(CCACHE_PROGRAM NAMES ccache sccache)
if(CCACHE_PROGRAM)
    set(CMAKE_C_COMPILER_LAUNCHER "${CCACHE_PROGRAM}")
    set(CMAKE_CXX_COMPILER_LAUNCHER "${CCACHE_PROGRAM}")
endif()

# Faster linking on Linux when mold is installed
option(SYNTRA_USE_MOLD "Link with mold if available (Linux)" ON)
if(SYNTRA_USE_MOLD AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    find_program(MOLD_PROGRAM mold)
    if(MOLD_PROGRAM)
        add_link_options(-fuse-ld=mold)
        message(STATUS "Linking with mold")
    endif()
endif()

if(SYNTRA_RTSAN)
    add_compile_options(-fsanitize=realtime)
    add_link_options(-fsanitize=realtime)
endif()

include(cmake/Dependencies.cmake)
include(cmake/SyntraJuce.cmake)

add_subdirectory(src)

if(SYNTRA_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
