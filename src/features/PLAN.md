# Kit plan

[Project plan](../../PLAN.md) / [Engine plan](../engine/PLAN.md)

The kit supplies shared gameplay features. Games select and configure
them and own the rules that vary by title.

## Multiplayer sessions

[Time to Spare](../../games/time_to_spare/PLAN.md#multiplayer) needs four
drivers and a simultaneous start. [Town Sweep](../../games/town_sweep/PLAN.md)
needs two seats and mid-tour catch-up. Share the connection, timing and
rollback code. Each game keeps its rules, its messages, and what an input
and a state are.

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
  server tick between snapshots. `InputLead` keeps a client's inputs
  arriving just before they are needed (see [clocks and input
  timing](#clocks-and-input-timing)). `RollbackClient` is the client's whole
  loop, and `InputQueue` the host's side of it (see
  [rollback](../../docs/ROLLBACK.md)). `ReadyGate` waits for ready slots only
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
- **Leaving a match.** Closing a member's game channel sends the host a
  `leave_match` room message, so the host frees the slot while the member
  stays in the room. The message names the room's scene number, so a late
  one can't close the channel of the next match. The host steps the match
  before it admits new requests, and opens channels only for members it
  pulled in or who asked to join.

`multiplayer_tests` covers four independent channels, a refused fifth
join, duplicate joins, slot reuse after a disconnect and the loading
deadline. `town_net_tests` compares both players' screens with the host.
`town_sweep_net` covers entry, exit and a third member refused
without evicting the second seat.

Time to Spare sends its own reliable GO tick and uses `ReadyGate` for
its loading deadline (see the [rally plan](../../games/time_to_spare/PLAN.md#a-networked-rally)).
Move the start-tick message into the kit when a second game needs one.

**Open question.** Should a host be able to start a joinable session
alone, before anyone else arrives? A rally host could then begin and let
drivers join as late arrivals instead of waiting in the room.

### Local multi-window sessions

`scripts/pl party` runs one host and up to three clients on one computer,
each in its own window with its own save directory, guest and server
port, on the development service (see the
[playtesting guide](../../docs/PLAYTESTING.md#several-windows)). `RoomAutopilot` in
`src/game/` meets the room without menus: the host names its room and
opens the game once the room is full, and the others search for the room
and join it. Its plan is part of each session recording, so every
window's recording plays back alone, under GDB, with no other window
running. A debug-build watchdog stops in a frame that runs over two
seconds.

With `--autoplay` each window also plays itself, so a party plays a whole
rally unattended. The rally's `RallyAutopilot` enters controls as a
keyboard player would and steers with `PathFollower`; `rally_tests`
checks that it wins all eight stages solo through input actions alone.

The player can take over any window from its bot, to playtest as a client or
as the host. `Input` keeps the bot's key presses apart from the player's: a
game control pressed on a real device makes only the player's count, until
the window loses the keyboard. There is no time limit, because waiting is
part of playing.

Town Sweep's `TownAutopilot` decides nothing itself. It asks a
`BotController`, the class that drives the enemies, and presses the keys
for its answer; `AutoKeys` does the pressing for both games. The bot's
`hunt` role chooses between attacking, collecting items and taking cover.
The kit's `fixed_gun` setting aims with the hull. Out of every enemy's
sight, the bot points at a place where one is about to come out, and
waits, but only for a few seconds: the enemy may be waiting too. Two bots
share the work by watching each other's tanks, so nothing extra is sent.
In 42 test games they headed for the same corner about 14% of the time,
down from 61% without this, and won the whole tour in 28. Alone the bot
usually loses (9 of 60 tours); without the waiting it won 25 of 42.

`town_net_tests report` includes two bots. With 100 ms one way for one
player, a teammate played by the bot moves unevenly in 18% of ticks,
between a calm script (5%) and the most erratic one (23%). Enemies stay
below 2%.

Not yet: windows placed side by side, and the same party across the
handheld and a PC.

## Clocks and input timing

### Why we are doing these slices

- **Material for a possible future article** on clocks and late inputs in
  networked games: which tick each device is showing, how far ahead a client
  runs, and why non-lenient coupled vehicles steer for a tunable
  high-percentile target (e.g. 98%+ on time) while lenient independent
  characters can steer for on-time on average (via move-only-on-inputs or
  single-entity static-world rewind). It follows the
  [smoothing slices](../../games/town_sweep/PLAN.md#visual-smoothing-snapshot-interpolation-and-render-interpolation),
  which leave clock steering out: smoothing changes how vehicles move, not
  how far apart two screens show them.
- **Payoff for Pocket Lab itself:** drivers side by side in the rally see
  each other close to where they are.

### Slices

1. **Slice 1 — Adaptive input lead (Time to Spare):** implemented in
   `InputLead` ([`multiplayer.h`](multiplayer.h)) and used by the
   [networked rally](../../games/time_to_spare/PLAN.md#a-networked-rally).
   - An input's margin is how many ticks early it reached the server. The
     server reports the smallest since its last snapshot, with the input's
     tick. The client aims for a margin of 1.
   - Late inputs move the client's clock ahead, a tick at a time while
     driving. Inputs that keep arriving early hold it for single ticks, at
     most every twelfth unless the excess is large.
   - Hysteresis keeps the clock from slowing down and speeding up in turns.
     An excess of up to 2 ticks is left alone. While driving, it takes
     three late reports within six ticks to show that the connection has
     slowed down; a lone late input moves the clock one tick. Every change
     is followed by at least two seconds at normal speed before it slows.
   - After a change, only reports on inputs sent since count, so a slow
     connection isn't corrected twice for the same thing.
   - Easing back too far doubles the wait before the next try, up to 16
     seconds, so an uneven connection settles instead of hunting.
   - The clock moves in whole ticks. Changing the tick's length instead
     would also slow the server on the host's own device, and at 60 frames
     a second would look the same.
   - `multiplayer_tests --lead-report` prints how often the clock changes
     speed on made-up connections.
   - **Open:** the same measurements over the real internet, and a playtest
     there. The made-up connections decided the numbers above. Town Sweep's
     networked client uses the same lead. It hears back only 20 times a
     second, so a report covers several ticks and counts for as many.
2. **Slice 2 — Shared rollback (the kit, Time to Spare):** implemented in
   [`rollback.h`](rollback.h). [Rollback](../../docs/ROLLBACK.md) describes the
   ideas and what a game supplies.
   - Every client goes back to each snapshot and simulates all cars up to the
     present. The rally used to simulate only the driver's own car and draw
     rivals from snapshots, which put two moments on one screen.
   - With four erratic drivers 100 ms from the host each way, two screens show a
     car 5 px apart instead of 72, and a driver's own car is no longer
     thrown up to 24 px by contact with rivals.
   - The price is wrong guesses: at 150 ms and with erratic drivers, rivals
     moved unevenly in 13% of ticks.
   - `rally_net_tests report` prints these figures.
3. **Slice 3 — Town Sweep on the shared loop:** implemented. The kit now
   takes snapshots that leave objects out (rule 5 in the document), and
   `TownClient` has no loop of its own.
   - It used to take other vehicles only to the host's tick and restart that
     count at every snapshot. On one PC, enemies moved unevenly in 8% of ticks
     and the teammate in 8 to 11%; the host's own world has under 1%. Enemies
     are now at 0 to 0.3% at any delay.
   - Two players 100 ms from the host each way see a tank 3.5 px apart instead
     of 20.
   - Once a change of controls has been heard of, a screen matches the host
     exactly. A player's own tank always does.
   - The price is a teammate who changes their mind often. Tanks turn round at
     once, so at 150 ms a teammate can be 90 px from where the host has them,
     and moved unevenly in 28% of ticks instead of 11%. Those corrections glide
     up to 120 px instead of the usual 48.
   - `town_net_tests report` prints these figures.
4. **Slice 4 — Late inputs and steering goals:** implemented as options that
   no game uses yet, and measured with one simulated player on the made-up
   connections. `multiplayer_tests --late-input-report` prints the figures; the
   rig is [`late_input_rig.h`](../../tests/late_input_rig.h).
   - The question is what the host can do with an input whose tick has run.
     Cars that touch each other would all have to be simulated again for every
     late driver, so a late input can't be put back where it belongs. A
     character that touches nothing that moves can be replayed alone.
   - **Cars steer for every input on time.** `InputLead::Goal` can ask for a
     share instead. At 98% the client runs 1 to 3 ticks closer to the host. Part
     of that is the spare tick, which this goal leaves out. Rare late inputs
     take longer to judge: from two seconds of reports the clock hunted, from
     eight it doesn't.
   - **`InputQueue::Late::ApplyNext`** uses a late input on the next tick, up to
     4 ticks late, instead of dropping it. After one slow trip it saves the
     taps but hardly improves the path (5.5 px off instead of 7 for a trip 4
     ticks longer). It matters when a connection becomes slower and every
     input is late until the clock has caught up: 20 px off instead of 70, and
     no taps lost instead of 72 of 1,200. Beyond 4 ticks most of the gain is
     gone.
   - **A character can steer for on time on average.** That brings it 2 to 7.5
     ticks closer to the host, with 4 to 19% of inputs late. Dropping those
     loses up to 13% of taps. Both lenient ways keep nearly all of them, with
     next to no corrections for the player:
     - **Move only on inputs**, at most three in a tick, is the simplest. Others
       see the character stall or jump in 2 to 9% of ticks.
     - **Rewind the one character**, up to 8 ticks, costs under half an extra
       step a tick. Others see a jump in 0.2 to 1% of ticks.
   - **The limit is anything that moves.** Replayed alone, a character ends up
     inside a cart that is crossing, walks through one that has just passed,
     or fails to push a crate. Rewinding everything is exact in each case, and
     is what cars would need.
   - Neither way of forgiving is in the kit; add one when a game has such a
     character. A goal below 100% also needs a report for every input, and
     `SnapshotTiming` carries only the one with the least to spare.

**Open**

- Whether the rally and Town Sweep should use late inputs on the next tick. It
  would help most while a connection is getting slower.
- Uneven frames: on a display close to 60 Hz a few frames in a hundred run no
  tick or two. Drawing between ticks would even that out.
- The cost on the handheld. An optimized PC build took under 0.2 ms a tick at
  150 ms, before the road search got faster.
- Every connection so far delivers in order. On one that doesn't, a snapshot
  that adds or removes a vehicle could arrive after a newer one and be ignored.
- Players with different delays run different distances ahead, so their
  screens differ by that many ticks. Whether to even that out is undecided.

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
