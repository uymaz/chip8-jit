cmake_minimum_required(VERSION 3.24)

project(chip8_jit
    VERSION 1.0.0
    DESCRIPTION "C++20 CHIP-8 dynamic recompiler (ARM64 & x86-64 JIT) vs switch and threaded interpreters"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(chip8_jit_core STATIC
    src/jit_arm64.cpp
    src/jit_x64.cpp
)
target_include_directories(chip8_jit_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")

if(MSVC)
    target_compile_options(chip8_jit_core PUBLIC /W4 /permissive- /Zc:__cplusplus /EHsc /utf-8)
else()
    target_compile_options(chip8_jit_core PUBLIC -Wall -Wextra -Wpedantic)
endif()

add_executable(chip8_jit_tests tests/test_main.cpp)
target_link_libraries(chip8_jit_tests PRIVATE chip8_jit_core)

add_executable(chip8_jit_bench src/bench_main.cpp)
target_link_libraries(chip8_jit_bench PRIVATE chip8_jit_core)

enable_testing()
add_test(NAME chip8_jit_tests COMMAND chip8_jit_tests)
