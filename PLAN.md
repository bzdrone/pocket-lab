# Plan

What is settled and what is still open. Docs describe the project as it
is; history belongs in Git.

## Settled

- **Name:** Pocket Lab (`pocket-lab`). "Lab" because it is mainly a game
  plus experiments; reusable parts may be split out later.
- **Devices:**
  - Anbernic RG34XXSP handheld — Linux firmware, PortMaster ports.
  - Chromebook — the Debian Linux VM for development; ChromeOS's own
    browser for pen and touch play.
- **Three builds from one codebase (intended):**

  | Build | Runs where | For |
  |---|---|---|
  | Native Linux | Chromebook Linux VM | Developing and debugging |
  | Web (Emscripten) | ChromeOS Chrome | Pen and touch play |
  | ARM Linux (PortMaster) | RG34XXSP | Handheld play, real LAN tests |

- **C++, with an engine inspired by Godot**: our own small engine with Godot's shape, not Godot itself.
  "Inspired" keeps the code base small and easy to bend to each device.
  The basics to mirror: a scene tree of nodes, `_ready`, a fixed
  `_physics_process` tick (the simulation that is predicted, resimulated,
  traced and replayed), a per-frame `_process` (drawing, interpolation,
  smoothing), signals, groups, scenes loaded from text files, simple
  `CharacterBody2D`-style movement, and `_draw` for custom drawing and
  debug overlays. Left out: Godot's editor, reflection (`Object`,
  `ClassDB`, `Variant`), scripting and resource import.
- **SDL3 as the platform layer** (decided 2026-11-30). Emscripten ships an
  SDL3 port (`-sUSE_SDL=3`, no longer experimental), and SDL3's web
  backend forwards pen pressure, tilt and eraser to SDL3's pen API. Still to confirm
  with a real pen on the Chromebook.
- **Plain C++.** One modern standard (C++20), simple classes and virtual
  functions, no heavy templates or reflection, no exceptions or RTTI.
- **Build system: CMake with Ninja and presets** (decided 2026-11-30).
  Native presets exist; web (Emscripten) and handheld (ARM cross-compile)
  presets come with SDL3. Debug builds use AddressSanitizer and UBSan.
- **Tests without a framework:** plain `CHECK` macros in `tests/`, run by
  CTest, plus a headless run of the game.
- **Not TypeScript** (the arcade projects cover that).
- **Not lockstep.** The networking focus is client-server prediction and
  the debugging features described in the netcode writing project.

## Open

- **SDL3 source per target:** Emscripten's port for the web and SDL3 built
  from source for native and handheld, or one pinned source everywhere.
- **Floating-point results across devices:** x86, ARM and WebAssembly can
  produce slightly different results. Prediction tolerates this (the
  server's state wins), but trace comparison and replay across devices
  do not. Either replay on the same platform and compare traces with a
  tolerance, or use fixed-point simulation state. Decide before writing
  real sim code; `real_t` in `src/engine/math.h` (float for now) is the
  single place to change.
- **Signals and freed nodes:** Godot drops a signal connection when the
  listening node is freed; ours does not yet (listeners disconnect in
  `_exit_tree`). Revisit if this becomes error-prone.
- **Game type:** platformer or top-down.
- **Networking transport:** browsers have no raw UDP, so real play
  between devices needs WebSockets or WebRTC; a simulated in-process link
  needs neither.
- **Art:** code-rendered, hand-drawn, or mixed.
- **Public or private:** private for now.

## To check (from memory, not yet verified)

- RG34XXSP hardware: Allwinner H700, Mali-G31 (OpenGL ES), 720×480
  screen; firmwares (stock, muOS, Knulli) and PortMaster support.
- SDL3 on the handheld (bundled with the port, KMSDRM backend).
- Pen and touch in the Chromebook Linux VM compared with the browser.

## Engine skeleton (in place)

`src/engine/`: `Node` (tree, lifecycle callbacks in Godot's order, paths,
groups, deferred `queue_free`), `Node2D` (transforms), `Signal`, `Input`
(named actions; "just pressed" per physics tick), `SceneTree` (root,
fixed 60 Hz physics tick with a tick counter, per-frame process, backlog
cap, interpolation fraction), and the `Platform` interface with a
headless implementation (fixed time step, scripted input). `src/game/`
has a placeholder `Player` and a headless `main`.

## Next

1. Check the facts above.
2. Spike: an SDL3 `Platform` with one moving sprite and touch and pen
   input, built for all three targets.
