# Town Sweep plan

[Project plan](../../PLAN.md) / [Game guide](README.md) / [Kit plan](../../src/features/PLAN.md)

## Next

- Tune the waves by hand. The town scenes set wave contents, delays and
  gaps. Unit settings live in `games/town_sweep/scenes/units/`.
  Follow-up options include dropped powerups, a bonus star, a tile map,
  camera smoothing and networking experiments.
- The first three [co-op slices](#co-op-town-sweep-rollback-and-selective-prediction)
  are ready for writing. Optional playtests cover narrow-road corrections,
  P2 jitter and reduced-rate contacts.
- The [smoothing and interpolation slices](#visual-smoothing-snapshot-interpolation-and-render-interpolation)
  continue with Slice 3 (`--render-interp`). Slices 1 (`--smooth`) and 2
  (`--interp-remotes`) need a hand playtest.

When extracting [multiplayer sessions](../../src/features/PLAN.md#multiplayer-sessions),
check the live two-player game and late entry separately from the
[co-op experiments](#co-op-town-sweep-rollback-and-selective-prediction).

## Known issues and open work

See [the game guide](README.md) for current rules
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
  (reconcile when [runtime feature validation](../../src/features/PLAN.md#feature-selection) lands).
- Check the unused `lifetime` setting in `townsweep.scene`, missing wrecks
  and scorch marks, and deferred tank engine audio. Playtest shooting,
  waves, powerups and road-graph bots on desktop and handheld.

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

## Vehicle combat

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

## Powerups and city blocks (Town Sweep, built 2026-12-08)

Formal weapon requirements and cross-game boundaries live in
[docs/WEAPONS.md](../../docs/WEAPONS.md); the implementation uses game-dev
and player terms (see [which terms when](../../docs/PLE-DOMAIN.md#terms)).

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

## Sound effects and music (Slice 1, built 2026-12-08)

- **Source:** synthesized mono 44.1 kHz 16-bit PCM WAVs exported from
  `video-toolkit`'s `sounds/2026-12-08-town-sweep-sfx` and
  `sounds/2026-12-08-town-sweep-music` packs (`assets/sfx/` and `assets/music/`
  with provenance and checksums in each folder's `README.md`).
- **Town Sweep triggers:** `player-shot`, `enemy-shot`, `armour-hit`,
  `shield-hit`, `boom` (buggy), `big-boom` (tanks), `item-get` (`Pickup` /
  `Powerup`), and `warning` (`Waves::start_wave`), plus `Match`-driven
  background loop (`town-sweep-loop`) and victory fanfare (`town-sweep-win`).
  `engine-loop.wav` (continuous tank engine sound) is deferred to a second pass.

See the [engine plan](../../src/engine/PLAN.md#audio) for audio playback.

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
  [design principles](../../docs/DESIGN-PRINCIPLES.md). Everything runs in a single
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
     all three schedules. See the [Town Sweep guide](README.md#local-co-op-input-experiment)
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
   See the [Town Sweep guide](README.md#selective-replication-and-prediction)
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
     [README](../../README.md#engine-design-references). If we copy or adapt Box2D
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
   - **Backtracking:** Follow the [replay walkthrough](../../src/engine/PLAN.md#local-replay-and-trace-validation).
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

## Visual smoothing, snapshot interpolation, and render interpolation

### Why we are doing these slices

- **Material for a possible future article:** These slices support a possible
  future article on visual smoothing, snapshot interpolation, and render
  interpolation under rollback, building on
  [The Shared Simulation](https://battlestuffsgv.net/shared-simulation.html),
  [Local Deterministic Replay](https://battlestuffsgv.net/local-deterministic-replay.html),
  and [Rollback: Side Effects, Selective Prediction, and Debugging](https://battlestuffsgv.net/rollback.html).
- **Payoff for Pocket Lab itself:** Addresses visible P2 jitter and 20 Hz
  snapping on unpredicted distant enemies in Town Sweep, and wires
  fixed-timestep render interpolation onto `SceneTree`'s existing accumulator
  fraction so games can run lower sim rates smoothly on 60 Hz+ displays.
- **Design rule:** Strict orthogonality per
  [design principles](../../docs/DESIGN-PRINCIPLES.md): smoothing and
  interpolation live strictly in presentation and never touch
  `Node2D::position`, `Vehicle::heading`/`turret_heading`, `StateBuffer`, or
  `sim_trace`. Plain C++20, single-process, no new dependencies.
- **Out of scope for these slices:** Client clock steering for optimal input
  arrival, server-side independent character rollback or input-driven stepping,
  and real network sockets.

### Slices

1. **Slice 1 — Visual error-offset smoothing on predicted vehicles (`--smooth`):**
   - Implemented in `src/features/visual_smoothing.{h,cpp}`; see
     [the game guide](README.md#smoothing-corrections) for the behaviour.
   - The error is measured between two predictions of the same tick. Comparing
     the last drawn pose with the new one would count a tick of ordinary
     movement as error.
   - A town change creates new vehicles, so their offsets start empty. A
     replicated respawn is recognised by the jump in the tank's safe time.
   - The remote rate of 10 is a provisional choice. At 20 Hz, 160 B and 16
     ticks of delay a rate of 5 lets offsets pile up past the 48-unit limit
     and jump; 20 leaves visible steps.
   - **Open:** a hand playtest of P2 in that case, and of P1's rate, which
     the headless runs barely exercise because P1 is almost never corrected.
     Networked matches (`TownClient`) don't use smoothing yet.
2. **Slice 2 — Snapshot interpolation for non-predicted remotes (`--interp-remotes`):**
   - Implemented in `src/features/snapshot_buffer.{h,cpp}` and
     `TownReplication::present()`; see
     [the game guide](README.md#interpolating-snapshots) for the behaviour.
   - The view tick comes from the client's tick count and frame fraction, less
     the largest arrival lag seen and the interpolation delay. It has no clock
     of its own to drift. One very late snapshot would hold the view back for
     good, so a real connection needs a better lag estimate.
   - An interpolated vehicle has no prediction error, so it is never
     smoothed. The offset is used only when an enemy crosses the `distance`
     radius.
   - It holds rather than extrapolating when snapshots run out.
   - The default delay of two send intervals covers a steady 512 B budget. At
     160 B some vehicles wait longer for an update; 12 ticks or more is needed.
   - **Open:** a hand playtest, including shells that start ahead of a drawn
     tank. An enemy leaving the radius can drift backward for a few frames as
     it moves from the present to the past.
3. **Slice 3 — Fixed-timestep render interpolation under rollback (`--render-interp` + `--sim-hz`):**
   - Presentation-only `(prev, curr)` pose capture blended by
     `SceneTree::get_physics_interpolation_fraction()` (see
     [engine plan](../../src/engine/PLAN.md#render-interpolation)), plus an
     optional `--sim-hz` flag (default 60; allow e.g. 20 or 30 Hz) to make
     sub-tick stepping visible on a 60 Hz display.
   - Under rollback, capture `prev` right before the final predicted tick
     (`N - 1`) and `curr` after tick `N`, leaving both untouched on 0-tick
     render frames so `alpha` glides across sub-tick frames.
   - Compose `drawn = lerp(prev, curr, alpha) + error_offset`, compute
     correction offsets against the new interpolated pose, and bypass fixed-tick
     render interpolation on snapshot-interpolated remotes.
   - **Checks:** CTest confirms `sim_trace` unchanged off vs. on (at matching
     sim rate), monotonic sub-tick interpolation across 0-tick render frames
     under both zero delay and rollback, and concrete stacked-delay numbers at
     60 Hz vs. 20 Hz sim + 20 Hz send rate.
