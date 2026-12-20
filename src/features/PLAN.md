# Kit plan

[Project plan](../../PLAN.md) / [Engine plan](../engine/PLAN.md)

The kit supplies shared gameplay features. Games select and configure
them and own the rules that vary by title.

## Multiplayer sessions

[Time to Spare](../../games/time_to_spare/PLAN.md#multiplayer) needs four
drivers and a simultaneous start. [Town Sweep](../../games/town_sweep/PLAN.md)
needs two seats and mid-tour catch-up. Share the connection and timing
code while keeping the simulation in each game.

The shared session is in place in
[`features/multiplayer.h`](multiplayer.h) (`pocket_multiplayer`, depending
only on `pocket_engine`), and Town Sweep's
[`TownNetSession`](../../games/town_sweep/town_net.cpp) runs on it.

- **Engine.** Rooms, membership and transport stay in `ServerSession`.
  Today a host alone launches solo (see the open question below).
- **Kit session.** `SlotTable` maps member IDs to stable slots within each
  game's limit: a returning member gets its old slot back while it is
  free, and a duplicate or full join never evicts anyone. `MatchHost`
  admits members, refuses them when full, and frees the slots of closed
  channels. `MultiplayerSession` gives the host slot zero over a virtual
  connection pair and one game channel per peer, and sends a refused
  client back to the Room screen. Session messages (welcome and refusal)
  share each game channel; games number their own messages below
  `kSessionMessageBase`.
- **Kit timing.** The session is the `TickDriver`: it pumps the room,
  steps the host's server and advances the local client, and releases
  them and the channels on exit. `ServerTickEstimate` gives clients the
  server tick between snapshots. `ReadyGate` waits for ready slots only
  until a deadline, then reports which are still loading; the game
  decides what happens to them. Each game supplies its `MatchServer` and
  `MatchClient` (server and client steps, admission and snapshots).
- **Town Sweep.** Keeps two seats, late entry into a free seat, town
  catch-up, tank commands, combat prediction and shared lives. A third
  room member is refused and returns to the room.
- **Time to Spare.** Keeps grid positions, collisions, driver eligibility,
  scoring and countdown cues in the [rally plan](../../games/time_to_spare/PLAN.md#multiplayer).

- **Kit hooks.** `MatchServer::set_member` names the member about to take
  a slot, for games that keep a result across a reconnect.
  `MultiplayerSession::return_to_room` leaves a finished match, and
  `ServerSession::hold_scene_changes` lets a game keep its result on
  screen when the room moves on.

`multiplayer_tests` covers four independent channels, a refused fifth
join, duplicate joins, slot reuse after a disconnect and the loading
deadline. `town_sweep_net` covers entry, exit and a third member refused
without evicting the second seat.

Time to Spare sends its own reliable GO tick and uses `ReadyGate` for
its loading deadline (see the [rally plan](../../games/time_to_spare/PLAN.md#a-networked-rally)).
Move the start-tick message into the kit when a second game needs one.

**Open question.** Should a host be able to start a joinable session
alone, before anyone else arrives? A rally host could then begin and let
drivers join as late arrivals instead of waiting in the room.

### Local multi-window sessions

Today the drivers run as virtual clients inside one test process. A
networked game needs a workflow that runs one host and up to three
clients at once, each in its own window, and lets each window's run be
played back and debugged on its own.

- **Launch.** A `pl` command starts N windows. Each gets its own
  `--save-dir` (its own guest sign-in and its own recordings), its own
  `--server-port`, `--local-ip 127.0.0.1` and the same `--service-url`.
- **Meet.** The first window hosts a room and the rest join it, with no
  menu steps. This needs launch options to host a room and to join a
  named room, and a reachable game service for the server list.
- **Play back.** Every window records its session, including every
  socket answer, so each device's recording plays back alone with
  `--replay FILE`, under GDB, without the others running.
- **Debug.** A frame watchdog in debug builds traps when a frame runs far
  over budget, so GDB stops in the slow frame.

**Open question.** Which service do local sessions use: a local instance
of the game service, or the development service with one guest per
window?

## Feature selection

**Game configuration:** each game keeps its feature selection in a
checked-in `game.conf` fragment using Kconfig syntax (for example,
`CONFIG_VEHICLE_COMBAT=y`). Edit the fragment directly or use Kconfig
tooling. Run `python3 scripts/sync_game_features.py games/town_sweep` to
copy enabled feature choices into the generated `features` list at the
top of `game.yaml`. The launch path will read `game.yaml` and validate
those selections against the compiled features and their dependencies.
Gameplay tuning, including wave schedules and unit stats, also belongs
in `game.yaml`. Scene files describe layout.

### Open

- **YAML parser:** CMake has an opt-in `yaml-cpp` build for the runtime game file.
  The upstream `yaml-cpp-0.9.0` release is affected by
  [CVE-2026-75432](https://security-tracker.debian.org/tracker/CVE-2026-75432).
  The tracker identifies upstream commit
  `8b2e6ba3288de15ed7a61d5c89cde2ed47327c1e` as the fix and CMake pins it. Prefer a release
  containing the fix when available. Source download and OSV's exact
  commit query were unavailable in the sandbox. Integration also needs a
  decision on a parser adapter with exceptions or a parser with an
  error-return API, such as LibYAML.

## Shared gameplay

**Shared combat concepts:** keep teams in the domain, including for a
solo adventurer versus monsters. Team affiliation does not require a
player record or team scoring. A standalone turret is a stationary
vehicle: it shares vehicle combat and can aim without a driver or a
movement controller. A rotating weapon mount on a vehicle is not a
separate vehicle. The [vehicle-enabled shooter analysis](../../docs/VEHICLES-AND-SEATS.md)
compares solo vehicles, separate driver and gunner seats, and enterable
stationary turrets. Multiplayer is a design target: the server resolves
seat and control changes using the same rules as standalone play. This
analysis does not change the implementation order.

See [Town Sweep powerups](../../games/town_sweep/PLAN.md#powerups-and-city-blocks-town-sweep-built-2026-12-08)
for applications of the kit's weapon and repair features.

**Terrain materials:** tarmac, gravel, mud, ice, snowbanks and off-road
ground are one authoritative terrain-material concern that drives both
surface physics (traction, lateral grip, drag) and pathfinding (passability
and edge costs), modulated by mover kind or equipment (e.g. tyres, tracks,
on-foot, or airborne bypass). See [terrain materials](../../docs/TERRAIN-MATERIALS.md).
Time to Spare's ice stage is the first playable consumer; shared kit
extraction waits until a second consumer (such as Command Seat) needs it.

### Implementation steps

Keep the headless tests passing at each step. Document the reason for
any change to pinned results.

1. **Done (2026-12-01):** `GameState` split into `Match`, `Score`,
   `Lives` and `PlayerHealth` (see [scene files](../engine/PLAN.md#scene-files-built)). The headless results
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

## Navigation and steering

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
