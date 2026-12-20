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
  backend forwards pen pressure, tilt and eraser to SDL3's pen API. Pen pressure
  also reaches the native Linux build on the Chromebook (see SDL3 spike).
- **SDL2 on the Knulli handheld** (decided 2026-12-05). Knulli's H700
  build has no DRM/KMS and drives the GPU through a Mali fbdev driver
  that only its patched SDL2 supports; SDL 3.4.2 has no such backend.
  The handheld build uses an SDL2 platform layer and the firmware's own
  SDL2 (2.30.12), as native Knulli software and most PortMaster ports
  do. SDL3 stays for desktop and tablet, where its pen and touch support
  matters; the handheld needs only keys and a gamepad.
- **Plain C++.** One modern standard (C++20), simple classes and virtual
  functions, no heavy templates or reflection, no exceptions or RTTI.
- **Build system: CMake with Ninja and presets** (decided 2026-11-30).
  Native presets and the handheld preset (`handheld-arm64`, ARM64
  cross-compile) exist; a web (Emscripten) preset comes later. Debug
  builds use AddressSanitizer and UBSan.
- **Tests without a framework:** plain `CHECK` macros in `tests/`, run by
  CTest, plus a headless run of the game.
- **Design size 720×480** (decided 2026-11-30), the RG34XXSP's native
  screen (still to confirm on the device). One game pixel is one screen
  pixel there; the Chromebook window is letterboxed. The earlier
  360×240 suited hand-drawn pixel art, but the art will be smooth,
  code-rendered sprites from video-toolkit. The scenes were rescaled 2×
  (the side scene doubles gravity to keep the jump timing the user
  approved). `SceneTree::viewport_size` holds the size, so another
  device can differ. Debug text is drawn at 2× to stay readable.
- **Not TypeScript** (the arcade projects cover that).
- **Not lockstep.** The networking focus is client-server prediction, as
  framed in the author's article [The Shared Simulation](https://battlestuffsgv.net/shared-simulation.html),
  and the debugging features explored for possible future articles.
- **Both views from one core** (decided 2026-11-30): the engine supports
  side-on (platformer, side-scroller) and top-down games alike. See
  "Games to explore" below.
- **No deterministic simulation for now** (decided 2026-11-30). Build
  the game layer first; determinism, snapshots, traces and replay come
  later with the netcode work.
- **Device-aware input prompts** (decided 2026-12-08): `Input` tracks the
  active `InputDevice` (`KeyboardMouse`, `Gamepad`, `Touch`, `Pen`) and a
  platform-neutral `GamepadState` populated by both SDL3 and SDL2.
  Controllers reported in the first event poll leave keyboard prompts in
  place. A later connection, button press or motion beyond the dead zone
  switches to gamepad prompts.
  Game-facing prompts (`src/engine/input_prompts.*`, used by `Hud`) swap
  automatically for the active device: gamepad face prompts draw a
  4-button diamond with the active direction filled, bumpers/system
  buttons (`L`, `R`, `START`) draw boxed badges, and keyboard-only hints
  such as `F1 SHAPES` (`hint_action = "debug_collisions"`) hide when not
  using a keyboard. `scenes/input.scene` shows connected controller
  identity, SDL3 button labels, and live diamond/bumper/trigger/stick
  readouts alongside pen and touch.
- **Choosing the game (menu scene for now, decided 2026-12-10):**
  `pocket_lab` registers all games and provides a built-in `scenes/menu.scene`
  picker, launched by default on the handheld by `scripts/port/PocketLab.sh`.
  Page through three titles at a time. Online and Quit stay outside the
  selection order and have direct shortcuts on every page.
  `Select` / `Esc` returns to the menu
  from a launched game and quits from the menu (or when a scene is launched
  directly via `--scene NAME`). Revisit separate executables per game if
  games diverge in compile-time options.
- **Menu navigation:** Use `ui_accept` and `ui_cancel` for menu choices.
  Gameplay actions can share the physical controls without activating
  menu rows. Keep the east face button local to cancel in menus so braking
  or firing cannot exit a game. Online, Servers, Room and Replays share
  one upper-right Back button outside the row order. Back preserves room
  membership. Server rows activate on release to allow scrolling by drag.
- **Opt-in pause (`SceneTree::paused`, `Node::ProcessMode`, and `PauseMenu`,
  decided 2026-12-10):** `SceneTree::paused` freezes `Pausable` nodes and area
  overlaps while `Always` / `WhenPaused` nodes still run; scenes opt in via the
  kit `PauseMenu` node (starting with `scenes/side.scene`).
- **Local leaderboards & online boundary (decided 2026-12-10):**
  leaderboards store records locally first (no initial entry — automatic
  day + month + daily run count, with offline pre-2020 `RUN #N` fallback; see
  [docs/LEADERBOARDS.md](docs/LEADERBOARDS.md)). For Time to Spare, full
  Stage 1→8 runs report scores, scored by net remaining banked extra time
  after buying gear/upgrades; since 2026-12-12 a run that uses up its 3
  retries reports too, as a DNF ranked below every finish.
  A separate game services backend owns the public board. Pocket Lab
  queues signed-in finishes and DNFs for `time-to-spare` ruleset `1`, and
  reports on Windows without blocking the game. Ruleset 1 is the game's
  work-in-progress ruleset, so it changes in place until it is released. The
  backend has been asked for a standing WIP ruleset (ruleset `2` next) or an
  explicit dev ruleset.
  The development deployment accepts ruleset 1 scores up to 836,000, and a
  signed-in Windows finish posted there end to end on 2026-12-12.
- **Optional online sign-in (decided 2026-12-11):** login is optional and
  every game plays the same signed out; games read the one shared account
  (`SceneTree::online`) so scoreboards can differ when signed in. Windows
  signs in as a game services guest through libcurl (Schannel) on the
  `ONLINE` screen; handheld sign-in is prepared on Windows and copied. See
  [docs/ONLINE.md](docs/ONLINE.md), the online domain analysis.

## Open

- **SDL3 source per target:** Emscripten's port for the web and SDL3 built
  from source for native, or one pinned source everywhere.
- **Floating-point results across devices** (deferred with the
  deterministic simulation): x86, ARM and WebAssembly can produce
  slightly different results. Prediction tolerates this (the server's
  state wins), but trace comparison and replay across devices do not.
  Either replay on the same platform and compare traces with a
  tolerance, or use fixed-point simulation state. `real_t` in
  `src/engine/math.h` (float for now) is the single place to change.
- **Signals and freed nodes:** Godot drops a signal connection when the
  listening node is freed; ours does not yet (listeners disconnect in
  `_exit_tree`). Revisit if this becomes error-prone.
- **Application scripting experiment:** let game events start registered
  application handlers. A handler can finish synchronously or use a
  C++20 coroutine and `co_await` to suspend and resume later. Event
  dispatch starts the handlers and gameplay continues while any handler
  is suspended. Prototype resuming handlers on scene ticks and cancelling
  outstanding handlers when the scene exits.
- **Networking transport:** browsers have no raw UDP, so real play
  between devices needs WebSockets or WebRTC; a simulated in-process link
  needs neither.
