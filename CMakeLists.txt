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
    src/engine/audio.cpp
    src/engine/camera_2d.cpp
    src/engine/canvas.cpp
    src/engine/frame_beat.cpp
    src/engine/input.cpp
    src/engine/input_prompts.cpp
    src/engine/node.cpp
    src/engine/node2d.cpp
    src/engine/net/virtual_connection.cpp
    src/engine/platform.cpp
    src/engine/platform_headless.cpp
    src/engine/recording.cpp
    src/engine/save_data.cpp
    src/engine/scene_file.cpp
    src/engine/scene_tree.cpp
    src/engine/sprite_2d.cpp
    src/engine/trace.cpp
    src/engine/value.cpp
    src/engine/online/credential.cpp
    src/engine/online/game_services.cpp
    src/engine/online/json.cpp
    src/engine/online/local_ip.cpp
    src/engine/online/online_account.cpp
    src/engine/online/score_reporter.cpp
    src/engine/online/server_session.cpp
    src/engine/online/sha256.cpp
    src/engine/physics/character_body_2d.cpp
    src/engine/physics/collision_object_2d.cpp
    src/engine/physics/physics_space_2d.cpp
    src/engine/physics/shape_2d.cpp)
target_include_directories(pocket_engine PUBLIC src)
find_package(Threads REQUIRED)  # online requests run on a worker thread
target_link_libraries(pocket_engine PUBLIC pocket_options Threads::Threads)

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

add_library(pocket_game_common STATIC src/game/common.cpp src/game/menu_scene.cpp)
target_link_libraries(pocket_game_common PUBLIC pocket_engine)

add_library(pocket_leaderboard STATIC src/features/leaderboard.cpp)
target_link_libraries(pocket_leaderboard PUBLIC pocket_engine)

add_library(pocket_navigation STATIC src/features/navigation.cpp)
target_link_libraries(pocket_navigation PUBLIC pocket_engine)

add_library(pocket_smoothing STATIC src/features/visual_smoothing.cpp src/features/snapshot_buffer.cpp
            src/features/tick_poses.cpp)
target_link_libraries(pocket_smoothing PUBLIC pocket_engine)

add_library(pocket_vehicle_combat STATIC src/features/vehicle_combat.cpp)
target_link_libraries(pocket_vehicle_combat PUBLIC pocket_navigation pocket_smoothing PRIVATE pocket_game_common)

add_library(pocket_multiplayer STATIC src/features/multiplayer.cpp src/features/rollback.cpp)
target_link_libraries(pocket_multiplayer PUBLIC pocket_engine pocket_smoothing)

add_library(pocket_platform_net STATIC
    src/platform/net/local_ip_system.cpp
    src/platform/net/tcp_connection.cpp
    src/platform/net/websocket.cpp)
target_link_libraries(pocket_platform_net PUBLIC pocket_engine)
if(WIN32)
    target_link_libraries(pocket_platform_net PRIVATE ws2_32)
endif()

add_library(pocket_afterparty STATIC
    games/afterparty/afterparty.cpp games/afterparty/round.cpp games/afterparty/presentation.cpp)
target_link_libraries(pocket_afterparty PUBLIC pocket_vehicle_combat pocket_game_common)

add_executable(pocket_lab
    src/game/main.cpp
    src/game/online_stack.cpp
    src/game/room_autopilot.cpp
    src/platform/debug/frame_watchdog.cpp
    src/game/input_scene.cpp
    src/game/online_scene.cpp
    src/game/room_scene.cpp
    src/game/servers_scene.cpp
    src/game/side_scene.cpp
    games/town_sweep/town_sweep.cpp
    games/town_sweep/town_replication.cpp
    games/town_sweep/town_net.cpp
    games/time_to_spare/time_to_spare.cpp
    games/time_to_spare/rally_autopilot.cpp
    games/time_to_spare/rally_net.cpp
    games/wheels_up/flight.cpp
    games/wheels_up/escape.cpp
    games/wheels_up/pursuit.cpp)
