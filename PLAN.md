# Pocket Lab plan

Start here for product direction, project-wide decisions and the order
of work. Read the relevant plan before changing a game or shared feature.
Keep each decision or open question in the plan for the code it affects.
Link to that plan from other areas. Each README describes what works today.

| Plan | Scope |
| --- | --- |
| [Engine](src/engine/PLAN.md) | Scene tree, physics, rendering, input, audio, platforms and replay |
| [Kit](src/features/PLAN.md) | Shared gameplay, feature selection, vehicle combat, navigation and multiplayer sessions |
| [Town Sweep](games/town_sweep/PLAN.md) | Towns, waves, powerups, co-op and prediction experiments |
| [Time to Spare](games/time_to_spare/PLAN.md) | Rally pacing, Service Park, scoring and four-player racing |
| [Wheels Up 2D](games/wheels_up/PLAN.md) | Pursuit, vehicle handoffs, flight and escape playtests |
| [Boy Band Brawl](games/afterparty/PLAN.md) | Offline 3v3 foam tag, persona builder and contextual feed |

## Next

- [Time to Spare](games/time_to_spare/PLAN.md#next) needs an eight-stage
  balance playtest before the next pacing and audio work. The
  [multiplayer proposal](games/time_to_spare/PLAN.md#multiplayer)
  starts with [shared sessions](src/features/PLAN.md#multiplayer-sessions)
  extracted from Town Sweep.
- [Town Sweep](games/town_sweep/PLAN.md#next) needs wave tuning. The
  [co-op experiments](games/town_sweep/PLAN.md#co-op-town-sweep-rollback-and-selective-prediction)
  are ready for writing.
- Use the [replay backlog](src/engine/PLAN.md#replay-feature-backlog) for
  the proposed [Wheels Up playtest workflow](games/wheels_up/PLAN.md#assets-and-verification).
- [Handheld verification](src/engine/PLAN.md#platform-work) remains open.
- The [web build](src/engine/PLAN.md#web-build) is playable on
  [GitHub Pages](https://bzdrone.github.io/pocket-lab/). On a page served
  locally, a browser can also join a room on the same network and sign in as
  a guest. Next is a page on the author's site, without sign-in for now, then
  saves and control checks.

## Product line direction

Pocket Lab is a software product line for real-time 2D games. The engine
and shared gameplay kit form the platform. Each game selects the features
it needs and sets their parameters. Extract shared behaviour when a game
needs it, one feature at a time.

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

### Working design principles

Use [Design principles](docs/DESIGN-PRINCIPLES.md) to review system
proposals and implementation trade-offs. Record design decisions in the relevant plan and
link to the supporting analysis in `docs/`.

### Platform and applications

**Layers (target):** engine, kit, and game. See the
[PLE terminology mapping](docs/PLE-DOMAIN.md#terms).

- `src/engine/`: the core; knows no game.
- `src/features/`: the kit, whose shared game features each have tests and a
  declared list of parameters (name, type, default, range).
- `games/<name>/`: a game with a manifest naming its features and
  game-wide settings, plus its scenes, units, assets and a little glue.

See the [kit plan](src/features/PLAN.md#feature-selection) for game
configuration, validation and the steps for sharing features.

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
  | Web (Emscripten) | Browsers, including ChromeOS Chrome | Playing without an install; pen and touch play |
  | ARM Linux (PortMaster) | RG34XXSP | Handheld play, real LAN tests |

- **Plain C++.** One modern standard (C++20), simple classes and virtual
  functions, no heavy templates or reflection, no exceptions or RTTI.
- **Build system: CMake with Ninja and presets** (decided 2026-11-30).
  Native presets, the handheld preset (`handheld-arm64`, ARM64
  cross-compile) and the web preset (`web`, Emscripten) exist. Debug
  builds use AddressSanitizer and UBSan.
  Use one shared `pocket_lab` build per platform and configuration for
  everyday play, screenshots and headless runs. Select games by scene,
  not by creating per-game builds. Keep focused CTest targets in the
  same build tree.
- **Tests without a framework:** plain `CHECK` macros in `tests/`, run by
  CTest, plus a headless run of the game.
- **Not TypeScript** (the arcade projects cover that).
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
  [docs/LEADERBOARDS.md](docs/LEADERBOARDS.md)).
  The [Time to Spare plan](games/time_to_spare/PLAN.md#solo-score-reporting)
  records the solo scoring rules and reporting checks.
- **Optional online sign-in (decided 2026-12-11, handheld HTTPS 2026-12-19):**
  login is optional and every game plays the same signed out; games read the
  one shared account (`SceneTree::online`) so scoreboards can differ when
  signed in. Windows uses static libcurl (Schannel); the handheld build
  (`handheld-arm64`) uses static libcurl with static mbedTLS 3.6.8 (LTS) and
  the device's system CA bundle. Handheld sign-in can still be prepared on a
  computer and copied so the slower CPU doesn't have to solve the sign-up
  puzzle. See [docs/ONLINE.md](docs/ONLINE.md), the online domain analysis.

## Open

- **Online follow-ups:** cross-device save sync, browsing the online board,
  player/device identity changes, and replay verification are open. See
  [docs/ONLINE.md](docs/ONLINE.md#open-questions).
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
