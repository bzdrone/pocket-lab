# Town Sweep

A fixed-camera, top-down arcade tank game over a gridded town of city blocks,
parks, parking lots and town landmarks. Pick **Town Sweep** from Pocket Lab's
menu (or launch `pocket_lab --scene townsweep`) to play all three towns.
The SDL3 replay experiment still runs the original arena on its own.

The visual and audio reference is `video-toolkit`'s code-rendered Town sweep
previs (`videos/2026-11-22-town-sweep/`). Its unit sprites, city-block sprites,
sound effects and music are exported from `video-toolkit` under CC BY 4.0 (see
the provenance READMEs in [assets/sprites/](../../assets/sprites/README.md),
[assets/sfx/](../../assets/sfx/README.md) and
[assets/music/](../../assets/music/README.md)). The Canal District and Main
Street USA block sheets come from the World Tour art. All three towns use
the same roads and block footprints; the canal and bridge tiles are scenery,
not routes across water.

## How it plays

- **Controls:** Left/Right (or A/D, D-pad, left stick) turn the tank; Up/Down
  (or W/S) drive; Space, Z, J, or gamepad fire shoots. Holding the mouse, pen,
  or a finger steers toward the pointer and fires. `R`, `Enter`, or a tap
  restarts after `TOUR CLEAR` or `GAME OVER` (or `TOWN CLEAR` in the standalone
  arena). `F1` toggles the collision-shape and road-graph debug overlay.
- **Tour:** Old Town → Canal District → Main Street USA. Clear four waves to
  advance automatically. Your score carries forward; each next town gives
  you a fresh tank and restores one life, up to three. The final wave in
  Main Street USA completes the tour. Running out of lives ends it.
- **Waves:** Old Town fields 12 enemies (2/3/3/4 per wave), Canal District
  13 (2/3/4/4), and Main Street USA 15 (3/3/4/5). Enemies enter from the
  left, right and top street edges with blinking arrival markers and warning
  beeps (`Waves`, `Wave`, `Spawn`). They follow the 5×4 street intersection
  graph (`TownRoadMap`) using deterministic tactical roles (`flank`,
  `intercept`, `standoff`) and independently aiming turrets.
- **Units:**
  - Player tank: 100 health, 3 lives, 0.34 s base reload, fixed forward turret.
  - Buggy (`units/buggy.scene`): 2 health, 100 points, 1.4 s reload, faster
    turret and movement.
  - Enemy tank (`units/enemy_tank.scene`): 4 health, 250 points, 2.1 s reload,
    longer firing range.
- **Pickups and powerups:**
  - Five street `Pickup` dots add score.
  - `Powerup` nodes grant temporary `rapid_fire` (0.45× shot interval for 8 s),
    `triple_shot` (3-shell 18° spread for 8 s), or `repair` (+40 health, left on
    the street while already at full health). Active weapon timers display on
    the HUD via `PowerupStatus`.

## Local co-op input experiment

Use the existing Town Sweep arena and tour. The two options are independent:

```sh
pocket_lab --scene townsweep --wingman
pocket_lab --scene townsweep --agreed-step fixed
pocket_lab --scene townsweep --wingman --agreed-step jitter
pocket_lab --scene townsweep --wingman --agreed-step fixed --predict
```

`--wingman` adds a tinted second player tank. Its driver uses the town bot's
route and steering logic to choose turn, drive and fire. It has the same
fixed-forward gun as P1. The tanks share score and lives; P1 keeps the
health bar and P2 has a labeled health and powerup readout.

`--agreed-step normal` consumes controls immediately. `fixed` stays four
physics ticks behind; `jitter` repeats a release pattern of 0, 0, 3, 1, 0,
2 ticks per six local input ticks. When the world pauses or catches up,
both players still choose controls on the same local input clock. Catch-up
uses the queued controls; it never asks either player to redo a move.
`--predict` hides that delay from P1. Each local tick restores the last
agreed state, runs any newly agreed ticks, then predicts up to the present:
P1's queued controls are known, while P2's repeat its last agreed input.
Predicted ticks never add or remove nodes. Shots, sparks and explosions
are cosmetic: shown on the local clock and never rolled back. Shots, hits
and pickup sounds play when first predicted; deaths, explosions, pickup
removal, lost lives and waves wait until agreed. A dying enemy or a
collected pickup stays on screen until then.

There is no network connection, save, or SDL replay recording in these
runs. Without any of these options the usual solo tour is unchanged.

For the command-level playback, timing and rollback regressions, run
`ctest --preset windows-debug -R town_sweep_coop` (or use `native-debug`).

## Selective replication and prediction

Run two worlds in one process. The server steps the complete game at 60 Hz
on queued commands. P1 sees a separate client with its own collision space.
Use the same map and controls as the local co-op experiment.

~~~sh
pocket_lab --scene townsweep --wingman --replicate reduced --delay 16 --budget 160
pocket_lab --scene townsweep --wingman --replicate full --rewind-all --repeat-inputs
pocket_lab --headless --scene townsweep --wingman --replicate p1 --send-hz 10 --frames 1500 --fire
~~~

| Policy | Vehicles the client advances |
|---|---|
| `full` | Both players and every enemy at 60 Hz |
| `p1` | P1 alone |
| `distance` | Both players and enemies within 240 units of P1 |
| `reduced` | Both players and nearby enemies at 60 Hz, distant enemies at 30 Hz |

Distance uses each vehicle's latest received position. Held vehicles retain
their velocity and stay collidable at that position. The half-rate group
runs first with twice the timestep. Each group sees the other standing
still. A half-rate step waits for two complete ticks. A fast crossing can fall
between overlap checks. There is no render interpolation.