target_include_directories(pocket_lab PRIVATE ${CMAKE_SOURCE_DIR})
target_link_libraries(pocket_lab PRIVATE pocket_afterparty pocket_game_common pocket_navigation pocket_vehicle_combat pocket_leaderboard pocket_multiplayer pocket_platform_net)

# Scenes and assets go next to the executable, as they will in a packaged
# build; "res://" paths refer to that folder.
add_custom_target(pocket_scenes ALL
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${CMAKE_SOURCE_DIR}/scenes ${CMAKE_BINARY_DIR}/scenes
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${CMAKE_SOURCE_DIR}/games/town_sweep/scenes ${CMAKE_BINARY_DIR}/scenes
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${CMAKE_SOURCE_DIR}/games/time_to_spare/scenes ${CMAKE_BINARY_DIR}/scenes
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${CMAKE_SOURCE_DIR}/games/wheels_up/scenes ${CMAKE_BINARY_DIR}/scenes
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${CMAKE_SOURCE_DIR}/games/afterparty/scenes ${CMAKE_BINARY_DIR}/scenes
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${CMAKE_SOURCE_DIR}/assets ${CMAKE_BINARY_DIR}/assets
    COMMENT "Copying scenes and assets")
add_dependencies(pocket_lab pocket_scenes)

if(MINGW)
    # Copy the MinGW C++ runtime DLLs beside the executable so pocket_lab
    # and the tests run from an ordinary shell without editing PATH.
    get_filename_component(POCKET_MINGW_BIN "${CMAKE_CXX_COMPILER}" DIRECTORY)
    foreach(dll libstdc++-6.dll libgcc_s_seh-1.dll libwinpthread-1.dll)
        if(EXISTS "${POCKET_MINGW_BIN}/${dll}")
            add_custom_command(TARGET pocket_lab POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "${POCKET_MINGW_BIN}/${dll}" $<TARGET_FILE_DIR:pocket_lab>)
        endif()
    endforeach()
endif()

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

    add_library(pocket_platform_sdl3 STATIC
        src/platform/sdl3/platform_sdl3.cpp
        src/platform/sdl3/replay_sdl3.cpp)
    target_link_libraries(pocket_platform_sdl3 PUBLIC pocket_engine SDL3::SDL3)
    target_link_libraries(pocket_lab PRIVATE pocket_platform_sdl3)
    target_sources(pocket_lab PRIVATE src/game/replay_experiment.cpp)
    target_compile_definitions(pocket_lab PRIVATE POCKET_WITH_SDL3=1)
else()
    target_compile_definitions(pocket_lab PRIVATE POCKET_WITH_SDL3=0)
endif()

