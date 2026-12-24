# Engine plan

[Project plan](../../PLAN.md) / [Kit plan](../features/PLAN.md)

The engine supplies game-independent services. Device access stays behind
`Platform`. For upcoming work see [open questions](#open),
[platform work](#platform-work) and the [replay backlog](#replay-feature-backlog).

## Settled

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
- **Design size 720×480** (decided 2026-11-30), the RG34XXSP's native
  screen (still to confirm on the device). One game pixel is one screen
  pixel there; the Chromebook window is letterboxed. The earlier
  360×240 suited hand-drawn pixel art, but the art will be smooth,
  code-rendered sprites from video-toolkit. The scenes were rescaled 2×
  (the side scene doubles gravity to keep the jump timing the user
  approved). `SceneTree::viewport_size` holds the size, so another
  device can differ. Debug text is drawn at 2× to stay readable.
- **Not lockstep.** The networking focus is client-server prediction, as
  framed in the author's article [The Shared Simulation](https://battlestuffsgv.net/shared-simulation.html),
  and the debugging features explored for possible future articles.
- **Both views from one core** (decided 2026-11-30): the engine supports
  side-on (platformer, side-scroller) and top-down games alike. See
  [games to explore](../../PLAN.md#games-to-explore).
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

## Open

- **SDL3 source per target:** Emscripten's port for the web and SDL3 built
  from source for native, or one pinned source everywhere. The
  [web build](#web-build) uses the pinned source, and it works so far.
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
  outstanding handlers when the scene exits. C++20 coroutines ran without
  exceptions or RTTI with GCC 16.2 (Windows), GCC 13.3 (Linux) and
  Emscripten 7.0.5; the handheld's compiler builds them, not yet run there
  (2026-12-23). They could also carry the web build's online requests,
  which can't block a thread.
- **Networking transport:** browsers have no raw TCP or UDP. WebSockets
  beside the TCP connection are the proposed way for browsers to
  [join rooms](#joining-rooms-from-a-browser).

### Render interpolation

`SceneTree::advance(elapsed)` already runs a fixed-timestep accumulator and
exposes `get_physics_interpolation_fraction()`, while nodes draw at their
latest simulation transform. A node type can override
`Node2D::get_draw_transform()` to be drawn elsewhere, as Town Sweep's
smoothed vehicles do. See
[Town Sweep's smoothing and interpolation slices](../../games/town_sweep/PLAN.md#visual-smoothing-snapshot-interpolation-and-render-interpolation)
for how they combine this with rollback without touching `StateBuffer` or
`sim_trace`. Moving it into the engine for every game is still open.

## Platform work

1. Handheld build: the `handheld-arm64` preset builds the SDL2 platform
   in WSL (Ubuntu 24.04) and `scripts/package_port.sh` packages it; not
   yet run on the device. On the RG34XXSP: the first line of
   `pocket_lab.log` (SDL version, Mali video driver, accelerated
   renderer), the glibc version (the build needs 2.38), the 720×480
   screen, and the gamepad mapping.
2. [Web build](#web-build): playable on GitHub Pages.

### To check (from memory, not yet verified)

- RG34XXSP hardware: Allwinner H700, Mali-G31 (OpenGL ES), 720×480
  screen; firmwares (stock, muOS, Knulli) and PortMaster support.
- On the device: that Knulli's SDL2 picks its Mali video driver and an
  accelerated renderer for our binary, and that the built-in controls
  have a gamepad mapping (Knulli patches SDL2's mapping code).

## Web build

The game compiled with Emscripten, played in a browser without an install.

### Steps

1. **Local build** (built 2026-12-23). The `web` preset, `pl build web` and
   `pl run web`, with Emscripten 7.0.5. Every game starts and draws 60
   frames a second in desktop Chrome. Sound hasn't been checked by ear.
2. **Playable on GitHub Pages** (published 2026-12-23). A workflow run by
   hand builds, checks and publishes the offline page. Pages has a soft
   limit of 100 GB a month.
3. **Rooms on the same network** (built 2026-12-23).
   [Joining over WebSockets](#joining-rooms-from-a-browser) from a link.
4. **Guest sign-in** (built 2026-12-23). [Sign-in](#sign-in), tested from a
   local page against the development service.
5. **The online page** on the author's site, first without sign-in. Sign-in
   there is on hold, and so are the server list, room links, score posting
   checks and Google sign-in. No published page offers sign-in: the Pages
   workflow checks this, and `pl package web` needs `--online` to add it.
6. **Saves and controls.** Keep records between visits, and check sound,
   touch, pen and a gamepad.

### What the game needs

- **Main loop:** the browser calls the game once per frame, through
  `run_frame()`. Session recording is left out; its loop blocks.
- **No threads:** browser threads need extra response headers from the
  page's host, which GitHub Pages can't set and the author's site could.
  The game doesn't need them: online requests run on the main thread, a
  piece at a time, and the frame watchdog stays off.
- **Saves:** load them from browser storage before the game starts, and
  write them back after each save.
- **Quit, sign-in and rooms:** `SceneTree::can_quit` and `has_servers` are
  off, so the menus hide them. `has_online` is on only if the page says so.
  A room link adds the room and match nodes, without needing an account.
- **Download size:** the menu needs about 3 MB, uncompressed. Town Sweep then
  downloads 2.7 MB, Afterparty 6.3 and Wheels Up 9.6, mostly WAV music.
  Compressing the music needs a decoder, so it is a later step.
- **Banks:** images and sounds are in files of their own, which change far
  less often than the program and scenes. A game's effects and images are one
  bank and its music another, so that it can start before the music is there.
- **Downloads must not change a recording.** The browser version makes no
  recordings yet, but the rules hold already:
  - While a game's bank downloads, no frame runs: no tick, and no reading of
    the clock or input. The scene then starts on the tick it would have
    started on with every file there. A recording sees one long frame.
  - Nothing tells the game whether a sound is there. A looping track starts
    when its file arrives, and a sound that plays once is skipped.
  - `menu_tests` plays the same frames with and without downloads and
    compares everything drawn.
  - A browser in a room can't stop like this, because the others would drop
    it. A page opened by a room link downloads every game's bank first. Rooms
    joined any other way will need the same.

### Hosting (proposed)

One build, played from two pages:

| Page | Where | What it offers |
|---|---|---|
| Offline | GitHub Pages | Every game, single player. No sign-in |
| Online | A dedicated subdomain of the author's site | The same games. Sign-in, score posting and rooms later |

- **Choosing the features:** the online page's `<html>` tag has `data-online`,
  and the page then starts the game with `--online`. Without it, the game
  hides `ONLINE` and makes no requests. It is not a separate build.
- **Game files:** each page serves its own copy. Loading them from GitHub
  Pages would cost the author's site less, but it would have to allow scripts
  from there, and an update to Pages could break the online page.
- **Saves and sign-in belong to a page's address.** The two pages have
  separate local records. Every project under one `github.io` name shares
  an address, so the offline page keeps only local records. Choose the
  online page's address before publishing it: moving later loses players'
  saves.
- **Versions:** `pl package web` puts a hash of each file's contents in its
  name, all but `index.html`. A returning player never mixes two versions
  and downloads only what changed.
- **What the page may load:** the online page's host sends the policy in
  `src/platform/web/content-security-policy.json`, so a script that got into
  the page couldn't send a sign-in elsewhere. It blocks scripts written into
  the page, which is why `page.js` is separate, and connections to rooms,
  which would need any address allowed.
- **Cost:** someone who plays every game downloads about 22 MB, more than from
  Pages if the host doesn't compress the banks. The site needs a spending
  cutoff before it opens.
- **Privacy:** the page links to the service's
  [privacy policy](https://login.battlestuffsgv.net/privacy) if it offers
  sign-in, and the `ONLINE` screen shows the address on every platform.

### Sign-in

The `ONLINE` screen and `OnlineAccount` are the same as in the native game.
Games learn only whether a player is signed in and their display name, as
[ON2](../../docs/ONLINE.md#required-behaviour) asks.

- **Requests:** each account job is a coroutine (`Task`, `src/engine/task.h`)
  that awaits its requests. With a blocking transport it runs on a worker
  thread. In a browser, `FetchTransport` starts a `fetch()` and the job goes
  on in `sync()` once the response is in.
- **Sign-up puzzle:** solved for about 6 ms of each frame, so the screen
  keeps drawing.
- **Credential:** kept in the browser's local storage, in the same text form
  as the native file. Any page at the same address can read it, so the
  online page has its address to itself. Good enough for test players only:
  before real players, the backend plans either tokens replaced on each use
  or a cookie the page's script can't read.
- **Two tabs** share one sign-in. Signing in takes up a guest that another
  tab has made, since a second one would replace it. Signing out in one tab
  isn't noticed by another until it is reloaded.
- **Service:** it accepts only listed page addresses: the online page's, and
  `http://localhost:8081` and `:8082` for testing.
- **Score posting** uses the same code and is covered by a unit test, but
  hasn't been tried in a browser. The outbox isn't kept after the page
  closes until saves are.
- **Google sign-in** needs Google's own button on the page, and is not built.

Checked 2026-12-23 in desktop Chrome: sign in, reload, check and delete
against the development service, and an unreachable or refusing service.
Other browsers are not tested.

### Joining rooms from a browser

A native host accepts browser and native players in the same room and on
the same port. See [how to join](../../docs/WEB.md#joining-a-room-from-a-browser).

- **Telling them apart:** a native message starts with a four-byte length
  of at most 64 KB. A WebSocket connection starts with `GET `, which is far
  too large as a length. The host holds what it sends until it knows.
- **Where it is:** `src/platform/net/websocket.*` has the handshake and
  framing, used by the TCP connection, so rooms and games see only a
  `Connection`. The browser's own is in `src/platform/web/`. Session
  recordings hold the socket's bytes, so browser players play back too.
- **Origin check:** any page a player visits can try to reach a room on
  their network. The host accepts pages on the player's own computer, pages
  served from the host's own numeric address, and those named with
  `--web-origin`. The published pages aren't on the list by default.
- **Guests:** `?join=ADDRESS` joins without an account, under a random ID
  and the name in the link. Rooms don't verify any player's identity,
  native or browser; that needs the game services backend.
- **Joining only:** a browser can't listen for connections, so it can't host.
- **Hidden tabs:** browsers stop drawing a hidden tab, which stops the game
  in it. The match goes on without that player, who catches up on return
  (checked with a five-second stop).

What a page can reach, tested from the published page in desktop Chrome 159:

| Room | From an `http://` page | From an HTTPS page |
|---|---|---|
| Same computer | Works | After the player allows it |
| Same network | Works | After the player allows it |
| Over the internet | Not tested | Blocked: needs `wss://` and a certificate |

Chrome warns that reaching a plain `ws://` room from an HTTPS page is
deprecated. Other browsers are not tested. Internet play from a browser
waits for [dedicated servers](../../docs/SERVER-BROWSER.md).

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
  SDL's 2D renderer (first at 360×240; now 720×480).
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

- **Engine:** `SceneTree::instantiate(path)` builds a fresh copy of a
  scene file (Godot's `load(path).instantiate()`; files read once and
  cached), `change_scene_now`, deferred `change_scene_to_file` and
  `reload_current_scene`, and `resolve_path` for `res://`. The tree holds
  the registry and `res_root`; `main` loads the first scene through it.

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

## Audio

- **Engine & platforms (`src/engine/audio.*`, SDL3 + SDL2):** `SceneTree::audio()`
  queues one-shot SFX (`Audio::play`) and dedicated music commands
  (`Audio::play_music`, `Audio::stop_music`), `HeadlessPlatform` clears them
  silently, and both `Sdl3Platform` (`SDL_AudioStream`) and `Sdl2Platform`
  (`SDL_OpenAudioDevice` callback) load, convert, cache, and mix 24 SFX voices
  plus four tracks with optional crossfades in `SoundMixer`. Track zero
  retains immediate music changes for existing callers.

## Local replay and trace validation

Keep the Slice 3 walkthrough as a reference.
See the [replay feature backlog](#replay-feature-backlog)
for the proposed Wheels Up playtest workflow.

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
  orthogonal per [design principles](../../docs/DESIGN-PRINCIPLES.md).

### Slices

1. **Slice 1 — SDL3 local record/replay (built):**
   - Wrap both clock reads and event polling at their SDL3 call sites.
     Record raw clock values and event outcomes,
     including empty polls. Replay substitutes those outcomes without
     calling the live sources, so input mapping and tick scheduling still
     run. The stream is ordered, with no per-call labels.
   - [Run it on Town Sweep](../../docs/PLAYTESTING.md#local-replay-experiment-sdl3) with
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
   - [Trace comparison](../../docs/PLAYTESTING.md#trace-comparison) in same-schedule local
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
Sessions record the answer of every outside source at the call that asked
(sockets, the address lookup, the account's finished requests, saves and
the clock; see `engine/recording.h`). Playback reads them back and never
reaches the device, so an online session plays back as it ran. Opening
Replays first leaves any room and settles requests. Old Town
and Wheels Up also support explicit recordings. See the [replay instructions](../../docs/PLAYTESTING.md#local-replay-experiment-sdl3).

#### 1. Capture a run without preparation

- [x] Record from the initial menu or built-in game scene across game changes.
- [ ] Mark retries, scene changes and the end of each attempt within a visit.
- [x] Include keyboard and gamepad input, analog steering and triggers,
  device changes, timing and the initial state needed to replay the run.
  Include pointer input and outside answers. Exclude tokens, text and
  unbound key identities.
- [ ] Before recordings can be shared or uploaded, review the display
  names, player IDs and addresses they carry.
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
