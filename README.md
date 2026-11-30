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
./build/native-debug/pocket_lab        # headless run with scripted input
```

Use `native-release` for an optimised build. For now the game runs
headless: it prints the player's signals with their physics tick, and
the final state.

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
