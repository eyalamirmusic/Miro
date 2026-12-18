cmake_minimum_required(VERSION 3.31)

# Miro uses no C++20 modules. Left on, a newer CMake also builds the
# standard library module from the host's sources, which an Android NDK
# cross build cannot compile.
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
project(Miro)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Emscripten compiles with exception catching disabled: a throw aborts the
# program. Miro reports errors by throwing, so every TU (dependencies
# included) and every link has to use the same exception model. Native
# WebAssembly exceptions are the cheap one, and every current browser and
# Node release supports them. The async bridge tests settle from a
# std::thread, which needs pthreads, and those too must be on in every
# object or in none. Only a top-level build sets them: a consumer picks
# its own exception and thread model and builds Miro with it.
if (EMSCRIPTEN AND PROJECT_IS_TOP_LEVEL)
    add_compile_options(-fwasm-exceptions -pthread)
    add_link_options(-fwasm-exceptions -pthread)
endif ()

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/CMake")

include(Warnings)
include(MiroTypeExport)

option(MIRO_UNITY_BUILD "Enable CMake unity build for the Miro library" OFF)
option(MIRO_BUILD_TESTS "Build Miro internal tests" OFF)

add_subdirectory(SDKs)
add_subdirectory(Lib)

if (PROJECT_IS_TOP_LEVEL OR MIRO_BUILD_TESTS)
    enable_testing()
    add_subdirectory(Tests)
    add_subdirectory(Examples)
endif ()