# The SDL2 platform, for handheld firmwares whose own SDL2 has the
# device's video driver (Knulli on the H700). SDL2 is built only to link
# against: the binary loads the firmware's libSDL2-2.0.so.0 at run time.
option(POCKET_WITH_SDL2 "Build the SDL2 platform (downloads SDL2 and stb_image)" OFF)
if(POCKET_WITH_SDL2)
    if(POCKET_WITH_SDL3)
        message(FATAL_ERROR "POCKET_WITH_SDL2 and POCKET_WITH_SDL3 are exclusive; turn SDL3 off")
    endif()
    include(FetchContent)
    # Let the variables below set SDL2's options (it predates policy CMP0077).
    set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
    set(SDL_SHARED ON)
    set(SDL_STATIC OFF)
    set(SDL_TEST OFF)
    set(SDL_TESTS OFF)
    set(SDL_TEST_LIBRARY OFF)
    set(SDL2_DISABLE_SDL2MAIN ON)
    set(SDL2_DISABLE_INSTALL ON)
    set(SDL2_DISABLE_UNINSTALL ON)
    # SDL 2.30.12, the version Knulli ships. Release signature checked
    # (see docs/DEPENDENCIES.md).
    FetchContent_Declare(SDL2
        URL https://github.com/libsdl-org/SDL/releases/download/release-2.30.12/SDL2-2.30.12.tar.gz
        URL_HASH SHA256=ac356ea55e8b9dd0b2d1fa27da40ef7e238267ccf9324704850d5d47375b48ea
        DOWNLOAD_EXTRACT_TIMESTAMP ON)
    FetchContent_MakeAvailable(SDL2)

    # stb_image v2.34 for PNG loading (SDL2 has no PNG loader).
    FetchContent_Declare(pocket_stb_image
        URL https://raw.githubusercontent.com/nothings/stb/6b5799bae8a1fe3792691ef4b72ae26434c3e799/stb_image.h
        URL_HASH SHA256=dfc2aadda6295f67f677587773f25e5bf8c8ad427ed0db7c518525c91e72e020
        DOWNLOAD_NO_EXTRACT ON)
    FetchContent_MakeAvailable(pocket_stb_image)
    add_library(pocket_stb_image STATIC src/platform/sdl2/stb_image.cpp)
    target_include_directories(pocket_stb_image SYSTEM PUBLIC ${pocket_stb_image_SOURCE_DIR})
    target_compile_options(pocket_stb_image PRIVATE -w)  # third-party code

    add_library(pocket_platform_sdl2 STATIC src/platform/sdl2/platform_sdl2.cpp)
    target_link_libraries(pocket_platform_sdl2 PUBLIC pocket_engine SDL2::SDL2 PRIVATE pocket_stb_image)
    set_target_properties(SDL2 PROPERTIES SYSTEM ON)
    target_link_libraries(pocket_lab PRIVATE pocket_platform_sdl2)
    target_compile_definitions(pocket_lab PRIVATE POCKET_WITH_SDL2=1)
    if(WIN32)
        add_custom_command(TARGET pocket_lab POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:SDL2::SDL2> $<TARGET_FILE_DIR:pocket_lab>)
    endif()
else()
    target_compile_definitions(pocket_lab PRIVATE POCKET_WITH_SDL2=0)
endif()

# HTTPS for online features (docs/ONLINE.md). On by default on Windows,
# where curl uses the system's TLS (Schannel). On Linux and the handheld,
# enable -DPOCKET_WITH_CURL=ON to build static libcurl with static mbedTLS
# 3.6 LTS and the device's system CA bundle.
if(WIN32)
    set(POCKET_CURL_DEFAULT ON)
else()
    set(POCKET_CURL_DEFAULT OFF)
