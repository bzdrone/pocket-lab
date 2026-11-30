cmake_minimum_required(VERSION 3.25)
project(pocket_lab LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(POCKET_SANITIZE "Build with AddressSanitizer and UBSan" OFF)

# Plain C++: no exceptions, no RTTI (see AGENTS.md).
add_library(pocket_options INTERFACE)
target_compile_options(pocket_options INTERFACE
    -fno-exceptions -fno-rtti
    -Wall -Wextra -Wpedantic -Wshadow)
if(POCKET_SANITIZE)
    target_compile_options(pocket_options INTERFACE
        -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(pocket_options INTERFACE -fsanitize=address,undefined)
endif()

add_library(pocket_engine STATIC
    src/engine/input.cpp
    src/engine/node.cpp
    src/engine/node2d.cpp
    src/engine/platform.cpp
    src/engine/platform_headless.cpp
    src/engine/scene_tree.cpp)
target_include_directories(pocket_engine PUBLIC src)
target_link_libraries(pocket_engine PUBLIC pocket_options)

add_executable(pocket_lab
    src/game/main.cpp
    src/game/player.cpp)
target_link_libraries(pocket_lab PRIVATE pocket_engine)

enable_testing()
add_executable(engine_tests tests/engine_tests.cpp)
target_link_libraries(engine_tests PRIVATE pocket_engine)
add_test(NAME engine_tests COMMAND engine_tests)
add_test(NAME headless_run COMMAND pocket_lab --frames 120)
