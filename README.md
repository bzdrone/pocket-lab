# Pocket Lab

A small 2D game, and a place to experiment with it, built to run on two
small machines: an Anbernic RG34XXSP handheld and a Chromebook.

Networking experiments are part of it but not the centre: the game is
meant to be fun and good-looking on its own, with the netcode and its
debugging tools growing alongside.

## Goals

- **Runs on both devices.** On the handheld with its buttons, and on the
  Chromebook with graphics and, ideally, touch and pen.
- **A polished 2D look.** Drawn at 720×480, the handheld's native
  resolution, with smooth code-rendered art; with enough effort,
  Metal Slug-level polish in its own style.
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
./build/native-release/pocket_lab --scene topdown
./build/native-debug/pocket_lab --headless --scene side   # no window, scripted input
```

The first configure downloads SDL 3.4.2 (checksum-pinned) and builds it
statically inside `build/`. On Debian it needs the X11 and Wayland
development packages SDL lists in its Linux README; on this Chromebook
the missing ones were `libwayland-dev libxkbcommon-dev libdecor-0-dev
libxss-dev libdbus-1-dev`. Configure with `-DPOCKET_WITH_SDL3=OFF` for
a headless-only build with no download.

Use `native-release` for an optimised build.

### Test scenes

The window shows the 720×480 game screen, letterboxed to fit if the
window is resized. Esc quits; F1
shows the collision shapes (blue static, orange characters, green
areas, white tops on one-way platforms). The bottom line shows the
video driver and how many pen, touch and mouse events have arrived.

- **`side`** (default): a side-on yard twice the screen's width, with
  the camera following the player. Move with the arrows or A/D, jump
  with Space, W or Up. The shed and garage roofs are jump-through; the
  fence is too tall to jump from the ground, so the way past it is off
  the garage roof. A patroller on the garage roof costs a life. On a
  touch screen, touch the top band to jump and hold the left or right
  half to move.
- **`topdown`**: a fixed view over a grid of town blocks. Left/right turn
  the tank, up/down drive it. Hold the mouse, pen or a finger down and
  the tank steers towards it. No gravity: the same physics, in floating
  mode.
- **`input`**: draw with a pen, the mouse or a finger. Dot size follows
  pressure and colour follows tilt; the pen's eraser end clears it. The
  readout shows the pointer's kind, position, pressure, tilt and eraser
  state. Use it to check what a new device passes through.

SDL chooses X11 on the Chromebook by default. To try Wayland:
`SDL_VIDEO_DRIVER=wayland ./build/native-release/pocket_lab`.

## Layout

| Path | What |
|---|---|
| `src/engine/` | The Godot-inspired engine: nodes, scene tree, signals, input, drawing, camera, platform interface |
| `src/engine/physics/` | Collision shapes, static and character bodies, areas, the physics space |
| `src/platform/sdl3/` | The SDL3 platform: window, input, drawing |
| `src/game/` | The test scenes (`side`, `topdown`, `input`) and their shared pieces |
| `tests/` | Engine tests |

## Status

Early engine work. The game runs on a small engine of its own, written
in C++ and inspired by Godot,
on SDL3. It has a scene tree, signals, input, drawing in local
coordinates, cameras and screen-space layers, and a light physics layer
that serves side-on and top-down games alike. No game yet: three test
scenes. See [PLAN.md](PLAN.md).