endif()
option(POCKET_WITH_CURL "Build HTTPS for online features (downloads curl)" ${POCKET_CURL_DEFAULT})
if(POCKET_WITH_CURL)
    include(FetchContent)
    if(WIN32)
        set(CURL_USE_SCHANNEL ON CACHE STRING "Pocket Lab: curl TLS on" FORCE)
        set(CURL_USE_MBEDTLS OFF CACHE STRING "Pocket Lab: curl TLS off" FORCE)
    else()
        # Static mbedTLS 3.6.8 (LTS, Apache-2.0) for curl on Linux/handheld.
        foreach(off ENABLE_TESTING ENABLE_PROGRAMS USE_SHARED_MBEDTLS_LIBRARY
                MBEDTLS_FATAL_WARNINGS INSTALL_MBEDTLS_HEADERS
                DISABLE_PACKAGE_CONFIG_AND_INSTALL ENABLE_ZLIB_SUPPORT GEN_FILES)
            set(${off} OFF CACHE BOOL "Pocket Lab: mbedTLS setting off" FORCE)
        endforeach()
        set(USE_STATIC_MBEDTLS_LIBRARY ON CACHE BOOL "Pocket Lab: mbedTLS static on" FORCE)
        FetchContent_Declare(pocket_mbedtls
            URL https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-3.6.8/mbedtls-3.6.8.tar.bz2
            URL_HASH SHA256=bc54b818e87f49c0b3281dd85d24adaede0e63b4e822e3fbd49c005a38b9595b
            DOWNLOAD_EXTRACT_TIMESTAMP ON)
        FetchContent_MakeAvailable(pocket_mbedtls)

        # Bridge in-tree mbedTLS targets into curl's FindMbedTLS.cmake without
        # searching the host or running link tests against unbuilt archives.
        set(MBEDTLS_INCLUDE_DIR "${pocket_mbedtls_SOURCE_DIR}/include" CACHE PATH "Pocket Lab: mbedTLS include" FORCE)
        set(MBEDTLS_LIBRARY mbedtls CACHE STRING "Pocket Lab: mbedTLS library" FORCE)
        set(MBEDX509_LIBRARY mbedx509 CACHE STRING "Pocket Lab: mbedx509 library" FORCE)
        set(MBEDCRYPTO_LIBRARY mbedcrypto CACHE STRING "Pocket Lab: mbedcrypto library" FORCE)
        if(NOT TARGET CURL::mbedtls)
            add_library(CURL::mbedtls INTERFACE IMPORTED)
            set_target_properties(CURL::mbedtls PROPERTIES
                INTERFACE_SYSTEM_INCLUDE_DIRECTORIES "${pocket_mbedtls_SOURCE_DIR}/include"
                INTERFACE_INCLUDE_DIRECTORIES "${pocket_mbedtls_SOURCE_DIR}/include"
                INTERFACE_LINK_LIBRARIES "mbedtls;mbedx509;mbedcrypto")
        endif()
        set(HAVE_MBEDTLS_DES_CRYPT_ECB 0 CACHE INTERNAL "Pocket Lab: skip link test during configure")

        set(CURL_USE_SCHANNEL OFF CACHE STRING "Pocket Lab: curl TLS off" FORCE)
        set(CURL_USE_MBEDTLS ON CACHE STRING "Pocket Lab: curl TLS on" FORCE)
        set(CURL_USE_CMAKECONFIG OFF CACHE STRING "Pocket Lab: curl config search off" FORCE)
        set(CURL_CA_BUNDLE "/etc/ssl/certs/ca-certificates.crt" CACHE STRING "Pocket Lab: Linux CA bundle" FORCE)
        set(CURL_CA_PATH "none" CACHE STRING "Pocket Lab: Linux CA path" FORCE)
    endif()
    # Static libcurl, HTTP and HTTPS only, no optional libraries, so nothing
    # on the build machine (such as system zlib or Kerberos) is picked up by
    # accident. Forced into the cache: curl's own CMake would otherwise
    # replace plain variables with its defaults.
    foreach(off BUILD_CURL_EXE BUILD_SHARED_LIBS BUILD_TESTING BUILD_EXAMPLES
            BUILD_LIBCURL_DOCS BUILD_MISC_DOCS ENABLE_CURL_MANUAL CURL_USE_PKGCONFIG
            CURL_USE_OPENSSL CURL_USE_WOLFSSL CURL_USE_GNUTLS CURL_USE_RUSTLS
            CURL_USE_LIBPSL CURL_USE_LIBSSH2 CURL_USE_LIBSSH CURL_USE_GSSAPI CURL_WINDOWS_SSPI
            CURL_ZLIB CURL_BROTLI CURL_ZSTD USE_NGHTTP2 USE_NGTCP2 USE_QUICHE USE_LIBIDN2
            USE_WIN32_IDN ENABLE_ARES ENABLE_UNIX_SOCKETS)
        set(${off} OFF CACHE STRING "Pocket Lab: curl feature off" FORCE)
    endforeach()
    # Schannel (on Windows) needs SSPI, which curl also uses for Kerberos and
    # Negotiate; those two are turned off below.
    foreach(on BUILD_STATIC_LIBS CURL_ENABLE_SSL CURL_DISABLE_INSTALL
            CURL_DISABLE_DICT CURL_DISABLE_FILE CURL_DISABLE_FTP CURL_DISABLE_GOPHER
            CURL_DISABLE_IMAP CURL_DISABLE_IPFS CURL_DISABLE_LDAP CURL_DISABLE_LDAPS
            CURL_DISABLE_MQTT CURL_DISABLE_POP3 CURL_DISABLE_RTSP CURL_DISABLE_SMTP
            CURL_DISABLE_TELNET CURL_DISABLE_TFTP CURL_DISABLE_WEBSOCKETS CURL_DISABLE_COOKIES
            CURL_DISABLE_NETRC CURL_DISABLE_AWS CURL_DISABLE_DOH CURL_DISABLE_MIME
            CURL_DISABLE_FORM_API CURL_DISABLE_KERBEROS_AUTH CURL_DISABLE_NEGOTIATE_AUTH)
        set(${on} ON CACHE STRING "Pocket Lab: curl setting on" FORCE)
    endforeach()
    FetchContent_Declare(pocket_curl
        URL https://github.com/curl/curl/releases/download/curl-8_24_0/curl-8.24.0.tar.xz
        URL_HASH SHA256=fc2186817a3966cc99567da5d7284bcd5ed0538d654a634f666ebeeeebe4b174
        DOWNLOAD_EXTRACT_TIMESTAMP ON)
    FetchContent_MakeAvailable(pocket_curl)

    add_library(pocket_platform_curl STATIC src/platform/curl/http_curl.cpp)
    target_link_libraries(pocket_platform_curl PUBLIC pocket_engine PRIVATE CURL::libcurl)
    target_link_libraries(pocket_lab PRIVATE pocket_platform_curl)
    target_compile_definitions(pocket_lab PRIVATE POCKET_WITH_CURL=1)
