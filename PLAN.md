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
- **Plain C++.** One modern standard (C++20), simple classes and virtual
  functions, no heavy templates or reflection, no exceptions or RTTI.
- **Build system: CMake with Ninja and presets** (decided 2026-11-30).
  Native presets exist; web (Emscripten) and handheld (ARM cross-compile)
  presets come with SDL3. Debug builds use AddressSanitizer and UBSan.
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
- **Not lockstep.** The networking focus is client-server prediction and
  the debugging features described in the netcode writing project.
- **Both views from one core** (decided 2026-11-30): the engine supports
  side-on (platformer, side-scroller) and top-down games alike. See
  "Games to explore" below.
- **No deterministic simulation for now** (decided 2026-11-30). Build
  the game layer first; determinism, snapshots, traces and replay come
  later with the netcode work.

## Open

- **SDL3 source per target:** Emscripten's port for the web and SDL3 built
  from source for native and handheld, or one pinned source everywhere.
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
- **Networking transport:** browsers have no raw UDP, so real play
  between devices needs WebSockets or WebRTC; a simulated in-process link
  needs neither.
- **Art:** code-rendered, hand-drawn, or mixed.
- **Public or private:** private for now.
- **Product line short name** for the 2D combined-arms domain. Ideas so
  far: Sandtable, Muster, Theatre, Kriegsspiel; avoid names echoing
  existing titles (Battle-, -front, -field, -zone).
- **Game manifest format** (product line direction): a `[game]` section in
  `.scene` syntax, or a separate file.
- **Choosing the game:** one executable per game (each its own handheld
  port, with `pocket_lab` kept as the lab that registers everything), or
  one executable choosing the game at runtime.

## To check (from memory, not yet verified)

- RG34XXSP hardware: Allwinner H700, Mali-G31 (OpenGL ES), 720×480
  screen; firmwares (stock, muOS, Knulli) and PortMaster support.
- SDL3 on the handheld (bundled with the port, KMSDRM backend).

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

From the game-style videos in video-toolkit's `videos/`. These are
directions, not commitments; each would be its own original game, not a
copy of the video or of the game that inspired it.

