# Pocket Lab

A small 2D game, and a place to experiment with it, built to run on two
small machines: an Anbernic RG34XXSP handheld and a Chromebook.

Networking experiments are part of it but not the centre: the game is
meant to be fun and good-looking on its own, with the netcode and its
debugging tools growing alongside.

## Goals

- **Runs on both devices.** On the handheld with its buttons, and on the
  Chromebook with graphics and, ideally, touch and pen.
- **A polished 2D look.** A low internal resolution (around 320×240),
  scaled up; with enough effort, Metal Slug-level polish in its own style.
- **Networking and debugging experiments**, drawn from the netcode
  writing project: client-server prediction and resimulation, smoothing,
  remote players, a simulated link (latency, jitter, loss), trace files,
  deterministic playback and debug overlays.
- **Small enough for the Chromebook.** A light toolchain, at about the level of
  complexity of a small hobby game.

## Build and run

Needs CMake (3.25 or later), Ninja and a C++20 compiler.

```sh
cmake --preset native-debug            # configure (debug, with sanitizers)
cmake --build --preset native-debug    # build
ctest --preset native-debug            # run the tests
./build/native-release/pocket_lab      # open the window (after a release build)
./build/native-debug/pocket_lab --headless   # no window, scripted input
```

The first configure downloads SDL 3.4.2 (checksum-pinned) and builds it
statically inside `build/`. On Debian it needs the X11 and Wayland
development packages SDL lists in its Linux README; on this Chromebook
the missing ones were `libwayland-dev libxkbcommon-dev libdecor-0-dev
libxss-dev libdbus-1-dev`. Configure with `-DPOCKET_WITH_SDL3=OFF` for
a headless-only build with no download.

Use `native-release` for an optimised build.

### The SDL3 spike

The window shows a 360×240 game screen scaled to fit. Move with the
arrows or A/D and jump with Space or W; Esc quits. On a touch screen,
touch the top band to jump and hold the left or right half to move. A
pen (or the mouse) draws a trail whose dot size follows pressure and
whose colour follows tilt; the eraser end clears it. The top-left
readout shows the pointer's kind, position, pressure, tilt and eraser
state; the bottom line shows the video driver and how many pen, touch
and mouse events have arrived.

SDL chooses X11 on the Chromebook by default. To try Wayland:
`SDL_VIDEO_DRIVER=wayland ./build/native-release/pocket_lab`.

## Layout

| Path | What |
|---|---|
| `src/engine/` | The Godot-inspired engine: nodes, scene tree, signals, input, platform interface |
| `src/game/` | The game itself |
| `tests/` | Engine tests |

## Status

Planning. The game will run on a small engine of its own, written in C++
and inspired by Godot. The
platform layer underneath is SDL3; see
[PLAN.md](PLAN.md).