else()
    target_compile_definitions(pocket_lab PRIVATE POCKET_WITH_CURL=0)
endif()

if(EMSCRIPTEN)
    # The game in a web page: build/web/site holds everything a host serves.
    # The SDK is not downloaded here, so check it is the pinned release or newer.
    if(EMSCRIPTEN_VERSION VERSION_LESS 7.0.5)
        message(FATAL_ERROR "The web build needs Emscripten 7.0.5 or newer, not ${EMSCRIPTEN_VERSION}")
    endif()
    target_sources(pocket_lab PRIVATE src/platform/web/web_loop.cpp src/platform/web/websocket_connection.cpp
        src/platform/web/http_fetch.cpp src/platform/web/browser_credential_store.cpp)
    set_target_properties(pocket_lab PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/site)
    # The scenes load with the program. Images and sounds are in banks, which
    # change rarely and load when a game needs them (scripts/pack_banks.py).
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    file(GLOB_RECURSE POCKET_WEB_SCENES CONFIGURE_DEPENDS scenes/*.scene games/*.scene)
    file(GLOB_RECURSE POCKET_WEB_ASSETS CONFIGURE_DEPENDS assets/*.png assets/*.wav)
    set(web_source ${CMAKE_SOURCE_DIR}/src/platform/web)
    set(bank_index ${CMAKE_BINARY_DIR}/banks.json)
    add_custom_command(OUTPUT ${CMAKE_BINARY_DIR}/banks.stamp BYPRODUCTS ${bank_index}
        COMMAND Python3::Interpreter ${CMAKE_SOURCE_DIR}/scripts/pack_banks.py
            --out ${CMAKE_BINARY_DIR}/site --index ${bank_index}
        COMMAND ${CMAKE_COMMAND} -E touch ${CMAKE_BINARY_DIR}/banks.stamp
        DEPENDS scripts/pack_banks.py ${web_source}/banks.json ${POCKET_WEB_ASSETS}
        COMMENT "Packing images and sounds into banks" VERBATIM)
    add_custom_target(pocket_banks DEPENDS ${CMAKE_BINARY_DIR}/banks.stamp)
    add_dependencies(pocket_lab pocket_banks)
    target_link_options(pocket_lab PRIVATE
        -sENVIRONMENT=web -sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=1MB
        "SHELL:--preload-file ${CMAKE_BINARY_DIR}/scenes@/scenes"
        "SHELL:--preload-file ${bank_index}@/banks.json"
        "SHELL:--pre-js ${web_source}/banks.js")
    set_property(TARGET pocket_lab APPEND PROPERTY LINK_DEPENDS
        ${POCKET_WEB_SCENES} ${bank_index} ${web_source}/banks.js)
    configure_file(src/platform/web/index.html site/index.html COPYONLY)
    configure_file(src/platform/web/page.js site/page.js COPYONLY)
    # Publishing the page gives these to others, which their licenses allow
    # with their notices.
    configure_file(src/platform/web/NOTICES.txt site/NOTICES.txt COPYONLY)
    set(licenses ${CMAKE_BINARY_DIR}/site/licenses)
    configure_file(LICENSE ${licenses}/PocketLab-LICENSE.txt COPYONLY)
    configure_file(${SDL3_SOURCE_DIR}/LICENSE.txt ${licenses}/SDL3-LICENSE.txt COPYONLY)
    configure_file(${EMSCRIPTEN_ROOT_PATH}/LICENSE ${licenses}/Emscripten-LICENSE.txt COPYONLY)
    set(system_lib ${EMSCRIPTEN_ROOT_PATH}/system/lib)
    configure_file(${system_lib}/libc/musl/COPYRIGHT ${licenses}/musl-COPYRIGHT.txt COPYONLY)
    foreach(name libcxx libcxxabi compiler-rt)
        configure_file(${system_lib}/${name}/LICENSE.TXT ${licenses}/${name}-LICENSE.txt COPYONLY)
    endforeach()
    # The tests run in the native builds.
    return()
endif()

enable_testing()
if(POCKET_WITH_SDL3)
    add_executable(sdl3_replay_tests tests/sdl3_replay_tests.cpp)
    target_link_libraries(sdl3_replay_tests PRIVATE pocket_platform_sdl3)
    add_test(NAME sdl3_replay_tests COMMAND sdl3_replay_tests "${CMAKE_CURRENT_BINARY_DIR}/sdl3-test.replay")
endif()
add_executable(engine_tests tests/engine_tests.cpp)
target_link_libraries(engine_tests PRIVATE pocket_engine)
add_test(NAME engine_tests COMMAND engine_tests)
add_executable(trace_tests tests/trace_tests.cpp)
target_link_libraries(trace_tests PRIVATE pocket_engine)
add_test(NAME trace_tests COMMAND trace_tests "${CMAKE_CURRENT_BINARY_DIR}/trace-test")
add_test(NAME trace_backtracking COMMAND trace_tests "${CMAKE_CURRENT_BINARY_DIR}/trace-test" --backtracking)
add_executable(online_tests tests/online_tests.cpp)
target_link_libraries(online_tests PRIVATE pocket_engine pocket_platform_net)
add_test(NAME online_tests COMMAND online_tests "${CMAKE_CURRENT_BINARY_DIR}/online-test-saves")
add_executable(recording_tests tests/recording_tests.cpp)
target_link_libraries(recording_tests PRIVATE pocket_engine pocket_platform_net)
add_test(NAME recording_tests COMMAND recording_tests "${CMAKE_CURRENT_BINARY_DIR}/recording-test")
add_executable(navigation_tests tests/navigation_tests.cpp)
target_link_libraries(navigation_tests PRIVATE pocket_navigation)
add_test(NAME navigation_tests COMMAND navigation_tests)
add_executable(combat_tests
    tests/combat_tests.cpp
    games/town_sweep/town_sweep.cpp
    games/town_sweep/town_replication.cpp
    games/town_sweep/town_net.cpp)
target_include_directories(combat_tests PRIVATE ${CMAKE_SOURCE_DIR})
target_link_libraries(combat_tests PRIVATE pocket_game_common pocket_vehicle_combat pocket_multiplayer)
add_dependencies(combat_tests pocket_scenes)
add_test(NAME combat_tests COMMAND combat_tests)
add_test(NAME town_sweep_autoplay COMMAND combat_tests --town-autoplay "${CMAKE_CURRENT_BINARY_DIR}")
add_test(NAME town_sweep_tour COMMAND combat_tests --town-tour "${CMAKE_CURRENT_BINARY_DIR}")
add_test(NAME town_sweep_replication COMMAND combat_tests --town-replication "${CMAKE_CURRENT_BINARY_DIR}")
add_test(NAME town_sweep_coop COMMAND combat_tests --town-coop "${CMAKE_CURRENT_BINARY_DIR}")
add_test(NAME town_sweep_smoothing COMMAND combat_tests --town-smoothing "${CMAKE_CURRENT_BINARY_DIR}")
add_test(NAME town_sweep_interpolation COMMAND combat_tests --town-interpolation "${CMAKE_CURRENT_BINARY_DIR}")
add_test(NAME town_sweep_render_interpolation COMMAND combat_tests --town-render "${CMAKE_CURRENT_BINARY_DIR}")
add_test(NAME town_sweep_net COMMAND combat_tests --town-net "${CMAKE_CURRENT_BINARY_DIR}")
add_executable(town_net_tests
    tests/town_net_tests.cpp
    games/town_sweep/town_sweep.cpp
    games/town_sweep/town_replication.cpp
    games/town_sweep/town_net.cpp)
target_include_directories(town_net_tests PRIVATE ${CMAKE_SOURCE_DIR})
target_link_libraries(town_net_tests PRIVATE pocket_game_common pocket_vehicle_combat pocket_multiplayer)
add_dependencies(town_net_tests pocket_scenes)
foreach(part agree even bots split_up shells long_game bad_input)
    add_test(NAME town_net_${part} COMMAND town_net_tests ${part})
endforeach()
add_executable(multiplayer_tests tests/multiplayer_tests.cpp)
target_include_directories(multiplayer_tests PRIVATE ${CMAKE_SOURCE_DIR})
target_link_libraries(multiplayer_tests PRIVATE pocket_multiplayer)
add_test(NAME multiplayer_tests COMMAND multiplayer_tests)
add_executable(rally_tests
    tests/rally_tests.cpp
    games/time_to_spare/time_to_spare.cpp
    games/time_to_spare/rally_autopilot.cpp)
target_include_directories(rally_tests PRIVATE ${CMAKE_SOURCE_DIR})
target_link_libraries(rally_tests PRIVATE pocket_game_common pocket_leaderboard pocket_multiplayer pocket_navigation)
add_test(NAME rally_tests COMMAND rally_tests "${CMAKE_CURRENT_BINARY_DIR}/rally-online-test-credential")
add_executable(rally_net_tests
    tests/rally_net_tests.cpp
    games/time_to_spare/time_to_spare.cpp
    games/time_to_spare/rally_autopilot.cpp
    games/time_to_spare/rally_net.cpp)
target_include_directories(rally_net_tests PRIVATE ${CMAKE_SOURCE_DIR})
target_link_libraries(rally_net_tests PRIVATE pocket_game_common pocket_leaderboard pocket_multiplayer pocket_navigation)
# Each part is independent, so ctest -j can run them side by side.
foreach(part stage lead gap even joins room eight_stages)
    add_test(NAME rally_net_${part} COMMAND rally_net_tests ${part})
endforeach()
add_executable(wheels_up_tests
    tests/wheels_up_tests.cpp
    games/wheels_up/flight.cpp games/wheels_up/escape.cpp games/wheels_up/pursuit.cpp)
target_include_directories(wheels_up_tests PRIVATE ${CMAKE_SOURCE_DIR})
target_link_libraries(wheels_up_tests PRIVATE pocket_game_common pocket_navigation)
add_test(NAME wheels_up_tests COMMAND wheels_up_tests
    "${CMAKE_CURRENT_SOURCE_DIR}/games/wheels_up/scenes/wheels_up_flight.scene"
    "${CMAKE_CURRENT_SOURCE_DIR}/games/wheels_up/scenes/wheels_up.scene")
add_executable(leaderboard_tests tests/leaderboard_tests.cpp)
target_link_libraries(leaderboard_tests PRIVATE pocket_leaderboard)
add_test(NAME leaderboard_tests COMMAND leaderboard_tests "${CMAKE_CURRENT_BINARY_DIR}/leaderboard-test-saves")
add_executable(menu_tests
    tests/menu_tests.cpp
    src/game/online_scene.cpp
    src/game/room_scene.cpp
    src/game/servers_scene.cpp
    games/wheels_up/flight.cpp games/wheels_up/escape.cpp games/wheels_up/pursuit.cpp
    src/game/input_scene.cpp
    src/game/side_scene.cpp)
target_include_directories(menu_tests PRIVATE ${CMAKE_SOURCE_DIR})
target_link_libraries(menu_tests PRIVATE pocket_game_common pocket_navigation pocket_afterparty)
add_dependencies(menu_tests pocket_scenes)
add_test(NAME menu_tests COMMAND menu_tests)

add_executable(afterparty_tests tests/afterparty_tests.cpp)
target_include_directories(afterparty_tests PRIVATE ${CMAKE_SOURCE_DIR})
target_link_libraries(afterparty_tests PRIVATE pocket_afterparty)
add_dependencies(afterparty_tests pocket_scenes)
add_test(NAME afterparty_tests COMMAND afterparty_tests)
add_test(NAME headless_afterparty COMMAND pocket_lab --headless --scene afterparty --frames 10)

# The headless runs end at known positions; a change means the scenes or
# the physics behave differently.
add_test(NAME headless_side COMMAND pocket_lab --headless --scene side --frames 120)
set_tests_properties(headless_side PROPERTIES
    PASS_REGULAR_EXPRESSION "player at \\(440\\.00, 324\\.00\\)")
add_test(NAME headless_townsweep COMMAND pocket_lab --headless --scene townsweep --frames 120)
set_tests_properties(headless_townsweep PROPERTIES
    PASS_REGULAR_EXPRESSION "player at \\(349\\.21, 462\\.00\\)")
# Waves and winning: a test scene where each wave's buggy arrives in the
# player's line of fire.
add_test(NAME headless_waves_win
    COMMAND pocket_lab --headless --scene ${CMAKE_SOURCE_DIR}/tests/scenes/waves.scene --frames 900 --fire)
set_tests_properties(headless_waves_win PROPERTIES
    PASS_REGULAR_EXPRESSION "score 200, lives 3, health 100, wave 2/2, won")
# Losing: in the real scene a player that only sits and fires runs out of lives.
add_test(NAME headless_townsweep_lose COMMAND pocket_lab --headless --scene townsweep --frames 5400 --fire)
set_tests_properties(headless_townsweep_lose PROPERTIES
    PASS_REGULAR_EXPRESSION "lives 0, health 100, wave 1/4, town 1/3 OLD TOWN, lost")
add_test(NAME headless_input COMMAND pocket_lab --headless --scene input --frames 10)
add_test(NAME headless_time_to_spare COMMAND pocket_lab --headless --scene time_to_spare --frames 10)
add_test(NAME headless_wheels_up_flight COMMAND pocket_lab --headless --scene wheels_up_flight --frames 10)
add_test(NAME headless_wheels_up COMMAND pocket_lab --headless --scene wheels_up --frames 10)
add_test(NAME headless_servers COMMAND pocket_lab --headless --scene servers --frames 10)
add_test(NAME headless_room COMMAND pocket_lab --headless --scene room --frames 10)
add_test(NAME headless_menu COMMAND pocket_lab --headless --scene menu --frames 10)