| Video | View | What it needs from the engine |
|---|---|---|
| Leaf Leap | Side-on platformer, following camera | Gravity and jumping, one-way roof platforms, a patrolling hazard, pickups, lives |
| Battle victory (inspired by Rescue Raiders) | Side-scrolling battlefield, following camera | Ground units under gravity and a flying gunship without it, two bases, many units and projectiles, lane AI |
| Town sweep (inspired by Crossfire) | Top-down, fixed camera | A tile grid of roads, vehicles following a road graph, waves, items |
| Command Seat (inspired by Battlezone) | Top-down, following camera | Rotating vehicles and turrets, point-and-select orders (suits pen and touch), pathfinding, radar, fog of war, harvesting and building |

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
`topdown` (town grid, rotating tank driven by keys or pointer, fixed
camera) and `input` (the SDL3 spike's pen and touch readout). All are
original placeholders. Each runs headless in CTest; engine tests cover
shape overlaps, landing, wall sliding, one-way platforms, floating mode,
layers, area signals, camera limits, canvas layers and local drawing.

**Played by hand (2026-11-30):** the `side` and `topdown` scenes both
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
  `Hud`, `Runner`,
  `Patroller`, `Backdrop`, `Tank`, `Streets`, `PenTrail`,
  `InputReadout`.
- **Game rules are feature nodes** (split 2026-12-01, product line
  step 1): `Match` (playing, won or lost; the banner; restart; its
  `win_text` and `lose_text` are properties), `Score`, `Lives` and
  `PlayerHealth`, plus `Waves`. Each joins its own group and is found
  with `find_match()` and the like (no pointers passed around); a scene
  has the features it contains, and the HUD and the headless summary
  show only those.
  `Level` roots can set the scene's gravity.
- **Not yet:** signal connections in the file (scripts connect in
  `_ready`), nested scene instances, sub-resources, saving scenes.
- **Checked:** the headless runs of `side` and `topdown` end at exactly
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
- **Open:** video-toolkit's license section doesn't yet say how its
  rendered still sheets are licensed (its code is MIT, its videos CC BY
  4.0). Fine for this private project; settle it before anything public
  uses the sheets.

**Enemies** (2026-11-30): two enemy tanks (sheet rows 2–3) and two
buggies (rows 4–5) in `topdown`. `Vehicle` holds what the player's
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
- **Unit scenes:** `scenes/units/enemy_tank.scene` and `buggy.scene`.
  The four fixed enemies became four waves of 2–4 units entering from
  the left, right and top roads.
- **`Waves` / `Wave` / `Spawn`** (scene-file types): a wave starts once
  the previous one is cleared (the `enemies` group is empty) plus
  `gap`; each `Spawn` shows a blinking marker, then instances its unit
  scene at its position and heading after its `delay`. The HUD shows
  "WAVE n/m" and a banner as each starts.
- **Win and lose:** `Match` has a phase. Clearing the last wave wins
  ("TOWN CLEAR", set by the top-down scene); losing the last life loses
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

**Domain: 2D combined-arms games** (decided 2026-12-01). Teams of units
(soldiers or characters, vehicles, aircraft) fight over terrain with
roads and buildings, with scores and a win condition; seen top-down or
side-on. Town Sweep, Command Seat and Battle victory belong to it; Leaf
Leap may use the engine without being part of the family. The user has
worked on games at the centre of this genre, so the commonality analysis
comes from them (a brain dump is planned); the model below is a first
draft until then. A short name for the product line is open.

**Layers (target):**

- `src/engine/`: the core; knows no game.
- `src/features/`: shared game features, each with its own tests and a
  declared list of parameters (name, type, default, range).
- `games/<name>/`: an application: a manifest naming its features and
  game-wide settings, plus its scenes, units, assets and a little glue.

**Feature model (first draft):**

```
Game
├── View (alternative):          SideOn | TopDown
├── Camera (alternative):        Fixed | Follow
├── Platform (build time):       Native | Web | Handheld
├── Input (or):                  Keyboard | Gamepad | Touch | Pen
├── Control (alternative):       DirectDrive | PointSelect (orders)
├── World
│   ├── Terrain (shared):        tile types (passable, move cost, look)
│   ├── Roads (shared):          road layer + road graph
│   ├── Navigation (shared):     A* over tile costs, roads cheapest
│   ├── Elevation (optional):    heightmap: slopes, line of sight
│   └── FogOfWar (optional)
├── Teams (shared):              every unit and building has a team;
│                                damage, targeting and colours follow it
├── Units:                       kind: Soldier | Vehicle | Aircraft;
│   │                            Turrets, Combat (health, bullets)
│   └── AI (alternative):        RoamRoads | MoveToOrders
├── Buildings (optional):        static; Destructible | Capturable |
│                                ProducesUnits (optional, or)
├── Rules (optional, or):        Score (per team) | Lives | Health |
│                                Waves | Economy
├── WinCondition (alternative):  WavesCleared | BaseDestroyed |
│                                ScoreReached | TimeLimit | Survive
└── UI:                          Hud | Banner | Radar (optional)
Constraints: Handheld ⇒ Gamepad; PointSelect ⇒ Pointer ∨ VirtualCursor;
             Waves ⇒ WavesCleared; Hud needs ≥1 Rules feature;
             cross-device replay ⇒ fixed-point real_t
```

**The two games:** both are top-down, with terrain crossed by roads; the
town is flat terrain where everything off-road is impassable.

| | Town Sweep | Command Seat |
|---|---|---|
| Camera | Fixed | Follow |
| Control | DirectDrive | PointSelect |
| Terrain | flat: road, building, plaza | road, grass, rough, water…; Elevation on |
| AI | RoamRoads | MoveToOrders via Navigation |
| Rules | Score, Lives, Health, Waves | Economy (harvest, build), bases |
| Win | WavesCleared | BaseDestroyed |
| Extra | — | FogOfWar, Radar |

**Commonality analysis** (first pass, from the current code). Adding
Command Seat gives two applications, enough to draw the line between
domain and application. Anything in two minds stays in its own game
until a second game needs it.

| Domain (both games) | Town Sweep only | Command Seat only |
|---|---|---|
| `Vehicle` (heading, sprite columns, drives the way it faces) | `Waves` / `Wave` / `Spawn` timing | Point-and-select orders |
| Turrets, `Bullet`, `Explosion`, health, damage | Road-roaming AI | Follow camera with limits |
| Teams | Fixed camera setup | Navigation on and off roads |
| Terrain with a road layer | "TOWN CLEAR" rules and banner | Radar, fog of war, economy (later) |
| Instancing unit scenes, score, win conditions | | |

Undecided: navigation (Town Sweep could roam with it) and spawning
(Command Seat's factories produce units, close to `Spawn`).

**Steps, one at a time** (each keeps the headless tests passing; pinned
results may move only with a reason):

1. **Done (2026-12-01):** `GameState` split into `Match`, `Score`,
   `Lives` and `PlayerHealth` (see "Scene files"). The headless results
   of all five runs are unchanged; screenshots show the HUD as before.
2. Teams: replace the fixed player and enemy collision layers with team
   membership (damage and targeting by team). Town Sweep is two teams and
   should play the same.
3. Split domain from application: `games/town_sweep/` (the top-down
   scene, its units and a manifest; register only the types its
   features need, so the loader rejects anything else) and
   `src/features/` (only what the table calls shared: vehicles, turrets,
   combat, teams). Town Sweep plays the same; the headless tests show it.
4. Command Seat, first slice, kept small so it tests the split rather
   than building a strategy game: a following camera, a few of the
   player's tanks, select one and point to move (pen, touch or mouse)
   along roads, an enemy group using the shared combat, and a win by
   destroying an enemy building. Built only from shared features plus
   its own; any feature it has to fork or work around shows a boundary
   in the wrong place. This step brings terrain, roads and navigation
   into the domain.
5. Terrain and roads for both games: Town Sweep's `Streets` and `Block`
   grid become terrain tiles and a road layer, and its road-roaming
   moves onto the road graph. Town Sweep should play the same.
6. Give feature types a declared parameter list, used for validation and
   docs.

Open questions for this direction are listed under "Open" above.

## Next

1. Play the waves by hand and tune them (wave contents, delays and gaps
   are in `scenes/topdown.scene`; unit settings in `scenes/units/`).
   Then: items from the sheet, a tile map, camera smoothing, or the
   first netcode experiment.
2. Handheld build (waiting until the user is home with the device): an
   ARM cross-compile preset, and SDL3 on the RG34XXSP (KMSDRM), checked
   against the facts above.
3. Web build (deferred: the native build already gets the pen): install
   Emscripten (emsdk), add a `web` preset using Emscripten's SDL3 port,
   and adapt the main loop for the browser.