- **Online follow-ups:** a handheld HTTPS transport and cross-device save
  sync, browsing the online board, player/device identity changes, and replay
  verification are open. See [docs/ONLINE.md](docs/ONLINE.md#open-questions).
- **Art:** code-rendered, hand-drawn, or mixed.
- **Public or private:** public since 2026-12-12, after the publication
  review passed; it is also a companion lab for the author's multiplayer
  networking writing, starting with [The Shared Simulation](https://battlestuffsgv.net/shared-simulation.html). Private notes stay in the ignored `local/` folder.
  Public builds keep the `ONLINE` screen, signing in to the development
  deployment of the game services backend (decided 2026-12-12): few
  players are likely to find it before the service is ready for real
  players, and its players and scores may be reset.
  (`video-toolkit`'s license for rendered still sheets and exported sound
  packs is settled as CC BY 4.0 on 2026-12-12.)
- **Product line short name** for the 2D game domain. Ideas so
  far: Sandtable, Muster, Theatre, Kriegsspiel; avoid names echoing
  existing titles (Battle-, -front, -field, -zone).
- **YAML parser:** CMake has an opt-in `yaml-cpp` build for the runtime game file.
  The upstream `yaml-cpp-0.9.0` release is affected by
  [CVE-2026-75432](https://security-tracker.debian.org/tracker/CVE-2026-75432).
  The tracker identifies upstream commit
  `8b2e6ba3288de15ed7a61d5c89cde2ed47327c1e` as the fix and CMake pins it. Prefer a release
  containing the fix when available. Source download and OSV's exact
  commit query were unavailable in the sandbox. Integration also needs a
  decision on a parser adapter with exceptions or a parser with an
  error-return API, such as LibYAML.

## To check (from memory, not yet verified)

- RG34XXSP hardware: Allwinner H700, Mali-G31 (OpenGL ES), 720×480
  screen; firmwares (stock, muOS, Knulli) and PortMaster support.
- On the device: that Knulli's SDL2 picks its Mali video driver and an
  accelerated renderer for our binary, and that the built-in controls
  have a gamepad mapping (Knulli patches SDL2's mapping code).

## Engine skeleton (in place)

`src/engine/`: `Node` (tree, lifecycle callbacks in Godot's order, paths,
groups, deferred `queue_free`), `Node2D` (transforms), `Signal`, `Input`
(named actions; "just pressed" per physics tick), `SceneTree` (root,
fixed 60 Hz physics tick with a tick counter, per-frame process, backlog
cap, interpolation fraction), and the `Platform` interface with a
headless implementation (fixed time step, scripted input).

## SDL3 spike

- **Native Linux: builds and runs.** SDL 3.4.2 is fetched by CMake
  (checksum-pinned) and built statically, with Wayland, X11 and KMSDRM
  backends (KMSDRM is the one the handheld needs). XTest is turned off.
- The engine gained `_draw(Canvas&)` and a `PointerState` in `Input`
  (kind, position, pressure, tilt, eraser). `src/platform/sdl3/` maps
  keyboard, mouse, touch and pen events into `Input` and draws through
  SDL's 2D renderer (first at 360×240; now 720×480, see below).
- On the Chromebook VM, SDL picks **X11** by default; **Wayland** also
  works with `SDL_VIDEO_DRIVER=wayland`.
- **Tested by hand on the Chromebook (2026-11-30, X11 driver):** pen
  events and pen pressure, touch, and mouse all register. So the Linux
  VM passes pen pressure through to SDL3; the web build is not needed
  for pen input. Tilt and the eraser were not specifically checked, and
  Wayland was not tried by hand.
- **Open:** the debug build's leak checker reports 176 bytes leaked at
  exit, with no frames from our code; probably a system graphics
  library. Confirm and add a suppression, or find the source.

## Games to explore

From the game-style videos in video-toolkit's
[`videos/`](https://github.com/bzdrone/video-toolkit/tree/main/videos). These are
directions, not commitments; each would be its own original game, not a
copy of the video or of the game that inspired it.

| Video | View | What it needs from the engine |
|---|---|---|
| Battle victory (inspired by Rescue Raiders) | Side-scrolling battlefield, following camera | Ground units under gravity and a flying gunship without it, two bases, many units and projectiles, lane AI |
| Town sweep (inspired by Crossfire) | Top-down, fixed camera | A tile grid of roads, vehicles following a road graph, waves, items |
| Command Seat (inspired by Battlezone) | Top-down, following camera | Rotating vehicles and turrets, point-and-select orders (suits pen and touch), pathfinding, radar, fog of war, harvesting and building |
| Wheels Up 2D (inspired by Grand Theft Auto) | Top-down, following camera with lead and zoom | Car/foot/aircraft control handoff (enter/exit), drifting vehicles, airborne altitude layer, directed road-lane graph with zone/faction access (police vs MP), pursuit/traffic AI, destructible props |

## Physics-lite layer (built)

The Godot pieces that let one core serve both views, in
`src/engine/physics/` and `src/engine/camera_2d.h`:

- **`CollisionShape2D`** with a `Shape2D`: axis-aligned rectangle or
  circle. Collision ignores rotation and scale; rotating vehicles use
  circles.
- **`StaticBody2D`**: walls, floors and roofs.
- **`CharacterBody2D`** with Godot's two motion modes: *grounded*
  (floor, wall and ceiling judged against `up_direction` and
  `floor_max_angle`) and *floating* (every contact is a wall). As in
  Godot, it doesn't apply gravity itself; game code adds
  `get_gravity() * delta`. `move_and_slide()` steps in pieces no bigger
  than half the smallest shape, pushes out along the shortest
  separation, and slides the rest of the motion and the velocity.
  One-way shapes block only bodies coming down from above.
- **`Area2D`**: `body_entered`/`body_exited` and `area_entered`/
  `area_exited` signals, fired after each physics tick, and when a body
  leaves the tree.
- **Collision layers and masks** on every collision object.
- **`PhysicsSpace2D`**, owned by the scene tree: checks every pair (a
  spatial grid comes when a game needs hundreds of objects). Default
  gravity 980 px/s² down, as in Godot.
- **`Camera2D`**: the first enabled camera to enter the tree is current;
  it centres the view, kept inside its limits, rounded to whole pixels.
  No zoom, rotation or smoothing yet. `SceneTree::screen_to_world` maps
  pointer positions into the world.
- **`CanvasLayer`**: children draw in screen space after the world, by
  `layer`.
- **`_draw` in local coordinates, as in Godot** (decided 2026-11-30):
  before each node's `_draw`, the canvas takes the node's global
  transform combined with the camera, so a node draws around its own
  origin and rotation, parents and the camera apply automatically.
  Unlike Godot, any node may draw, not only `Node2D`s. `Canvas` has
  filled and outlined rectangles and circles, lines, convex polygons and
  debug text. `Node2D::visible` hides a subtree.
- **F1** toggles the collision-shape view (`SceneTree::debug_collisions`).

**Test scenes** (`--scene`): `side` (yard with jump-through roofs, a
fence, a patroller, pickups, following camera, touch controls),
`townsweep` (top-down town grid, rotating tank driven by keys or pointer, fixed
camera) and `input` (the SDL3 spike's pen and touch readout). All are
original placeholders. Each runs headless in CTest; engine tests cover
shape overlaps, landing, wall sliding, one-way platforms, floating mode,
layers, area signals, camera limits, canvas layers and local drawing.

**Played by hand (2026-11-30):** the `side` and `townsweep` scenes both
work and feel good to the user on the Chromebook.

Later, as the games need them: a tile map, a navigation graph, sprites,
camera zoom and smoothing, a spatial grid for the physics space.

## Scene files (built)

Decided 2026-11-30: scenes are text files inspired by Godot's `.tscn`
(see README.md for the syntax), in `scenes/`, copied next to the
executable by CMake.

- **Loader** (`src/engine/scene_file.h`): `[scene format=1]`, then
  `[node name= type= parent=]` sections in tree order; the first node
  is the root, `parent` is a path from it. Properties go through each
  node's `_set()` (Godot's `Object._set`); classes handle their own and
  pass the rest to their base. Errors name the file and line.
- **`Value`**: a slim stand-in for Godot's Variant: bool, number,
  string, `Vector2`, colour (`Color8` 0-255 as in GDScript, `Color`
  0-1 as in Godot) and shape (`Rectangle`, `Circle`; Godot would use
  shape sub-resources).
- **`NodeRegistry`**: type names to factories, with no reflection. The
  engine registers its own types; the game registers `Level`, `Match`,
  `Score`, `Lives`, `PlayerHealth`, `Block`, `Pickup`, `TouchControls`,
  `Hud`, `Player`, `HumanController`, `BotController`, `Runner`,
  `Patroller`, `Backdrop`, `Tank`, `Enemy`, `Streets`, `PenTrail`,
  `InputReadout`.
- **Game rules are feature nodes** (split 2026-12-01, product line
  step 1): `Match` (playing, won or lost; the banner; restart; its
  `win_text` and `lose_text` are properties), `Score`, `Lives` and
  `PlayerHealth`. Each joins its own group and is found with
  `find_match()` and the like (no pointers passed around); a scene has
  the features it contains, and the HUD and the headless summary show
  only those. A game adds its own status line through `HudStatus` (the
  HUD and the summary draw every one; the shared code doesn't know what
  they count): **`Waves`, `Wave` and `Spawn` are Town Sweep's** (moved to
  `games/town_sweep/town_sweep.cpp`, 2026-12-01), and `Waves` is a `HudStatus` showing
  "WAVE n/m".
  `Level` roots can set the scene's gravity.
- **Not yet:** signal connections in the file (scripts connect in
  `_ready`), nested scene instances, sub-resources, saving scenes.
- **Checked:** the headless runs of `side` and `townsweep` end at exactly
  the positions the C++-built scenes did, and CTest now fails if they
  move. Tests cover every value type, typed reads, loading a tree with
  properties, and each error message with its line.

## Sprites (built)

- **Source:** video-toolkit's sprite-sheet guide (`guides/sprite-sheets.md`)
  and its Town sweep example. The user chose the 48-pixel size (tank hull
  48 px long). The sheet is copied to `assets/sprites/` with its
  provenance in `assets/sprites/README.md`.
- **Engine:** `Canvas::draw_texture_region` and `get_texture_size`, with
  textures named by path and loaded on first use (SDL's built-in PNG
  loader; `res://` is the executable's folder). `Sprite2D` (`texture`,
  `hframes`, `vframes`, `frame`, `centered`, `offset`, `modulate`), also
  usable from scene files. Upright sprites snap to whole pixels.
- **Top-down tank:** the node stays unrotated; its `heading` turns
  smoothly and picks each sprite's column (16 headings), the row picks
  the part (hull, turret). It drives the way the sprite faces (the
  heading rounded to the nearest column): driving at the exact heading
  looked like sliding sideways, since the art could point up to 11°
  away (reported by the user). Its collider grew to an 18-px circle to
  match the art. The headless check's expected position moved with
  these changes, to (349.21, 462.00).
- **Checked by screenshot** (`--screenshot`): the tank at -90° and 30°,
  hull and turret aligned. **Played by hand** (2026-11-30): after the
  drive-the-way-it-faces fix, the user said driving "seemed right".
- **License (settled 2026-12-12):** `video-toolkit`'s rendered still sheets
  and exported sound packs are licensed [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)
  (credit `bzdrone`, link to `video-toolkit` and the license, indicate
  changes); its source code is MIT.

**Enemies** (2026-11-30): two enemy tanks (sheet rows 2–3) and two
buggies (rows 4–5) in `townsweep`. `Vehicle` holds what the player's
`Tank` and `Enemy` share (heading, sprites, driving the way the sprite
faces). Enemies drive the roads, picking north, south, east or west
every 1–2.5 s or on hitting something; within `chase_range` (260 px)
they head towards the player half the time. Each has a `seed`, so runs
repeat. They collide with walls and each other, pass through the
player, and cost a life on contact (the player respawns, blinking and
safe for 1.5 s). No shooting yet. Checked by screenshots at several
moments: they stay on the roads; parked at the start, the player loses
two lives in about 15 s. Not yet played by hand.

**Shooting and damage** (2026-11-30), with Town sweep's numbers where
they fit: buggies 2 health, score 100, reload 1.4 s; tanks 4 health,
score 250, reload 2.1 s; the player reloads in 0.34 s.

- The player has 100 health (HUD bar); fires along its heading with
  Space, Z or J, or while a pointer is held. Shells do 20, contact 34;
  a brief safe spell follows a hit, and at zero it loses a life and
  respawns at full health, safe for 1.5 s.
- Enemy turrets turn on their own towards the player (the sheet's turret
  rows) and fire when lined up and within `fire_range`. Destroyed, an
  enemy scores, explodes, and returns to its start after 4 s. Damaged
  enemies show health pips.
- `Bullet` is an `Area2D` made in code: it damages the first vehicle on
  its target layers and stops at walls. `Explosion` is a short effect.
- Settings are scene-file properties: `max_health`, `reload`, `score`,
  `fire_range`, `turret_turn_speed`, `shell_damage`, `contact_damage`.
- **Checked:** `--headless --fire` (hold fire, 30 s) ends at score 500,
  lives 1, health 80, pinned in CTest; screenshots show turrets tracking
  the player and the health bar falling. Played by hand (2026-11-30):
  works; the user says it "could use some tuning" (not yet specified).
- **Known:** a diagonal sprite reaches a little past its round collider,
  so it can look like it overlaps a block corner.

## Waves and winning (built)

- **Engine:** `SceneTree::instantiate(path)` builds a fresh copy of a
  scene file (Godot's `load(path).instantiate()`; files read once and
  cached), `change_scene_now`, deferred `change_scene_to_file` and
  `reload_current_scene`, and `resolve_path` for `res://`. The tree holds
  the registry and `res_root`; `main` loads the first scene through it.
- **Unit scenes:** `enemy_tank.scene` and `buggy.scene` under
  `games/town_sweep/scenes/units/`.
  The four fixed enemies became four waves of 2–4 units entering from
  the left, right and top roads.
- **`Waves` / `Wave` / `Spawn`** (scene-file types): a wave starts once
  the previous one is cleared (the `enemies` group is empty) plus
  `gap`; each `Spawn` shows a blinking marker, then instances its unit
  scene at its position and heading after its `delay`. The HUD shows
  "WAVE n/m" and a banner as each starts.
- **Win and lose:** `Match` has a phase. Clearing the last wave wins
  ("TOWN CLEAR", set by `townsweep.scene`); losing the last life loses
  ("GAME OVER") instead of
  silently resetting. Players and enemies stop; after a second, R,
  Enter or a tap reloads the scene. The side scene gets game over too.
- **Enemies** no longer respawn by default (`respawn_seconds`); seeds
  default to one derived from the start position.
- **Checked:** `tests/scenes/waves.scene` (a corridor in the player's
  line of fire) wins headless with score 200; the real scene, with a
  player that only sits and fires, ends lost; both pinned in CTest.
  Engine tests cover instancing, scene changes and deferred reloads.
  Screenshots show the wave banner, the arrival marker and the win
  screen. `--fire` also works with `--screenshot`. Not yet played by
  hand, and the restart path is only covered by the engine reload test.

## Product line direction (decided 2026-12-01, to be taken slowly)

Pocket Lab is heading towards a small software product line (product line
engineering, PLE): the engine and shared game
features are the **platform**, and each game (**Town Sweep**, later
**Command Seat**) is an **application** that declares the features it
uses and sets their parameters. Variability is introduced **a bit at a
time**, only when a game needs it; nothing is extracted ahead of need.

**Domain: real-time 2D games.** Combined arms is an implementation
track (Town Sweep, then Command Seat), with Wheels Up 2D alongside
Command Seat, Battle Victory, the roguelike candidate and Time to Spare
as scope drivers in [product line scoping](docs/PLE-SCOPING.md).
Roguelike-style
mechanics such as dungeon generation, loot and wielding are in scope,
but a roguelike must adapt them to real-time fixed ticks. Rogue 5.4 is a
reference, not a turn-based target. Tile-based movement is still an
option. This scope does not schedule a roguelike build or add a dungeon-generation
dependency. See the [PLE domain analysis](docs/PLE-DOMAIN.md) for the
feature model, [product line scoping](docs/PLE-SCOPING.md) for the
games and reference drivers that exercise it, and the
[weapons requirements](docs/WEAPONS.md) for weapon variation points. A
short name is open.

**Shared combat concepts:** keep teams in the domain, including for a
solo adventurer versus monsters. Team affiliation does not require a
player record or team scoring. A standalone turret is a stationary
vehicle: it shares vehicle combat and can aim without a driver or a
movement controller. A rotating weapon mount on a vehicle is not a
separate vehicle. The [vehicle-enabled shooter analysis](docs/VEHICLES-AND-SEATS.md)
compares solo vehicles, separate driver and gunner seats, and enterable
stationary turrets. Multiplayer is a design target: the server resolves
seat and control changes using the same rules as standalone play. This
analysis does not change the implementation order.

**Terrain materials:** tarmac, gravel, mud, ice, snowbanks and off-road
ground are one authoritative terrain-material concern that drives both
surface physics (traction, lateral grip, drag) and pathfinding (passability
and edge costs), modulated by mover kind or equipment (e.g. tyres, tracks,
on-foot, or airborne bypass). See [terrain materials](docs/TERRAIN-MATERIALS.md).
Time to Spare's ice stage is the first playable consumer; shared kit
extraction waits until a second consumer (such as Command Seat) needs it.

### Working design principles

Use [Design principles](docs/DESIGN-PRINCIPLES.md) to review system
proposals and implementation trade-offs. Keep Pocket Lab's concrete
choices here and in the relevant feature docs.

### Platform and applications

**Layers (target):** engine, kit, and game. See the
[PLE terminology mapping](docs/PLE-DOMAIN.md#terms).

- `src/engine/`: the core; knows no game.
- `src/features/`: the kit, whose shared game features each have tests and a
  declared list of parameters (name, type, default, range).
- `games/<name>/`: a game with a manifest naming its features and
  game-wide settings, plus its scenes, units, assets and a little glue.

**Game configuration:** each game keeps its feature selection in a
checked-in `game.conf` fragment using Kconfig syntax (for example,
`CONFIG_VEHICLE_COMBAT=y`). Edit the fragment directly or use Kconfig
tooling. Run `python3 scripts/sync_game_features.py games/town_sweep` to
copy enabled feature choices into the generated `features` list at the
top of `game.yaml`. The launch path will read `game.yaml` and validate
those selections against the compiled features and their dependencies.
Gameplay tuning, including wave schedules and unit stats, also belongs
in `game.yaml`. Scene files describe layout.

**Steps, one at a time** (each keeps the headless tests passing; pinned
results may move only with a reason):

1. **Done (2026-12-01):** `GameState` split into `Match`, `Score`,
   `Lives` and `PlayerHealth` (see "Scene files"). The headless results
   of all five runs are unchanged; screenshots show the HUD as before.
2. **Done (2026-12-01):** players and controllers (see docs/PLE-DOMAIN.md,
   "Players, soldiers and vehicles"). A `Player` node has a `Controller`
   child (`HumanController` with the old tank input code, or
   `BotController` with the old enemy AI: road-roaming, chasing, `seed`,
   `chase_range`, `fire_range`) and the body it controls. The `Vehicle`
   body asks its controller during its own tick (`drive()` before moving,
   `aim_heading()` and `wants_fire()` after), and holds the gun (muzzle,
   shell speed and life, `reload`, `shell_damage`) and the turret slew
   (`turret_turn_speed`; 0 keeps it fixed forward). Unit scenes are now
   a `Player` root with a `BotController` and an `Enemy` body; the
   player's tank is a `Player` "You" with a `HumanController`. A Player
   passes `position` and `heading_degrees` to its body (so spawns work)
   and removes itself once its body is gone. Bullets and explosions go to
   the scene root. Team and per-player score come with step 3.
   **Checked:** all five headless runs and 20 intermediate runs of the
   `townsweep` scene match the previous build exactly; a screenshot shows
   combat as before. The side scene's `Runner` is unchanged (not part of
   the domain yet).
3. **Done (2026-12-01):** teams. Each `Player` has a `team` (0–3) and
   gives it, with its id and name, to the body it controls; the body's
   collision layers come from the team (`team_layer`: teams 0 and 1 keep
   the old player and enemy bits). Shells and the enemies' ramming
   hitbox hit opponents' layers; bots aim at and chase the nearest
   opponent. Every hit carries its attacker (player id, team) and cause
   (`shell`, `ram`). A scene's `Events` node has a `unit_destroyed`
   signal: vehicles report their destruction there, `Score` (property
   `team`) counts its team's kills, and each `Player` keeps its own
   score; `Enemy` no longer adds score itself. Defaults kept from Town
   Sweep: vehicles are blocked by teammates and pass through opponents;
   pickups are still for the human's body. At this step `Waves` still
   counted the `enemies` group.
   **Checked:** all five headless runs and 20 intermediate `townsweep` runs
   match the previous build exactly; a temporary trace showed hits
   attributed both ways ("You destroyed Buggy by shell: +100", "Buggy
   destroyed You by shell").
4. Split domain from application: `games/town_sweep/` (the `townsweep`
   scene, its units and a manifest; register only the types its
   features need, so the loader rejects anything else) and
   `src/features/` (only what the table calls shared: vehicles, turrets,
   combat, teams). The streets and wave code now live in
   `games/town_sweep/`. `Waves` tracks pending arrivals and listens for
   `unit_destroyed` for the player IDs it spawned. The headless win and
   loss checks still pass.
   Vehicle combat now builds as its own library in `src/features/` with
   a separate node registration entry point. Town Sweep registers its
   own road-roaming policy. The kit requests a heading when the previous
   decision expires or the vehicle hits a wall, then handles per-tick
   steering, aiming, and firing at the nearest opponent. Move locations
   and explicit target orders are the next interface step.
   Town Sweep's scenes
   now live alongside the application and are packaged under the existing
   `scenes/` paths. Feature selection at launch is still pending.
5. Command Seat, first slice, kept small so it tests the split rather
   than building a strategy game: a following camera, a few of the
   player's tanks, select one and point to move (pen, touch or mouse)
   along roads, an enemy group using the shared combat, and a win by
   destroying an enemy building. Built only from shared features plus
   its own; any feature it has to fork or work around shows a boundary
   in the wrong place. This step brings terrain, roads and path planning
   and following (domain features per docs/PLE-DOMAIN.md, "Navigation")
   into the domain.
6. Terrain and roads for both games: Town Sweep's `Streets` and `Block`
   grid become terrain tiles and a road layer, and its road-roaming
   moves onto the road graph. Town Sweep should play the same.
7. Give feature types a declared parameter list, used for validation and
   docs.

Open questions for this direction are listed under "Open" above.

## Powerups and city blocks (Town Sweep, built 2026-12-08)

Formal weapon requirements and cross-game boundaries live in
[docs/WEAPONS.md](docs/WEAPONS.md); the implementation uses game-dev
and player terms (see [which terms when](docs/PLE-DOMAIN.md#terms)).

1. **Done — Rapid-fire powerup (first slice):**
   - **Kit (`src/features/vehicle_combat.*`):** gun stats and live state
     live in `Weapon` and `WeaponMount` (`reload` and `shell_damage`
     scene keys still configure the base gun). `Hit` and `UnitDestroyed`
     capture `weapon_id` at fire time. `ControlledVehicle` exposes
     `apply_fire_rate_boost(interval_multiplier, duration)`,
     `clear_weapon_boosts()`, `has_fire_rate_boost()`,
     `get_fire_rate_boost_remaining()`, and `get_shot_interval()`.
     Invalid multipliers or durations are rejected; recollecting
     refreshes without stacking; active shot cooldowns are preserved;
     death/respawn and scene restart clear active boosts.
   - **Town Sweep (`games/town_sweep/`):** `Pickup` stays score-only.
     `Powerup` (`kind = "rapid_fire"`, `interval_multiplier = 0.45`,
     `duration = 8.0`, optional expiry `lifetime`) is collectible only
     by the player's tank and uses frame `96` of
     `town-sweep-units-48.png`. `PowerupStatus` (`HudStatus`) reads the
     tank's simulation timer directly; `Hud::_draw` stacks extra status
     readouts cleanly below the top bar.
2. **Done — Triple-shot powerup (second slice):**
   - **Kit (`src/features/vehicle_combat.*`):** `Weapon` adds
     `projectile_count` and `spread_degrees` for symmetric multi-shell
     spread. `WeaponMount` and `ControlledVehicle` add
     `equip_temporary_weapon(weapon, duration)`,
     `clear_temporary_weapon()`, `has_temporary_weapon()`,
     `get_temporary_weapon_remaining()`, and `get_base_weapon()`.
     Swapping and restoring preserve active cooldowns and compose with
     active fire-rate boosts; in-flight shells keep their firing
     `weapon_id` even after the temporary weapon expires.
   - **Town Sweep (`games/town_sweep/`):** `Powerup` adds
     `kind = "triple_shot"` (`projectile_count = 3`,
     `spread_degrees = 18`, `duration = 8.0`, `"triple_cannon"`,
     frame `97`). `PowerupStatus` displays both timers when rapid fire
     and triple shot overlap (`RAPID X.XS  TRIPLE Y.YS`).
3. **Done — Repair powerup and previs city blocks:**
   - **Kit (`src/features/vehicle_combat.*`):** `ControlledVehicle`
     exposes `get_health()`, `get_max_health()`, and `heal(amount)`
     (clamping to `max_health`, rejecting `<= 0` or dead vehicles, and
     updating `PlayerHealth` immediately on `Tank`).
   - **Town Sweep & sprites:** `Powerup` adds `kind = "repair"`
     (`heal_amount = 40`, frame `99` on `town-sweep-units-48.png`),
     leaving the pickup on the road when the tank is already at full
     health. `Block` skips its flat fallback rectangle when a child
     `Sprite2D` named `"Sprite"` is attached. The 11 town blocks in
     `townsweep.scene` use the 8-variant city-block sheet
     `town-sweep-blocks-88.png` rendered from `video-toolkit`, and
     `Streets` matches the previs asphalt and tiled plaza fountain.
- **Checked:** `tests/combat_tests.cpp` covers all three slices
  (independent guns, validation, cooldown preservation, refresh, expiry,
  uncollected despawn, ineligible enemy overlap, symmetric spread,
  late-shot `weapon_id` attribution, rapid+triple composition, healing
  and full-health skip, clear on respawn, and HUD timer parity). All 7
  CTest suites pass with pinned headless runs unchanged; screenshots
  verified the blocks, plaza, spread fan, repair icons, and HUD pill.

## Road-graph navigation and steering (Slice 1, built 2026-12-08)

The design draws on background research into graph representations, A\*,
Dijkstra maps, flow field tiles, and steering behaviors.

- **Kit (`src/features/navigation.*`):**
  - `NavGraph` interface (`get_node_count`, `get_node_position`,
    `get_neighbors`, `find_nearest_node`, `get_component_id`,
    `estimate_cost`) and concrete `RoadGraph` with connected-component
    labeling (`rebuild_components()`) for fast unreachability checks.
  - `NavMap` scene-tree lookup (`find_nav_graph`) and A\* `find_path()`
    supporting edge weights, deterministic tie-breaking, and temporary
    `NavEdgePenalty` detours.
  - `PathFollower` steering helper with mid-segment start skipping,
    in-place pivot alignment (`pivot_angle` without false stuck
    timeouts), corner capture (`waypoint_radius`), goal slowing
    (`slow_radius`), and progress-timeout `Blocked` detection.
- **Orders and avoidance (`src/features/vehicle_combat.*`):**
  `BotVehicleController` now executes `MoveOrder` destinations via
  `choose_move_order(vehicle, last_status)`, preserves active routes when
  re-issued the same goal node, yields to teammates ahead (replanning
  with temporary edge penalties on head-on or stalled encounters), and
  falls back to direct targeting when no `NavMap` exists.
- **Town Sweep (`games/town_sweep/town_sweep.cpp`):** `Streets` owns a
  `TownRoadMap` over the 5×4 street intersection grid (drawn in F1 debug
  mode), and `BotController` assigns deterministic tactical roles
  (`flank`, `intercept`, `standoff`) to pick purposeful street
  intersections around the opponent instead of wall-bumping randomly.
- **Checked:** `tests/navigation_tests.cpp` (`RoadGraph`, A\* weights,
  penalties, disconnected components, `PathFollower` pivot/corner/stuck)
  and `tests/combat_tests.cpp` (wall-free block routing, head-on
  teammate resolution, no-map fallback). All 8 CTest suites pass, and
  screenshots of the Town Sweep scene at frames 240, 360, and 540 confirm
  centerline turning and flanking around city blocks.
- **Known limitation:** the default Euclidean A* heuristic can overestimate
  costs when an edge is cheaper than its geometric length, returning a
  non-shortest route. Town Sweep uses geometric edge costs; cheaper weighted
  edges need an admissible heuristic or Dijkstra before relying on optimality.

## Sound effects and music (Slice 1, built 2026-12-08)

- **Source:** synthesized mono 44.1 kHz 16-bit PCM WAVs exported from
  `video-toolkit`'s `sounds/2026-12-08-town-sweep-sfx` and
  `sounds/2026-12-08-town-sweep-music` packs (`assets/sfx/` and `assets/music/`
  with provenance and checksums in each folder's `README.md`).
- **Engine & platforms (`src/engine/audio.*`, SDL3 + SDL2):** `SceneTree::audio()`
  queues one-shot SFX (`Audio::play`) and dedicated music commands
  (`Audio::play_music`, `Audio::stop_music`), `HeadlessPlatform` clears them
  silently, and both `Sdl3Platform` (`SDL_AudioStream`) and `Sdl2Platform`
  (`SDL_OpenAudioDevice` callback) load, convert, cache, and mix 24 SFX voices
  plus four tracks with optional crossfades in `SoundMixer`. Track zero
  retains immediate music changes for existing callers.
- **Town Sweep triggers:** `player-shot`, `enemy-shot`, `armour-hit`,
  `shield-hit`, `boom` (buggy), `big-boom` (tanks), `item-get` (`Pickup` /
  `Powerup`), and `warning` (`Waves::start_wave`), plus `Match`-driven
  background loop (`town-sweep-loop`) and victory fanfare (`town-sweep-win`).
  `engine-loop.wav` (continuous tank engine sound) is deferred to a second pass.

## Town Sweep — known issues and open work (reviewed 2026-12-12)

See [games/town_sweep/README.md](games/town_sweep/README.md) for current rules
and file layout. Open bugs and design choices identified during review:

- **`Vehicle` heading/rotation mismatch (`src/features/vehicle_combat.cpp`):**
  `show_heading()` rotates `Hull` and `Turret` sprites smoothly by the
  sub-column remainder (`h - column_angle`), while `steer()` and firing snap to
  22.5°-quantized `shown(heading)` / `shown(turret_heading)`. Movement and
  shots can therefore deviate up to ±11.25° from where the rotated sprite
  visibly points. Open choice: drive/fire along continuous headings (keeping
  smooth sprite rotation) or remove remainder sprite rotation so visuals stay
  locked to the 16 snapped directions.
- **Central plaza fountain has no collider:** `Streets::_draw` draws the 88×72
  plaza island and fountain at `(440, 240)` in `games/town_sweep/town_sweep.cpp`,
  but `games/town_sweep/scenes/towns/old_town.scene` has no static collider there,
  so the player tank can drive straight through the fountain (bots avoid it via
  `TownRoadMap`).
- **No `PauseMenu` in `townsweep.scene`:** Pressing `Select`/`Esc` returns
  immediately to the menu instead of pausing (unlike `scenes/side.scene`).
- **Previs parity and unused assets:** pickups and powerups are placed
  statically from frame 0 (`assets/sfx/item-spawn.wav` is imported but unused;
  Bonus Star frame `98` on `town-sweep-units-48.png` is unused while `Pickup`
  draws procedural circles). Old Town has 4 waves (12 enemies) vs. the
  previs's 5 waves (16), a fixed player turret (`turret_turn_speed = 0`),
  and pulsing rings instead of directional road chevrons.
- **`game.conf` omits navigation:** `games/town_sweep/game.conf` declares
  vehicle combat, teams and damage attribution, but does not yet list
  navigation even though `town_sweep.cpp` uses `features/navigation.h`
  (reconcile when runtime `game.yaml` feature validation lands).

## Town Sweep tour

- The default menu entry runs three towns with four waves apiece. The tour
  swaps whole arenas at fixed-tick boundaries; score carries and one life
  is replenished up to three. New towns get fresh pickups and a fresh tank.
  The SDL3 replay flags still select the original Old Town arena.
- New towns keep Old Town's road geometry and use different block art,
  landmarks and spawn schedules. Distinct road layouts or a traversable
  canal bridge would be separate work.
- `town_sweep_tour` exercises all authored spawn schedules and win, loss and
  restart flow. Hand-playtest the full tour to tune enemy pressure, spawn
  gaps and the between-town life reward.

## Local replay and trace validation

### Why we are doing these slices

- **Material for a possible article:** These slices support a possible
  future article on trace debugging and deterministic playback. Building
  focused slices here tests practical claims against a real C++20 game
  loop so advice is earned in code rather than recalled from memory, and
  supplies clean distilled snippets and real trace excerpts.
- **Payoff for Pocket Lab itself:** Gives the engine repeatable bug
  reproduction for live play sessions and establishes a trace-validation
  foundation that later netcode slices (prediction, rollback, replication)
  can use to catch broken state restores.
- **Design rule:** Keep the implementation plain C++20, small, and
  orthogonal per [design principles](docs/DESIGN-PRINCIPLES.md).

### Slices

1. **Slice 1 — SDL3 local record/replay (built):**
   - Wrap both clock reads and event polling at their SDL3 call sites.
     Record raw clock values and event outcomes,
     including empty polls. Replay substitutes those outcomes without
     calling the live sources, so input mapping and tick scheduling still
     run. The stream is ordered, with no per-call labels.
   - [Run it on Town Sweep](README.md#local-replay-experiment-sdl3) with
     `--record FILE` and `--replay FILE`. The first Windows run matched
     the reported gameplay probes in both passes. This is windowed,
     local and same-build; it does not prove a mid-run restore or
     agreement across machines.
2. **Slice 2 — Separate simulation and local trace streams (built):**
   - The same `Trace` API, recorder, and validator serve two independent
     positional streams. `sim_trace` samples vehicle position and health
     and bot RNG draws. `local_trace` samples elapsed time and step count.
     There is no required marker or type tag per sample; a marker can be
     added explicitly as a breadcrumb.
   - [Trace comparison](README.md#trace-comparison) in same-schedule local
     replay checks both streams strictly. It reports the first differing
     sample with frame, tick, payload byte offset, and the differing bytes.
     The simulation still computes its values; only Slice 1 substitutes
     recorded inputs. Simulation-only and alternate comparison policies
     are separate future uses, not flags on each trace call.
3. **Slice 3 — Backtracking walkthrough (verified):**
   - Keep the input recording separate from the traces. When tracing a
     difference upstream, add equivalent observations to both runs. Replay
     the same recording on the base build with the new calls to generate a
     reference trace for that pass, then validate the run under investigation
     against it. The first mismatch locates the earliest observed difference.
   - In windowed Town Sweep, upstream probes narrowed a planted scene
     difference from tick 142 to tick 114. The local trace matched for
     the full run, and reverting the scene change restored simulation
     agreement. This was not an observed nondeterminism bug.
   - `trace_backtracking` checks the same diagnostic pattern in a small
     SDL-free simulation. It does not test headless SDL replay or agreement
     across different frame schedules.
   - A blind investigator used temporary markers to identify the failing
     sample and upstream probes to identify the changed scene property.
     Restoring that property confirmed the diagnosis. This checks one
     planted case, not how well the workflow generalizes to real bugs.

### Questions and learnings for a possible article

When implementing and running each slice, keep brief notes on surprises,
open questions, and concrete measurements that may belong in the article:

- **What actually broke live-vs.-headless replay first** (e.g.,
  render-frame vs. tick-boundary leakage, `apply_pending_scene()` in
  `SceneTree::advance()`, pointer sampling timing, or bit-exact float
  comparisons such as `-0.0` or `NaN`).
- **Measured trace size and overhead:** bytes/tick and bytes/minute for
  the separate simulation and local streams, plus the runtime cost of
  recording or validating compared with tracing off.
- **Backtracking ergonomics:** how quickly an initial simulation mismatch
  can be narrowed with new samples or markers, including when the relevant
  first difference is in the local stream.
- **Article candidates:** note any clean 5–15 line distilled code shapes
  and ~6-line real mismatch excerpts worth carrying back into the article
  draft (stripping project plumbing and stating omitted context in one
  line).

### Replay feature backlog

**Direction for playtesting:** Record gameplay automatically so a player
can decide *after* an interesting moment that it is worth reviewing.
The SDL3 session manager starts at application launch and closes the
recording at shutdown or when the player opens Replays. Returning from
the library starts a fresh recording at the menu. A separate scene tree
consumes recorded input and timing, sharing the live window and mixer.
Only the live session has access to saves, online services and score
reporting. The recorded Online view contains only state flags. Old Town
and Wheels Up also support explicit recordings. See the [replay instructions](README.md#local-replay-experiment-sdl3).

#### 1. Capture a run without preparation

- [x] Record from the initial menu or built-in game scene across game changes.
- [ ] Mark retries, scene changes and the end of each attempt within a visit.
- [x] Include keyboard and gamepad input, analog steering and triggers,
  device changes, timing and the initial state needed to replay the run.
  Include pointer input. Exclude credentials, text and unbound key identities.
- [x] Keep up to 20 complete automatic sessions under a 100 MiB budget.
- [ ] Let the player pin a run, discard it or bookmark a moment with one button.
  Preserve the start of each retained attempt until checkpoint restore
  works. A rolling tail of inputs alone cannot reconstruct an ongoing chase.
- [ ] Identify the game, scene, build, content revision, settings and any
  random seeds. Warn about incompatibility before playback.
- [ ] Measure frame-time cost and bytes per minute. Handle a full disk or
  interrupted recording without interrupting play.

**First acceptance test:** Launch Wheels Up from the menu, drive with a
gamepad, mark a close call, retry, then retrieve the first attempt. Replay
it twice on the same build and machine. Verify the same inputs, gate impact
tick and outcome, or report the first divergence. Repeat with a keyboard.

#### 2. Review the moment together

- [x] Browse by session date, duration and visited screens. Play from startup.
- [ ] Add outcomes and bookmarks to the library. Add
  timestamped notes and jump to the seconds before a marked event.
- [ ] Play at real speed, pause, slow down, advance one physics tick or
  loop a section. Initially seek by replaying from the start.
- [ ] Toggle input, speed, steering, braking, drift and pursuer distance.
  Show what each driver observed, its chosen crossing, warning, intended
  path and remaining commitment alongside the player's actual movement.
- [ ] Generate a timeline of close calls, gaps, collisions, handoffs,
  audio cues and outcomes. Export a short local video with game audio,
  with or without overlays, plus a readable event summary.

#### 3. Evaluate changes and practise alternatives

- [ ] **Exact replay.** Compare simulation and timing traces against the
  original. Flag the first differing tick and retain the inputs for
  further investigation. Keep playback isolated from saves and score
  submissions.
- [ ] **Tuning comparison.** Run the same inputs against two configurations
  side by side. Mark when their paths diverge enough that the recorded
  steering may no longer make sense. Compare warning time, closest pass
  and recovery time around the same encounter.
- [ ] **Take over.** Resume live control just before an interception and
  save the new attempt as a branch while preserving the original.
- [ ] **Checkpoint and seek.** Verify restored state against uninterrupted
  playback, including pending input, police observations and timers.
  Use verified checkpoints for fast rewind and long-session recording.
- [ ] **Regression runs.** Keep selected anonymized recordings as repeatable
  tests for difficult turns, missed interceptions and vehicle handoffs.
- [ ] **Broader coverage.** Extend to other games and SDL2 handheld capture.
  Check fidelity on each platform before relying on cross-device playback.

**Open decisions:** Should custom scenes support session capture?
What storage budget and retention policy fit handhelds? Should the primary recording
store platform events, normalized inputs per physics tick, or both?

## Co-op Town Sweep rollback and selective prediction

### Why we are doing these slices

- **Material for a different possible article:** These slices support a
  possible future article on saving, restoring, resimulating, selective
  rollback, and separating normal latency mispredictions from engine bugs.
  Prose first shapes what these slices need to test; building the slices here
  verifies the claims in plain C++20, surfaces real hidden-state bugs, and
  supplies concrete measurements and 5–15 line distilled snippets.
- **Payoff for Pocket Lab itself:** Adds 2-player co-op Town Sweep, builds
  verified mid-run `save_state` / `load_state` (which also unlocks *Checkpoint
  and seek* and *Take over* in the replay feature backlog), and establishes the
  per-tick `PlayerInput` and rollback core that client-server prediction will
  build on next.
- **Design rule:** Keep the code plain C++20 with simple classes and virtual
  functions (no reflection or heavy templates) and orthogonal per
  [design principles](docs/DESIGN-PRINCIPLES.md). Everything runs in a single
  process with zero sockets and no new dependencies.
- **Scope boundaries:**
  - **Sandbox:** Reuse Town Sweep and its existing arena; no separate co-op
    scene or tour-specific simulation. Make the AI second player and the
    agreed-tick schedule independent session options. Defaults keep the
    current solo game and normal stepping. Co-op uses the fixed camera,
    `team = 0`, shared `Lives` and `Score`, Player 2's tank tinted via
    `Sprite2D::modulate`, and `PlayerHealth` / `PowerupStatus` adapted for two
    player tanks.
  - **Player 2 input:** An external wingman AI (reusing Town Sweep's
    `BotController` logic) watches the agreed world, decides a `PlayerInput`,
    and feeds it through the exact same player-input pipeline as Player 1. Both
    tanks run the same `CommandController`; neither tank knows whether its
    input came from a keyboard or gamepad, an AI, a recording, or a network
    peer. No second gamepad support is needed yet.
  - **Artificial latency and jitter:** Vary how many ticks `agreed_tick`
    advances each frame using a deterministic schedule (for example,
    `0, 0, 3, 1, 0, 2…`) instead of building a fake packet queue.
  - **Rollback model:** Always roll back and replay: each frame restores the
    agreed checkpoint before advancing (see Slice 2).
  - **Out of scope for these slices:** Mid-game/late join, visual smoothing,
    real network sockets, and a second gamepad.

### Slices

1. **Slice 1 — Per-tick `PlayerInput`, 2-player co-op Town Sweep, and variable `agreed_tick` advance:**
   - Define a compact per-tick `PlayerInput` (`turn`, `drive`, `fire`) and a
     shared `CommandController` so gameplay vehicles stop reading singleton
     `SceneTree::input()` directly.
   - Optionally add a second player tank to Town Sweep. The external wingman
     chooses controls at the same input opportunity as P1. Both use the same
     player-input pipeline. Agreed ticks consume already collected commands;
     catching up does not ask either player to choose past moves. Keep the
     wingman's decision state outside the rollback checkpoint.
   - Add a deterministic `agreed_tick` advance schedule supporting zero delay,
     fixed delay, and jittery advance (`0, 0, 3, 1…`), establishing a zero-delay
     `sim_trace` baseline and observable delayed-lockstep input lag.
   - **Implemented:** Town Sweep accepts independent `--wingman` and
     `--agreed-step normal|fixed|jitter` options. The `town_sweep_coop`
     CTest captures both players' controls for 360 ticks, removes the
     wingman input source, and compares the sampled simulation bytes across
     all three schedules. See the [Town Sweep guide](games/town_sweep/README.md#local-co-op-input-experiment)
     for a playable check.
2. **Slice 2 — Rollback and prediction for P1's view:**
   - **What P1 sees and hears.** P1's inputs are known locally. P2's are
     treated as unknown until agreed, even though the wingman runs in the
     same process; predicted ticks repeat P2's last confirmed input without
     asking the wingman again.
   - **Frame order.** Restore the agreed checkpoint, run any newly agreed
     ticks, save a checkpoint, predict up to the current local tick, then
     process and draw the predicted state.
   - **Only agreed ticks change the scene tree.** Agreed ticks are never
     rolled back, so they may create and destroy nodes freely. Predicted
     ticks may only change state on nodes that existed at the checkpoint,
     so a rollback restores state without undoing tree changes. Where the
     simulation would create or remove something, prediction records a
     state instead: a dying enemy stays drawn, a collected pickup stays
     drawn with its effect applied, and a spent bullet is hidden. Wave
     spawns appear when agreed. Debug builds fail if a predicted tick
     changes the tree outside the cosmetic layer.
   - **Cosmetic nodes.** Visual and audio nodes that may read the
     simulation but never change it. They aren't checkpointed or rolled
     back; they run on the local clock and live under their own node.
     They aren't physics bodies or areas; to detect a hit they query
     positions.
   - **Three kinds of ticks, two moments.** Each frame runs newly agreed
     ticks, re-predicted ticks and the present (newest local) tick. Only
     the present tick may create cosmetic feedback that is *responsive*
     but possibly wrong, and only a newly agreed tick may create feedback
     for *certain* outcomes. Re-predicted ticks create none. Which
     feedback belongs where is policy, decided case by case:
     - Present: P1 and P2 shots (cosmetic bullet, flash and sound),
       predicted hit sparks, and pickup sounds.
     - Agreed: deaths and explosions, pickup removal, lives lost, wave
       announcements, match end and town changes.
   - **Shots.** Real bullets aren't drawn; they decide what happens. A
     cosmetic bullet created at the present tick shows where the shot
     probably goes and plays out on its own, even if the shot is later
     mispredicted. The present tick also records each shot shown by owner
     and fire tick. When an agreed real shot isn't in that record (for
     example, the first shot after P2 starts firing), the agreed moment
     creates a cosmetic bullet for it, starting where the shot would be
     now. Edge cases are to be refined as they appear.
   - **Checks.** (a) Predict with deliberately wrong inputs every tick
     through shells in flight, spawns, powerups and deaths, restore, and
     continue: the agreed `sim_trace` matches a run that never predicted.
     (Restoring into a fresh `SceneTree` was dropped: rollback restores the
     nodes that already exist, and a fresh tree would first need the nodes
     agreed ticks created.) (b) With prediction
     on, fixed-delay and jittered runs produce the same agreed-tick
     `sim_trace` as Slice 1's baseline; only agreed ticks are traced.
     (c) Friendly-collision fixture: P2 stopped across a narrow road
     drives clear as P1 arrives; a visible correction is expected, a
     mismatch on an agreed tick is not.
   - **Implemented:** `--predict` adds rollback prediction to the Town Sweep
     options. `town_sweep_coop` predicts with deliberately wrong inputs for
     both players for 1500 ticks under fixed delay and jitter, and requires
     the agreed ticks to match a run without prediction. Debug builds count
     predicted tree changes; the first run found one (an enemy's player
     removed itself on the tick after its body was destroyed). The trace
     check only covers sampled state: omitting the enemy bots' RNG or the
     banner timer from the checkpoint went undetected.
3. **Slice 3 — Replication, selective rollback and prediction rates (implemented):**
   See the [Town Sweep guide](games/town_sweep/README.md#selective-replication-and-prediction)
   for the command line, defaults, measurements and limitations.

   - **Two worlds:** Run the agreed server world and P1's client world in
     one process, each with its own physics space. The client predicts from
     received state and local history. Omitted updates must stay invisible
     to client simulation, collision queries and drawing.
   - **Independent choices:** The server selects updates to send within its
     byte budget. The client selects objects to predict and their simulation
     rates independently. A rarely updated object can still be predicted
     every tick.
   - **Rollback selection:** Start by rewinding only predicted objects
     updated by the latest packet. Omitted objects keep their predictions
     and advance at their assigned rates. For comparison, rewind every
     predicted object to its own last received state. Keep only the latest
     received state and tick per object, separate from its current prediction.
     Defer historical object checkpoints. Retain the inputs needed to replay
     from the stored tick. Compare with identical deliveries and step rates.
     Check what happens when a correction changes an earlier interaction
     with an object that received no update.
   - **Replication:** Replicate a logical gameplay object even when a tree
     of nodes implements it. Give the object one identity and lifetime across
     the two worlds. Its component nodes can contribute state without needing
     separate replication identities. The server tells the client when to
     create a counterpart, which object an update applies to and when to
     remove it. Skipping an update leaves the counterpart alive. Packet
     offsets locate data within a snapshot and can change between sends.
   - **Lifetimes:** The server assigns IDs, favouring small numbers. Guarantee
     delivery of creation and destruction and charge both to the byte budget.
     Leave packet loss and retransmission outside this slice. If IDs are
     reused, stale updates must never reach a replacement object.
   - **Lifetime check:** Two instances of one buggy scene share a packet.
     Under a 16-byte budget the survivor stays at its prior pose while a
     destruction and a replacement creation get through. IDs increase from
     one and are never recycled within a session.
   - Use the four prediction policies to improve the shared physics layer.
     Let an unstepped body remain a collision obstacle without losing its
     velocity. Let selected bodies advance with a different timestep. Keep
     the agreed clock fixed. Town Sweep chooses priorities and update rates.
   - **Scheduling experiment:** Predict the half-rate group first using
     two ticks per step. Then hold it still while advancing the full-rate
     group. Each group can collide with the other. Revisit interleaving if
     contact timing matters. Classify distance from received positions.
   - **Body state:** Allow a simple implementation with position and velocity
     on nodes for now. Keep the physics API usable if physics later owns its
     own state and copies completed step results back to nodes.
   - **Physics rollback:** Give `PhysicsSpace2D` explicit save and restore
     operations at step boundaries. Restore the same future behaviour,
     including contact order and overlap history, without emitting events
     during restore. Coordinate with the existing node checkpoint so each
     piece of state has one owner. Keep internal physics data out of the
     virtual packet's per-object budget.
   - **Game corrections:** Provide physics calls to apply body updates
     between steps. Let physics maintain its dependent state when the game
     changes a pose or velocity. A correction supplies new information.
     Restoring a checkpoint recovers the old information exactly.
   - **Design reference:** Erin Catto's Box2D v3.2.0
     [world snapshots](https://github.com/erincatto/box2d/blob/v3.2.0/src/snapshot.c),
     [body setters](https://github.com/erincatto/box2d/blob/v3.2.0/src/body.c#L730)
     and [rollback tests](https://github.com/erincatto/box2d/blob/v3.2.0/test/test_snapshot.c).
     Keep our own C++ implementation and selective stepping policies.
   - **Attribution:** Credit design inspiration in the
     [README](README.md#engine-design-references). If we copy or adapt Box2D
     code or tests, identify the upstream file and revision beside the
     adapted code, describe our changes, and include the upstream
     [MIT license and copyright notice](https://github.com/erincatto/box2d/blob/v3.2.0/LICENSE)
     with the source and distributions that contain it.
   - **First physics design:** The space saves gravity, registration
     order and overlap history. Nodes save motion, flags and slide contacts.
     A correction clears stale slide contacts and a batch ends with silent
     overlap refresh. Group steps generate normal overlap events at step
     boundaries. Reduced-rate bodies can miss crossings between steps.
     The two-world client leaves shared item collection to the server.
   - **Checks:** Restore and replay motion into a held wall, verify contact
     identity, change the held body back to moving, correct silently inside
     an area and check a later re-entry. Compare agreed simulation samples
     for all four policies and both rollback selections.
   - Use selective resimulation to prototype how a server could prioritize
     world updates for one client under a bandwidth budget. Approximate each
     update's send size by summing the saved sizes of the selected objects.
     Keep the experiment in one process and all agreed ticks full-fidelity.
   - Limit simulated delivery as well as prediction. A virtual packet lists
     the offsets of selected state updates in one agreed snapshot. Charge
     the budget for the saved bytes those offsets reference. The client
     retains its last received state for omitted objects. An offset is
     meaningful only within its source snapshot.
   - Compare four prediction policies on the same inputs:
     - **Full:** predict all replicated vehicles at full rate.
     - **P1 only:** predict the local tank and leave P2 and enemies unstepped.
     - **Distance:** predict both players and nearby enemies.
     - **Reduced rate:** predict both players and nearby enemies at full rate
       and distant enemies at half rate. Halving simulation frequency alone
       saves no send bytes.
   - **Transmission priority:** Make send frequency and byte budget
     configurable. Use distance from P1 and time since the last transmission.
     Accumulate priority for objects that miss updates to prevent starvation.
   - **Serialization:** Distinguish creation, update and rollback. Creation
     identifies what to instantiate and can carry or be followed by the
     first ordinary update. Updates aim to minimize transmitted bytes.
     Rollback prioritizes fast local save and restore with sufficient state
     to resume simulation. Checkpoint size also affects cache efficiency.
     Use separate calls for writing and applying updates and for saving
     and restoring local checkpoints. Share helpers where the fields and
     encoding follow the same rules. Each format can evolve independently.
   - **Player updates:** Use the same `Player` and vehicle behaviour for
     human and AI participants. Include the latest controls in player
     updates. Town Sweep's wingman is an AI-controlled teammate. For AI
     players on either team, also serialize the current movement goal and
     the selected target's replication ID when present. Keep the update
     format independent of the prediction policy.
   - **Prediction:** Replay known local inputs. For a remote human, repeat
     the last received inputs without inferring intent. Keep repeating
     inputs available as a baseline for AI players too.
   - **AI prediction:** Use existing navigation and steering to follow the
     last received movement goal. Replan a blocked route to the same goal
     and stop moving on arrival. Track the selected target while available.
     The server alone chooses new goals and targets. Compare with repeating
     the last inputs using the same updates.
   - **Initial choices to evaluate:** Hold turret aim and withhold fire
     while a target is unavailable. Match authored players by slot, send
     a scene path for a spawned unit, and send pose, motion, headings,
     health, visibility, cooldown, active boosts and player protection.
     Rebuild steering from intent. Reliable lifecycle changes, town status
     and confirmed shots can borrow future credit. Very small budgets can
     starve ordinary updates when reliable traffic consumes all credit.
   - In the narrow-road test a held teammate briefly blocks P1. The
     client catches up after correction and agreed samples stay identical.
     Defer quantitative prediction-quality comparisons until we can account
     for how often P2 changes course during the unknown input window.
   - **Evidence and limits:** The command-tape test compares agreed
     `sim_trace` samples to a run without prediction. All four policies
     and both rewind selections matched for 1,500 agreed ticks. This checks
     the sampled state. It cannot establish how accurate the predictions
     look. Headless runs report peak checkpoint bytes and worst observed
     rollback time per local tick for comparing longer delays.
   - **Backtracking:** Follow the [replay walkthrough](#local-replay-and-trace-validation).
     Trace calls should observe existing values without changing inputs,
     timing calls or simulation state. A changed trace layout requires a
     new reference trace. If the recording can no longer drive the required
     reproduction, capture a new reproduction and treat it as a new base.
   - **Open:** Should the original trace also serve as a regression check?
     How would we verify the original observations after adding trace calls?
     Co-op tests currently keep both players' per-tick commands in memory
     for one test invocation.

### Questions and learnings for a possible article

Slice 3 is sufficient for the multiplayer article. Show how to vary what
the server sends, what the client predicts, and what it rewinds independently.
Use Town Sweep to illustrate how to compare those choices on the same inputs.
Keep conclusions about visible differences specific to the game and the
conditions tested. The article can leave the choice of policy open.

- Which hidden-state bugs broke `save_state` / `load_state` first (`Area2D`
  overlap sets, `BotController` `PathFollower` / RNG / penalties, `WeaponMount`
  or wave timers, deferred `queue_free`, input edge state).
- Concrete prediction-pollution and off-by-one input-replay bugs caught by the
  3-schedule `sim_trace` invariant.
- Which irreversible side effects repeated or broke game flow during speculative
  ticks (`Audio::play`, `Match` end, scene reloads).
- Measured checkpoint sizes (bytes) and worst-case rollback frame times (µs)
  across full, distant-skip, and half-rate prediction, plus any coupling leaks
  caught by `sim_trace` when predicted objects interacted with unsaved state.
- Clean 5–15 line distilled snippets and short `sim_trace` mismatch excerpts.

## Time to Spare

[Time to Spare](games/time_to_spare/README.md) is a top-down rally game.
Slice 1 is in place: eight playable stages across two rounds (`Tarmac`,
`Gravel`, `Mud`, `Ice` in Round 1, plus ~2× longer hairpin/S-section variants in
Round 2) in `time_to_spare.scene`, a 4×4 `(TerrainMaterial, TyreKind)` handling
matrix (`Street`, `Gravel`, `Mud`, `Spiked`), localized surface patch overrides,
surface-derived tyre tracks/spray, following camera with lead/shake, non-blocking
top toast banners, and a 32-heading rally car sprite sheet exported from
`video-toolkit`. Live tyre (`T` / L bumper) and stage (`N` / North button)
cycling are available in opt-in practice scenes only.

**Slice 2 is in place:** Stage 1 → 8 progression, Time Bank, Service Park tyre
and engine purchases, checkpoints about 1,500 units apart that each add 2.0 s,
and 3 retries per run that preserve bank and gear; `TIME UP` with none left is
a DNF. The local Top 10 is shown after a finish or DNF and ranks finishes by
net banked time after purchases, then DNFs by stage reached (see
[docs/LEADERBOARDS.md](docs/LEADERBOARDS.md)). Prices, par timers, the
checkpoint boost and the retry count need a hand playtest; the 25 checkpoints
add up to 50 s over a run, so pars may need trimming.

The First Playable roadmap continues with:
- **Slice 3:** Race pacing (`3 - 2 - 1 - GO!`, upcoming-corner pace notes) and
  rally audio exported from `video-toolkit/lib/time-to-spare/audio.ts`.
- **Slice 4:** Title screen, economy/timer balance pass, and `handheld-arm64`
  (SDL2) verification.

Keep rally rules, stage progression, and terrain-material handling in
`games/time_to_spare/` until a concrete second consumer justifies extracting a
shared terrain interface. The local board remains independent of the
online reporting path.

## Wheels Up 2D — proposed first playable

One solo, replayable escape from Port Calloway to Halberd Field and back
**over** the city. Start on foot across the intersection from the Bruiser.
Steal it to start the chase.
Drive six blocks east, one north and then east again toward the gate.
The city cruiser stops outside; the base alarm and an MP jeep take over.
Stop on the apron, get out, run to the Strix, board, taxi and take off.
Finish by climbing and banking back over a marked landmark in town. The
chase sets up the flight; liftoff isn't the finish.

The [2D previs](docs/PLE-SCOPING.md#games-and-candidate-games) suggests
several cues worth keeping: a break in the pursuit at the gate, an open
canopy and a `GET IN` prompt at the cockpit, a marked taxi line, a
spooling burner, and a shadow that drops away on climb-out. Use its
avenue → turns → gate → apron → taxiway → runway → bank layout as a
reference. The escape map scales its blocks, apron and runway to the
Bruiser’s length. In play the alarm responds to breaking the barrier, the jeep follows the active body, and
liftoff comes from lining up and reaching speed on the runway, not from
an elapsed timer. Try automatic liftoff first; add a separate pull-up
control only if it gives the player a meaningful choice.

**First playable is in place:** `pl run wheels_up` opens the
[escape run](games/wheels_up/README.md) with three cruisers and one MP jeep.
Any street can lead to the gate. City police use a road graph built from
the town grid. The trail, cross and block profiles act on delayed
observations and commit to a destination. Crossing and blocking drivers
signal before moving. The shared planner handles paths. Chase timing
and choosing an interception point stay in Wheels Up, as described in
[Bot goals and movement orders](docs/PLE-DOMAIN.md#bot-goals-and-movement-orders).
The MP jeep follows the active body inside the gate. A recoverable capture meter, base warning and
clear-of-pursuit cue mark the transitions. `pl run wheels_up_flight`
keeps the standalone apron-to-overflight test without pursuers.
Wheels Up uses separate tracks for the score, motor, siren and base
alarm. They change on game events, with 180 ms music fades and 90 ms
effect fades. Brief impacts and footsteps use the one-shot pool.
The opening teaches steering and boarding without a timer. Show the same
`GET IN` prompt above the car and the cockpit. The theft starts pursuit.
The gate alarm starts a three-second dispatch delay once per run. The MP
jeep drives from its post toward the current target, so the player's route
and parking choice determine contact time. Keep capture durations in the
escape scene. Allow 1.6 seconds in the car, 4 on foot and 5 in the jet.
Clear the meter on the first exit inside the base and on jet boarding to
give the player time to use the new controls. Preserve the filled fraction
on repeat door use during continuous contact.
The driver uses car-relative steering and can pivot in place at 300
degrees per second. Forward and reverse follow the driver’s heading.
Held movement at boarding keeps the jet parked with a release prompt.
Fixed-tick tests complete the chase and check its boundaries.
Playtest guidance, pursuit speeds and capture
margin by hand before adding more traffic or routes.

### Slices

1. **Prove the flight first.** Spawn in the Strix on the apron in a test
   scene. Build a marked taxiway and runway with scene geometry; implement
   taxi, takeoff roll, climb and a steerable bank back over a landmark.
   Use a distinct clearance threshold so low flight still meets ground
   obstacles and enough height clears them. Start with velocity lead on
   the existing following camera. It has no zoom: test the 720×480 view
   at flight speed and add a small, presentation-only zoom only if lead
   doesn't give enough lookahead and sense of height. Keep the jet image,
   shadow and burner separate; their visual scale and offsets don't affect
   collision. Reset quickly when testing a missed approach or failed roll.
2. **Connect foot → car → foot → jet.** Add the city blocks, gate and compact
   apron, with one full run in `games/wheels_up/scenes/wheels_up.scene`.
   Use Time to Spare as the handling reference for steering, braking and
   drift, without coupling to rally stages, tyres or combat. Use one
   interact action for exit and entry: allow a slow/stopped car exit only
   where there is room, and board near the jet's cockpit. Keep one player
   identity and switch input and camera target together on the fixed tick;
   a refused handoff leaves the current body in control. Use `GET OUT` /
   `GET IN` prompts and a visible taxi/flight objective. Make the complete
   run and one-action retry reachable on keyboard and gamepad.
3. **Put the pressure back in.** Add one road-following cruiser and one MP
   jeep. Use the existing road graph if it suits the route; the gate is
   game policy, not an engine rule. Trigger the base response on crossing
   and make the jeep pursue the current ground body. Try a short, visible
   capture grace period when a pursuer closes on a stopped or slow player;
   don't end the run for a single bump. Give the player room to recover
   from a poor approach. Once this works, try one traffic car or a second
   route only if the drive needs another decision. Three choreographed
   jeeps, a forced runway block, a fuel-truck explosion, wanted tiers, and
   a harbour district are not required for the first playable.

### Assets and verification

- Use the right-facing jet and shadow poses from the 48 px car format
  and rotate them continuously with the burner. The compact strip keeps
  texture dimensions small and preserves smooth steering at 720×480.
  Keep the existing ground length and altitude scaling independent of
  the collision shape. Check texture loading on the handheld before
  claiming device support. Use the 40 px car format for the Bruiser,
  cruiser, MP jeep and driver. Keep all 32 headings for the baked
  shadows and rotate the remaining angle for continuous steering.
  Record source, checksum, layout and license
  alongside imported sheets. Use the existing city block sprites and
  draw streets, concrete and runway markings from scene geometry.
- Keep capture, handoff, flight tuning and mission policy game-owned;
  reconsider shared kit interfaces after a second concrete use. Exercise
  blocked exit, valid boarding, no stale input after handoff, low-speed
  and off-runway takeoff rejection, obstacle clearance, gate pursuit
  boundaries, finish and retry in fixed-tick tests. Use screenshots for
  legibility and a hand playtest for handling and timing. A first-time
  player should be able to find the jet, take off, and steer back over
  town without coaching. The first slice is the flight test, not a
  commitment to change the existing project's work order.

## Next

- Time to Spare: hand playtest the eight-stage run, including whether the
  Stage 1 surplus makes the first Service Park choices work, whether 3 retries
  are fair after a poor tyre setup, and whether the checkpoint boosts need
  shorter pars. Then build Slice 3. A signed-in finish has posted to the
  development service; a DNF there is untested.

1. Play the waves by hand and tune them (wave contents, delays and gaps
   are in `games/town_sweep/scenes/towns/`; unit settings are in
   its `units/` subdirectory).
   Then: bonus star / dropped powerups from waves, a tile map, camera
   smoothing, or the first netcode experiment.
2. **Local replay and trace validation:** keep the Slice 3 walkthrough
   as a reference. See the [replay feature backlog](#replay-feature-backlog)
   for the proposed Wheels Up playtest workflow.
3. **Co-op Town Sweep rollback and selective prediction:** Slices 1–3
   are ready for writing. Further playtests of narrow-road corrections,
   P2 jitter and reduced-rate contacts are optional follow-ups.
   See [Co-op Town Sweep rollback and selective prediction](#co-op-town-sweep-rollback-and-selective-prediction).
3. Handheld build: the `handheld-arm64` preset builds the SDL2 platform
   in WSL (Ubuntu 24.04) and `scripts/package_port.sh` packages it; not
   yet run on the device. On the RG34XXSP: the first line of
   `pocket_lab.log` (SDL version, Mali video driver, accelerated
   renderer), the glibc version (the build needs 2.38), the 720×480
   screen, and the gamepad mapping.
4. Web build (deferred: the native build already gets the pen): install
   Emscripten (emsdk), add a `web` preset using Emscripten's SDL3 port,
   and adapt the main loop for the browser.
