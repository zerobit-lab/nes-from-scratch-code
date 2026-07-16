cmake_minimum_required(VERSION 3.20)
project(nes_emulator CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)  # clangd 用

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

add_compile_options(-Wall -Wextra -Wpedantic -Wno-unused-parameter)

find_package(SDL2 QUIET)
if(NOT SDL2_FOUND)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(SDL2 REQUIRED IMPORTED_TARGET sdl2)
    add_library(SDL2::SDL2 ALIAS PkgConfig::SDL2)
endif()

# 一部の SDL2 パッケージ（Homebrew など）は include ディレクトリを
# <prefix>/include/SDL2 だけに設定するため、`#include <SDL2/SDL.h>` が解決
# できない。親ディレクトリも include パスに足して両方の書き方を通す。
set(SDL2_FIXED_INCLUDE_DIRS ${SDL2_INCLUDE_DIRS})
foreach(_dir ${SDL2_INCLUDE_DIRS})
    get_filename_component(_name "${_dir}" NAME)
    if(_name STREQUAL "SDL2")
        get_filename_component(_parent "${_dir}" DIRECTORY)
        list(APPEND SDL2_FIXED_INCLUDE_DIRS "${_parent}")
    endif()
endforeach()
if(SDL2_FIXED_INCLUDE_DIRS)
    list(REMOVE_DUPLICATES SDL2_FIXED_INCLUDE_DIRS)
endif()

add_executable(nes
    src/main.cpp
    src/cartridge.cpp
    src/bus.cpp
    src/mapper_nrom.cpp
    src/cpu.cpp
    src/cpu_table.cpp
)
target_include_directories(nes PRIVATE include ${SDL2_FIXED_INCLUDE_DIRS})
target_link_libraries(nes PRIVATE SDL2::SDL2)

add_executable(test_cpu_reset
    tools/test_cpu_reset.cpp
    src/cartridge.cpp
    src/bus.cpp
    src/mapper_nrom.cpp
    src/cpu.cpp
    src/cpu_table.cpp
)
target_include_directories(test_cpu_reset PRIVATE include)

add_executable(nestest_runner
    tools/nestest_runner.cpp
    src/cartridge.cpp
    src/bus.cpp
    src/mapper_nrom.cpp
    src/cpu.cpp
    src/cpu_table.cpp
)
target_include_directories(nestest_runner PRIVATE include)