### What crosses between worlds

Each logical player has one session ID, even when a controller, vehicle and
other children implement it. IDs start at one and increase across towns.
The client matches the initial crew by role and builds enemies from their
scene paths. A creation includes its first update. The server sends the
town, score, lives, wave, match status and item roster when they change.
Collection waits for confirmation. Shots are cosmetic on the client.
Confirmed shots fill gaps when the shooter was held or a prediction missed
a shot. A wrong guess can leave a cosmetic shell visible until it expires.

The server sends an initial snapshot, then selects records at
`--send-hz` (1 to 60, default 20). Each send adds `--budget`
bytes of credit (default 512). Packet entries locate records in the current
snapshot. Only selected records reach the receiver. Counts cover the saved
payload, excluding packet framing and local physics state. Creation,
destruction, status and shots take priority and can borrow future credit.
A budget below that sustained cost can stall ordinary updates. Remaining
credit goes to updates ranked by distance and time since delivery. Priority
accumulates while omitted and credit carries over for a deferred record.

### What the client replays

`--replicate` defaults to fixed stepping with four ticks of delay.
`--delay` accepts 1 to 600 ticks in fixed mode. The normal and jitter
schedules above also work. Use one prediction mode per run.

The client keeps each vehicle's latest received tick and local checkpoint.
Only updated predicted vehicles rewind by default. `--rewind-all` replays
all predicted vehicles from their own latest states on correction. P1
replays known inputs. AI drivers follow the last delivered goal and track
the delivered target. Without a target they hold aim and withhold fire.
`--repeat-inputs` repeats the received controls using the same update format.

Headless runs print sent bytes, largest packet, deferred records, creation
and removal counts, vehicle rewinds and steps, half-rate steps, orders
and peak local vehicle checkpoint bytes. Timing totals cover packing,
receipt and restore, and prediction in microseconds. `worst_rollback_us`
is the maximum combined receive, restore and prediction time in one local
tick. `worst_us` includes server work too. Neither includes rendering.

Run `ctest --preset windows-debug -R town_sweep_replication` or use
`native-debug` for the same command-tape comparisons with sanitizers.
These compare agreed simulation samples. They do not measure the accuracy
of a prediction or simulate packet loss.

## Files

| File | Role |
|---|---|
| `town_replication.cpp` | Virtual packets, object lifetimes, corrections and prediction groups |
| `town_sweep.cpp` | Tour progression, map composition, road graph, tactical bots, waves and powerups |
| `scenes/townsweep.scene` | Ordered towns and time between them |
| `scenes/towns/old_town.scene` | Original arena and the shared grid, kit nodes, pickups, player tank and HUD |
| `scenes/towns/*.scene` | Art, landmark and wave schedules for Canal District and Main Street USA |
| `scenes/units/player_tank.scene` | Shared player tank for the human and optional wingman |
| `scenes/units/buggy.scene` | Instanced enemy buggy (`Player` + `BotController` + `Enemy`) |
| `scenes/units/enemy_tank.scene` | Instanced enemy tank (`Player` + `BotController` + `Enemy`) |
| `game.conf`, `game.yaml` | Kconfig feature selection and generated runtime feature list |

## Known issues and open work

- **Heading/rotation mismatch in `Vehicle` (`src/features/vehicle_combat.cpp`):**
  `show_heading()` rotates the `Hull` and `Turret` `Sprite2D` nodes by the
  remainder angle so they point smoothly at the exact continuous heading, while
  `steer()` and firing still snap to the nearest 22.5° sprite column (`shown()`),
  creating up to an ±11.25° visual-vs.-movement/aim discrepancy. Needs a
  decision: drive and fire along exact headings, or drop remainder sprite
  rotation so visuals match the 16 snapped directions.
- **No collider on the central plaza fountain:** `Streets::_draw` draws the
  88×72 tiled plaza island and fountain at `(440, 240)`, but `old_town.scene`
  places no static collider there. Bots route around it on the road graph, while
  the player can drive straight through the fountain.
- **No `PauseMenu` in Town Sweep:** Pressing `Select`/`Esc` exits
  straight back to the menu (or quits when launched directly) rather than
  opening a pause menu as `scenes/side.scene` does.
- **Previs parity and unused assets:**
  - Powerups and score pickups are statically placed at startup (`lifetime` is
    supported in code but unused in `townsweep.scene`). `assets/sfx/item-spawn.wav`
    is imported but not yet triggered, and the Bonus Star icon (frame `98` on
    `town-sweep-units-48.png`) is unused while `Pickup` draws procedural circles.
  - Old Town currently has 4 waves (12 enemies) vs. the previs's 5
    waves (16 enemies), a fixed player turret (`turret_turn_speed = 0`), pulsing
    circle arrival markers rather than directional road chevrons, and no wrecks
    or scorch marks.
  - Continuous tank engine audio (`engine-loop.wav`) is deferred to a later
    audio pass.
- **Feature config drift:** `game.conf` lists `CONFIG_VEHICLE_COMBAT`,
  `CONFIG_TEAMS` and `CONFIG_DAMAGE_ATTRIBUTION`, but omits navigation even
  though `town_sweep.cpp` directly uses `features/navigation.h`. Runtime
  `game.yaml` feature validation is still pending (see [PLAN.md](../../PLAN.md)).
- **Playtest tuning:** Shooting feel, waves, powerups and road-graph bots need
  an end-to-end handheld and desktop playtest pass.
