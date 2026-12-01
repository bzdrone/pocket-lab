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
    src/engine/camera_2d.cpp
    src/engine/canvas.cpp
    src/engine/input.cpp
    src/engine/node.cpp
    src/engine/node2d.cpp
    src/engine/platform.cpp
    src/engine/platform_headless.cpp
    src/engine/scene_file.cpp
    src/engine/scene_tree.cpp
    src/engine/sprite_2d.cpp
    src/engine/value.cpp
    src/engine/physics/character_body_2d.cpp
    src/engine/physics/collision_object_2d.cpp
    src/engine/physics/physics_space_2d.cpp
    src/engine/physics/shape_2d.cpp)
target_include_directories(pocket_engine PUBLIC src)
target_link_libraries(pocket_engine PUBLIC pocket_options)

option(POCKET_WITH_SDL3 "Build the SDL3 platform (downloads SDL)" ON)
option(POCKET_WITH_YAML_CPP "Build the yaml-cpp dependency for runtime configuration" OFF)

if(POCKET_WITH_YAML_CPP)
    include(FetchContent)
    set(YAML_CPP_BUILD_TESTS OFF)
    set(YAML_CPP_BUILD_TOOLS OFF)
    set(YAML_CPP_BUILD_CONTRIB OFF)
    set(YAML_BUILD_SHARED_LIBS OFF)
    set(YAML_CPP_INSTALL OFF)
    # Upstream fix for CVE-2026-75432, after yaml-cpp-0.9.0.
    FetchContent_Declare(pocket_yaml_cpp
        GIT_REPOSITORY https://github.com/jbeder/yaml-cpp.git
        GIT_TAG 8b2e6ba3288de15ed7a61d5c89cde2ed47327c1e)
    FetchContent_MakeAvailable(pocket_yaml_cpp)
endif()

add_library(pocket_game_common STATIC src/game/common.cpp)
target_link_libraries(pocket_game_common PUBLIC pocket_engine)

add_library(pocket_vehicle_combat STATIC src/features/vehicle_combat.cpp)
target_link_libraries(pocket_vehicle_combat PRIVATE pocket_game_common)

add_executable(pocket_lab
    src/game/main.cpp
    src/game/input_scene.cpp
    src/game/side_scene.cpp
    games/town_sweep/town_sweep.cpp)
target_link_libraries(pocket_lab PRIVATE pocket_game_common pocket_vehicle_combat)

# Scenes and assets go next to the executable, as they will in a packaged
# build; "res://" paths refer to that folder.
add_custom_target(pocket_scenes ALL
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${CMAKE_SOURCE_DIR}/scenes ${CMAKE_BINARY_DIR}/scenes
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${CMAKE_SOURCE_DIR}/games/town_sweep/scenes ${CMAKE_BINARY_DIR}/scenes
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${CMAKE_SOURCE_DIR}/assets ${CMAKE_BINARY_DIR}/assets
    COMMENT "Copying scenes and assets")
add_dependencies(pocket_lab pocket_scenes)

if(POCKET_WITH_SDL3)
    # SDL 3.4.2, the version Emscripten's SDL3 port uses. Built statically
    # inside the build directory; nothing is installed.
    include(FetchContent)
    set(SDL_SHARED OFF)
    set(SDL_STATIC ON)
    set(SDL_TEST_LIBRARY OFF)
    set(SDL_TESTS OFF)
    set(SDL_EXAMPLES OFF)
    set(SDL_X11_XTEST OFF)  # input simulation; not needed
    FetchContent_Declare(SDL3
        URL https://github.com/libsdl-org/SDL/releases/download/release-3.4.2/SDL3-3.4.2.tar.gz
        URL_HASH SHA256=ef39a2e3f9a8a78296c40da701967dd1b0d0d6e267e483863ce70f8a03b4050c
        DOWNLOAD_EXTRACT_TIMESTAMP ON)
    FetchContent_MakeAvailable(SDL3)
    # Treat SDL's headers as system headers, so our warning flags skip them.
    set_target_properties(SDL3-static PROPERTIES SYSTEM ON)

    add_library(pocket_platform_sdl3 STATIC src/platform/sdl3/platform_sdl3.cpp)
    target_link_libraries(pocket_platform_sdl3 PUBLIC pocket_engine SDL3::SDL3)
    target_link_libraries(pocket_lab PRIVATE pocket_platform_sdl3)
    target_compile_definitions(pocket_lab PRIVATE POCKET_WITH_SDL3=1)
else()
    target_compile_definitions(pocket_lab PRIVATE POCKET_WITH_SDL3=0)
endif()

enable_testing()
add_executable(engine_tests tests/engine_tests.cpp)
target_link_libraries(engine_tests PRIVATE pocket_engine)
add_test(NAME engine_tests COMMAND engine_tests)
# The headless runs end at known positions; a change means the scenes or
# the physics behave differently.
add_test(NAME headless_side COMMAND pocket_lab --headless --scene side --frames 120)
set_tests_properties(headless_side PROPERTIES
    PASS_REGULAR_EXPRESSION "player at \\(440\\.00, 324\\.00\\)")
add_test(NAME headless_topdown COMMAND pocket_lab --headless --scene topdown --frames 120)
set_tests_properties(headless_topdown PROPERTIES
    PASS_REGULAR_EXPRESSION "player at \\(349\\.21, 462\\.00\\)")
# Waves and winning: a test scene where each wave's buggy arrives in the
# player's line of fire.
add_test(NAME headless_waves_win
    COMMAND pocket_lab --headless --scene ${CMAKE_SOURCE_DIR}/tests/scenes/waves.scene --frames 900 --fire)
set_tests_properties(headless_waves_win PROPERTIES
    PASS_REGULAR_EXPRESSION "score 200, lives 3, health 100, wave 2/2, won")
# Losing: in the real scene a player that only sits and fires runs out of lives.
add_test(NAME headless_topdown_lose COMMAND pocket_lab --headless --scene topdown --frames 5400 --fire)
set_tests_properties(headless_topdown_lose PROPERTIES
    PASS_REGULAR_EXPRESSION "lives 0, health 100, wave 1/4, lost")
add_test(NAME headless_input COMMAND pocket_lab --headless --scene input --frames 10)
