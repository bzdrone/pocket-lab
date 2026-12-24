# Build and run Pocket Lab

[Project README](../README.md) · [Web build](WEB.md) · [Playtesting](PLAYTESTING.md) · [Dependency inventory](DEPENDENCIES.md)

Run the commands from the repository root.

[Linux and Chromebook](#linux-and-chromebook) · [Windows](#windows-native-build-msys2-ucrt64) · [Handheld](#handheld-build-rg34xxsp-knulli) · [Workflow helper](#workflow-helper) · [Scene files](#scene-files) · [Repository layout](#layout)

## Linux and Chromebook

Needs CMake (3.25 or later), Ninja and a C++20 compiler.

```sh
cmake --preset native-debug            # configure (debug, with sanitizers)
cmake --build --preset native-debug    # build
ctest --preset native-debug            # run the tests
./build/native-release/pocket_lab      # open the window (after a release build)
./build/native-release/pocket_lab --scene townsweep      # three towns
./build/native-release/pocket_lab --scene time_to_spare  # eight-stage rally
./build/native-release/pocket_lab --scene wheels_up     # Wheels Up escape run
./build/native-release/pocket_lab --scene afterparty    # Boy Band Brawl: Afterparty Tag
./build/native-debug/pocket_lab --headless --scene side   # no window, scripted input
./build/native-debug/pocket_lab --headless --scene townsweep --frames 1800 --fire  # ...only holding fire
```

The first configure downloads SDL 3.4.2 (checksum-pinned) and builds it
statically inside `build/`. On Debian it needs the X11 and Wayland
development packages SDL lists in its Linux README; on this Chromebook
the missing ones were `libwayland-dev libxkbcommon-dev libdecor-0-dev
libxss-dev libdbus-1-dev`. Configure with `-DPOCKET_WITH_SDL3=OFF` for
a headless-only build with no download.

Use `native-release` for an optimised build. SDL defaults to X11 on the
Chromebook; set `SDL_VIDEO_DRIVER=wayland` to try Wayland.

## Windows native build (MSYS2 UCRT64)

Use the `windows-native` (Release) or `windows-debug` (Debug) CMake
presets from an MSYS2 UCRT64 shell, PowerShell (with MSYS2 UCRT64 on
`PATH`), or any shell shortcut/function:

```sh
cmake --preset windows-native                  # configure
cmake --build --preset windows-native          # build
ctest --preset windows-native                  # run the tests
cmake --workflow --preset windows-native       # configure, build, and test
./build/windows-native/pocket_lab.exe --scene townsweep
```

The Windows configure also downloads curl 8.24.0 (checksum-pinned) and
builds it statically for the optional online sign-in; see
[Online sign-in](PLAYTESTING.md#online-sign-in). Configure with `-DPOCKET_WITH_CURL=OFF`
for a Windows build without HTTPS sign-in.

Replace `windows-native` with `windows-debug` for a debug build. The
[workflow helper](#workflow-helper) wraps these presets for MSYS2 and
Git Bash:

```sh
scripts/pl build                             # configure (if needed) and build
scripts/pl test                              # build and run the CTest suite
scripts/pl run townsweep                     # build and launch townsweep
scripts/pl run side --frames 60 --headless
```

## Windows releases

`scripts/pl package windows` builds `windows-native` and writes
`build/package/PocketLab-windows-REV.zip` and its `.sha256`, where REV is
`git describe` (with `-dirty` for uncommitted changes). The zip holds the game,
its three MinGW runtime DLLs, the scenes and assets, a player
[README.txt](../scripts/windows/README.txt), [NOTICES.txt](../scripts/windows/NOTICES.txt)
and the license texts for Pocket Lab's code, curl, SDL3 and the MinGW-w64 and
GCC runtimes, which giving the build to others requires. It takes nothing else from the build
folder: no tests, saves or credentials. A rebuilt commit gives a zip with the
same entries and timestamps. The packager is
[scripts/package_windows.py](../scripts/package_windows.py).

The [Windows release workflow](../.github/workflows/windows-release.yml) does the
same on a GitHub Windows runner with MSYS2 UCRT64, after the tests pass.
Pushing a tag `v*` publishes the zip and its `.sha256` as a GitHub release;
running the workflow by hand keeps them as a 14-day workflow artifact.
Pocket Lab is public, so a tagged release is public too. Pushing only the
`main` branch does not publish a release.

## Workflow helper

`scripts/pl` works in MSYS2, Git Bash and Linux (including WSL). To call
it as `pl` from any directory, add a function to `~/.bashrc`:

```sh
pl() { "/path/to/pocket-lab/scripts/pl" "$@"; }
```

On Windows it finds UCRT64 under
`/ucrt64/bin` in MSYS2 or in the default MSYS2 installation from Git Bash.
For a custom installation in Git Bash, add its `ucrt64/bin` directory
to `PATH`.

The helper wraps the build, test, run and handheld workflows.
`pl run` and `pl afterparty` build only the shared `pocket_lab` target and
its dependencies. The scene changes, not the executable. Use `pl test`
to build the test programs and run CTest in the same preset.

```sh
scripts/pl help
scripts/pl build
scripts/pl test
scripts/pl run menu
scripts/pl afterparty                  # shortcut for scripts/pl run afterparty
scripts/pl run wheels_up_flight        # direct-launch flight practice
scripts/pl run menu local-gs
scripts/pl party 4
scripts/pl party 4 --autoplay
scripts/pl party replay 2 --gdb
scripts/pl build web
scripts/pl run web
scripts/pl build retro
scripts/pl package retro
scripts/pl package windows
scripts/pl copy //host/share/roms/ports
scripts/pl create login handheld
scripts/pl copy login handheld
scripts/pl copy login
scripts/pl show login
scripts/pl check login
```

`copy` packages the existing handheld build and overwrites matching files
at the destination; it does not rebuild first. Optional `PL_PRESET`,
`PL_SCENE`, `PL_LOCAL_URL`, `PL_RG_HOST` and `PL_RG_PORTS` defaults can
be set in an ignored `local/pl.env` or the environment. The local file is
sourced as shell code, so use only a trusted file. For Bash tab
completion, source `scripts/pl-completion.bash` in the current shell or
in `~/.bashrc`. `create login`, `copy login`, `show login` and
`check login` wrap [scripts/online_login.py](../scripts/online_login.py)
(standard-library Python 3.9+) to mint, copy, inspect locally and verify
saved `ONLINE` sign-ins (see [Online sign-in](PLAYTESTING.md#online-sign-in)).
`PL_SAVE_DIR` overrides the computer's save directory used by these
commands.

## Handheld build (RG34XXSP, Knulli)

The handheld build uses the SDL2 platform (`src/platform/sdl2/`), not
SDL3: Knulli's H700 build has no DRM/KMS and drives the GPU through a
Mali fbdev driver, which only the firmware's own patched SDL2 supports.
SDL2 2.30.12 (the version Knulli ships) is built only to link against;
the binary loads the firmware's `libSDL2-2.0.so.0`, and the port does
not bundle SDL. SDL3 stays the platform for desktop and tablet, for its
pen and touch support.

The [workflow helper](#workflow-helper) wraps the handheld CMake preset:

```sh
scripts/pl build retro       # configure and build
scripts/pl package retro     # package the existing build into build/port/
scripts/pl copy              # package the existing build and copy it to the handheld
```

From MSYS2 or Git Bash, `build retro` and `package retro` run in the
default WSL distribution, which needs the cross-compiler below; from WSL
or Linux they run directly. The build goes to `build/handheld-arm64/`.
`copy` recreates `build/port/` and copies it to the handheld's Samba Ports
directory, overwriting matching files. The destination is
`//PL_RG_HOST/share/roms/ports`, with the handheld's network name from
`PL_RG_HOST` in `local/pl.env`; to use another, set `PL_RG_HOST` or
`PL_RG_PORTS`, or pass the directory: `scripts/pl copy DIR`.
It does not rebuild first. No SSH is needed.

The handheld workflow cross-compiles to ARM64 Linux from WSL (Ubuntu) or
any Debian-style machine. One-time setup:

```sh
sudo apt install g++-aarch64-linux-gnu cmake ninja-build
```

```sh
cmake --preset handheld-arm64
cmake --build --preset handheld-arm64
scripts/package_port.sh               # writes build/port/
```

Copy `build/port/PocketLab.sh` and `build/port/pocketlab/` to
`/userdata/roms/ports/` on the SD card (or over SSH), then update the game
lists on the device; Pocket Lab appears under Ports. The launcher writes
`pocketlab/pocket_lab.log`, whose first line shows the SDL version, video
driver and renderer (with "accelerated" when the GPU draws), and lists
gamepads, including any SDL could not map. `PocketLab.sh` opens the
`menu` picker by default so you can choose a game or quit. Controls:
d-pad or left stick moves, south button jumps/fires/accelerates/selects,
east and west buttons fire/brake/handbrake, Start restarts (or pauses in
scenes with `PauseMenu`), and Select or Menu (Guide) pauses or returns to
the menu from a launched game and quits from the menu.

The libstdc++ and libgcc are linked statically, so the binary needs only
the device's C library and SDL2: glibc 2.38 or later when built on Ubuntu
24.04 (Knulli's build uses 2.40; check with `ldd --version` on the
device). If it fails to start with a `GLIBC_x.y not found` error, build
in an older distribution release. One-shot WAV SFX (`assets/sfx/`) and
background music/fanfares (`assets/music/`) play through SDL's audio
mixer; tank engine loop audio is planned separately.

To try the SDL2 platform on a desktop, configure with
`-DPOCKET_WITH_SDL3=OFF -DPOCKET_WITH_SDL2=ON`. Its `--screenshot` saves
a BMP.

## Scene files

Scenes are text files in `scenes/` and `games/town_sweep/scenes/`, in a format inspired by Godot's
`.tscn`: `[node name= type= parent=]` sections in tree order, each with
`key = value` properties. `--scene NAME` loads `scenes/NAME.scene` from
next to the executable (CMake copies the folder there on every build);
a path to any `.scene` file works too. Values are numbers, `true`/
`false`, `"strings"`, `Vector2(x, y)`, `Color8(r, g, b[, a])` (0-255),
`Color(r, g, b[, a])` (0-1), and shapes `Rectangle(w, h)` and
`Circle(r)`. A mistake stops loading with the file and line, for
example `scenes/side.scene:23: Block 'Ground' has no property 'colour'
that takes Color8(70, 90, 60)`.

Layout and settings live in the scene file; behaviour lives in C++ node
types registered by name (`Runner`, `Patroller`, `Tank`, `Block`,
`Pickup`, ...), the way a Godot script is attached to a node.

Unit scenes in `games/town_sweep/scenes/units/` (`enemy_tank`, `buggy`) are instanced at
runtime by waves, like Godot's `load(path).instantiate()`.

## Sprites and assets

Images live in `assets/`, copied next to the executable with the scenes.
Paths starting `res://` mean that folder, as in Godot:
`texture = "res://assets/sprites/town-sweep-units-48.png"`. A `Sprite2D`
draws one frame of a sheet (`hframes` × `vframes`). For pre-rotated
sheets, the node stays unrotated and code picks the frame from the
heading, as the top-down tank does.

Sprite sheets come from video-toolkit's sprite-sheet process.
`assets/sprites/README.md` records each sheet's source, checksum and
layout; re-render, copy and update it when the art changes.

## Layout

| Path | What |
|---|---|
| `src/engine/` | The Godot-inspired engine: nodes, scene tree, signals, input, drawing, camera, platform interface |
| `src/engine/physics/` | Collision shapes, static and character bodies, areas, the physics space |
| `src/platform/sdl3/` | The SDL3 platform: window, input, drawing |
| `src/platform/sdl2/` | The SDL2 platform for the Knulli handheld: window, keys and gamepad, drawing |
| `src/platform/web/` | The web page and the browser's frame loop |
| `src/engine/online/` | The online account, the game services client, the credential file, JSON and SHA-256 |
| `src/platform/debug/` | The frame watchdog that stops a debug build in a slow frame |
| `src/platform/curl/` | HTTPS through static libcurl (Schannel on Windows, mbedTLS on handheld/Linux) |
| `src/features/` | Vehicle combat, teams, weapons, healing, damage attribution, graph navigation, and shared multiplayer sessions |
| `src/game/` | Lab entry point, menu picker, common game nodes, and side and input scene code |
| `games/afterparty/` | Boy Band Brawl persona builder, foam-tag arena and commentary |
| `games/town_sweep/` | Town Sweep's streets, wave rules, powerups, scenes, and runtime configuration files |
| `games/time_to_spare/` | Time to Spare rally stages, Time Bank, Service Park, and results |
| `games/wheels_up/` | Wheels Up pursuit, driving, vehicle handoffs and flight |
| `scenes/` | Lab scenes: `menu`, `side`, and `input` |
| `assets/` | Images and other files scenes use (`res://assets/...`), with provenance |
| `tests/` | Engine and combat tests (`engine_tests`, `combat_tests`) |
| `docs/` | Product line analysis (`PLE-DOMAIN.md`), scoping (`PLE-SCOPING.md`), design principles, networked play (`ROLLBACK.md`), and debugging and profiling (`DEBUGGING-AND-PERFORMANCE.md`) |
