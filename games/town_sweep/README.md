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
collected pickup stays on screen until then. A close-range shell can hit
before its shot is agreed, so no predicted tick shows the hit: its flash
and sound then play when the hit is agreed. With `--replicate`, and in a
networked match, they play when the lower health arrives.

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
pocket_lab --scene townsweep --wingman --replicate reduced --delay 16 --budget 160 --smooth
pocket_lab --scene townsweep --wingman --replicate distance --interp-remotes --smooth
pocket_lab --scene townsweep --wingman --replicate p1 --delay 2 --sim-hz 20 --interp-remotes --smooth --render-interp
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
between overlap checks. [Snapshot interpolation](#interpolating-snapshots)
draws held vehicles moving evenly.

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
and removal counts, vehicle rewinds and steps, half-rate steps, orders,
vehicle frames drawn from snapshots (`views`) and those that ran out of
them (`held`), and peak local vehicle checkpoint bytes. Timing totals cover
packing, receipt and restore, and prediction in microseconds.
`worst_rollback_us` is the maximum combined receive, restore and prediction time in one local
tick. `worst_us` includes server work too. Neither includes rendering.

Run `ctest --preset windows-debug -R town_sweep_replication` or use
`native-debug` for the same command-tape comparisons with sanitizers.
These compare agreed simulation samples. They do not measure the accuracy
of a prediction or simulate packet loss.

## Smoothing corrections

`--smooth` works with `--predict` or `--replicate`. When a correction moves
a predicted vehicle, the vehicle is drawn where it was and glides to its
corrected place. `--smooth-rate N` sets how fast the others fade (1 to
1000, default 10, half gone in 69 ms) and turns smoothing on. P1's own tank
fades at 20.

The glide is an offset on the drawn position and hull and turret headings.
The simulation never reads it, so the agreed trace and the predicted world
are the same with and without it. The offset is the difference between the
old and new predictions for the same tick, so ordinary movement adds
nothing to it. An offset over 48 units is dropped and the vehicle jumps. A
respawn, or a vehicle being hidden, drops it too.

A smoothed vehicle is drawn a little away from its simulated place while it
glides. Shells still leave from the simulated muzzle, and collision shapes
show simulated positions. Vehicles the client doesn't predict have no error
to smooth; see [below](#interpolating-snapshots). Networked matches always
smooth, at the same rates. There a teammate glides from up to 120 units away.

`ctest --preset windows-debug -R town_sweep_smoothing` compares runs with
and without it. For what each fade rate buys and costs, run
`combat_tests --smoothing-rates DIR`, where `DIR` holds the built
`scenes` and `assets`. `off truth` is the distance from where the server
later had the tank at the tick shown.

## Interpolating snapshots

`--interp-remotes` works with `--replicate`. It draws the vehicles the
client doesn't predict (everyone else under `p1`, distant enemies under
`distance`) between the poses received for them, instead of at the latest.
To have a pose on both sides, it shows them a little in the past:
`--interp-delay N` ticks behind the newest snapshot the client can count on
(1 to 60, default two send intervals, which is 6 ticks at 20 Hz). If the
next pose is later than that, the vehicle waits at the last one.

The view follows the client's own clock, including the part of a tick
between frames, so uneven arrival and high frame rates both look even. A
respawn is shown at its own tick and never drawn as travel.

These vehicles need no `--smooth`: with nothing predicted there is no error
to hide. An enemy that crosses the `distance` radius does need it. It
changes between being drawn in the past and in the present, and `--smooth`
turns that jump into a glide.

Interpolation only changes drawing. A vehicle still collides at its latest
received position, up to 2.3 units a tick ahead of where it is drawn, and
its shells start from there. `full` and `reduced` predict every vehicle, so
the option does nothing with them. Networked matches don't use it.

`ctest --preset windows-debug -R town_sweep_interpolation` compares runs
with and without it. `combat_tests --interp-delays DIR` prints what each
delay buys.

## Drawing between ticks

`--render-interp` works with `--predict` or `--replicate`. The simulation
steps 60 times a second, and a faster display otherwise shows each step more
than once. With this option a predicted vehicle is drawn between its last
two ticks, so it moves on every frame. `--sim-hz N` (20 to 120, default 60)
runs the simulation at another rate, which makes the effect easy to see on
a 60 Hz display.

| | Drawn behind the present, 60 Hz | 20 Hz |
|---|---|---|
| Predicted vehicle, without | under 1 tick | under 1 tick |
| Predicted vehicle, `--render-interp` | 1 tick, 17 ms | 1 tick, 50 ms |
| Half-rate vehicle, `--render-interp` | 2 ticks, 33 ms | 2 ticks, 100 ms |

That delay includes P1's own tank. When every frame has exactly one tick it
only adds the delay.

Vehicles drawn from snapshots skip this: their view already moves with the
frame. Shells do too. All three options can be combined: the pose between
ticks or snapshots is chosen first, then the `--smooth` offset is added.
Only drawing changes. A different `--sim-hz` does change the game: options
counted in ticks last longer at a lower rate, and the rules are tuned for
60.

`ctest --preset windows-debug -R town_sweep_render_interpolation` compares
runs with and without it.

## Autoplay

With `--autoplay` the local tank plays itself through the player's own
keys, alone or in a room (`scripts/pl party 2 --room-scene townsweep
--autoplay`). `TownAutopilot` asks the town bot what to do. The bot's
settings can be used on any unit in a scene:

- `role = "hunt"`: go to a corner near an enemy but out of its sight,
  collect items on the way, fetch a repair when badly hurt, and sometimes
  take cover after a hit. It shares the work with a partner, bot or human,
  going only by where their tank is and where it is heading: it leaves them
  what they are nearer to, keeps away from their corner, and comes at a
  lone enemy from the other side.
- `fixed_gun = true`: for a tank that fires straight ahead. It turns to
  fight an enemy it has a clear shot at. Out of every enemy's sight it
  points where one is about to come out, and waits a few seconds.

Two bots win about two tours in three. One alone usually loses. Each tour
is different.

## Files

| File | Role |
|---|---|
| `town_replication.cpp` | Virtual packets, object lifetimes, corrections and prediction groups |
| `town_sweep.cpp` | Tour progression, map composition, road graph, tactical bots, autoplay, waves and powerups |
| `scenes/townsweep.scene` | Ordered towns and time between them |
| `scenes/towns/old_town.scene` | Original arena and the shared grid, kit nodes, pickups, player tank and HUD |
| `scenes/towns/*.scene` | Art, landmark and wave schedules for Canal District and Main Street USA |
| `scenes/units/player_tank.scene` | Shared player tank for the human and optional wingman |
| `scenes/units/buggy.scene` | Instanced enemy buggy (`Player` + `BotController` + `Enemy`) |
| `scenes/units/enemy_tank.scene` | Instanced enemy tank (`Player` + `BotController` + `Enemy`) |
| `game.conf`, `game.yaml` | Kconfig feature selection and generated runtime feature list |

## Known issues and open work

See the [Town Sweep plan](PLAN.md#known-issues-and-open-work) for
known issues, tuning and playtests, and the [kit plan](../../src/features/PLAN.md#feature-selection)
for runtime feature validation.
