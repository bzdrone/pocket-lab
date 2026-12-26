# Time to Spare plan

[Project plan](../../PLAN.md) / [Game guide](README.md) / [Kit plan](../../src/features/PLAN.md)

## Next

Play through all eight stages before building Slice 3. Check whether the
Stage 1 surplus gives drivers meaningful Service Park choices, whether
three retries are fair after a poor tyre choice and whether checkpoint
bonuses call for shorter pars. A signed-in finish has reached the
development service. A DNF there remains untested.

[One-finger swipes](README.md#controls) feed the same per-tick rally input
as keyboard and gamepad. The native rally tests cover the dead zone,
combined steering and pedal input, release, cancellation and ignoring a
held menu tap. Simulated touch drove Stage 1 in Chrome and showed the
in-race hint. Next, play on a physical tablet: check how far you need to
swipe and whether you can recover from a skid without a touch handbrake.

For [multiplayer](#multiplayer), the shared session is verified with
Town Sweep, a stage holds [several cars](#several-cars-first) and
a [networked rally](#a-networked-rally) runs eight stages with virtual
drivers. Next, play it on several windows and devices.

## First playable

[Time to Spare](README.md) is a top-down rally game.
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
[docs/LEADERBOARDS.md](../../docs/LEADERBOARDS.md)). Prices, par timers, the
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

## Solo score reporting

Full Stage 1→8 runs report scores, scored by net remaining banked extra time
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

## Multiplayer

Support up to four drivers including the host, one per device in the
existing room. Drivers start together, can collide and compete on banked
time. Late arrivals and drivers who run out of time can drive unranked
until the next stage. Keep solo and practice unchanged for this slice.

### Stage flow

- **Grid.** Use two rows of two. The road is 104 units wide and four
  28-unit collision circles need at least 112 side by side. Rotate grid
  positions each stage to share the front row. Give each driver a persistent
  number and colour, with a marker on the progress bar.
- **Countdown.** Once the starters have loaded, show `3 - 2 - 1 - GO!`
  before every stage. Let drivers hold throttle. All cars stay still and
  all clocks stay full through 1. Opening a menu leaves the race running.
  Wait for loading only until a visible deadline. A starter still loading
  then joins as a late arrival, so one slow device cannot hold up the grid.
- **Race.** Keep the existing handling, ordered checkpoints and +2 s
  bonuses. Resolve contact between racing cars on the host. Playtest
  whether bumping and blocking are fun, especially through narrow turns.
  Each driver has their own clock, tyres, engine and Time Bank.
- **Finish.** Bank the remaining time in tenths, clear the car from the
  racing line and show who is still racing. A finish or timeout affects
  only that driver. Skip mid-stage retries in multiplayer.
- **Service Park.** When every competing driver has finished, timed out
  or left, let each driver shop independently. Each purchase is charged
  to the bank at once and stays fitted. Advance when all are ready or a
  visible deadline expires; Ready only advances sooner, and at the
  deadline each car keeps what is fitted. After stage eight go straight
  to results.

### Joining and running out of time

The host admits a room member into a free slot and sends the current
stage, phase, start tick, standings and cars. A driver loaded before GO
can take an open grid position for that start. From GO onwards, spawn a
new arrival at the start line as soon as the course loads, with no second
countdown. During service, join the next grid. If the phase changes during
loading, use the latest host state.

Use one **unranked** driving mode for mid-stage arrivals and timeouts.
On timeout, leave the driver in control without resetting the car. Show
`UNRANKED` and explain when scoring resumes. Try fading these cars and
disabling contact with competitors to prevent blocking. Playtest whether
unranked cars should still collide with each other. Unranked drivers
earn no time or place for this stage and never hold up its end. The next
GO restores eligibility and contact for everyone. Keep existing banks
and gear. New arrivals start with the standard setup and zero bank.

A disconnect removes that driver from the race and readiness checks.
Keep their result by member ID so reconnecting cannot undo a timeout or
duplicate a payout. If the host leaves, end the rally: show the standings
so far from the last snapshot, then return to the room on a key press.

Each device records its rally like any other session. The recording
holds what its sockets received, so a driver's playback runs from the
host's snapshots and the host's from every driver's inputs (see
[replays](../../docs/PLAYTESTING.md#local-replay-experiment-sdl3)).

### Standings

Rank the rally by Time Bank left after purchases. Equal banks share a
place. A missed stage adds zero and leaves prior earnings intact. Only
include drivers with a ranked start in the final standings. Keep these
results separate from both the solo Top 10 and online submission.
The solo board ranks stages cleared first, then bank; every multiplayer
driver drives every stage, so the bank alone decides here.

### Several cars first

A stage holds several cars, each with a driver slot:

- `RallyCar` steps from a per-tick `RallyInput`. The local car reads it
  from `Input`; any other car takes commands through `set_command`, as
  Town Sweep does with `PlayerInput`.
- `RallyStage` keeps a `RallyDriver` per slot: clock, checkpoints, bank,
  owned tyres and engine, cleared stages and retries. The fitted tyre and
  engine stay on each car. The local driver's finish or time-up moves the
  stage on; another driver's only stops that driver's clock.
- `RallyCamera` follows the car of the slot it is given.

Solo play is unchanged: `rally_tests` hashes a solo run every tick
(car, clock, bank and camera) and the value matched before and after the
change on both builds, solo recordings played back the same, and
`test_two_cars_on_one_stage` drives a commanded second car through a
stage while the local driver's stage keeps running.

### Rally simulation

Use the [kit session and timing code](../../src/features/PLAN.md#multiplayer-sessions)
for admission, slot assignment and scheduling GO.

Keep the countdown cues, grid, contact rules, course and driver states
in [Time to Spare](time_to_spare.cpp). Use the same handling code for
per-tick `RallyInput` commands in solo play, client prediction and server
simulation. Bind the camera and HUD to the local slot.
Send all active cars and progress in snapshots. Predict the local car and
correct it against host results, including impacts. Predict rivals too, in
the same steps.
The host validates checkpoints, finishes and purchases.

### A networked rally

The rally runs over the [kit session](../../src/features/PLAN.md#multiplayer-sessions)
in [`rally_net.cpp`](rally_net.cpp) when a room with other members opens
the rally:

- `RallyServer` runs the stage in a world of its own. It waits for the
  starters to report loaded, for at most 10 s, then places them on the
  grid and sends a reliable GO tick 4 s ahead. Every car and clock waits
  for that tick. It steps each car from its driver's stamped commands
  (repeating the last when one is late), resolves contact between ranked
  cars, validates checkpoints and finishes, and snapshots every car and
  driver each tick. A finish banks the time and takes the car off the
  racing line; a timeout leaves the driver in control, unranked.
- A starter who misses the deadline, or a member who joins after GO,
  drives at once from the start line, unranked and without contact. One
  who loads before GO takes a free grid position. Commands stamped for a
  previous occupant of a slot are ignored.
- `RallyClient` stamps controls just far enough ahead of the host for them
  to arrive in time, following the
  [margins the host reports](../../src/features/PLAN.md#clocks-and-input-timing).
  It starts 12 ticks ahead and settles while the cars are parked. It
  simulates every car from each snapshot up to the present, with the kit's
  [rollback](../../docs/ROLLBACK.md). Rivals are expected to keep the
  controls the host last used, which each snapshot carries. It shows 3, 2, 1
  and GO on the tick the cars are shown at. The car a driver sees leaves
  the grid on the GO they see, and controls held then count from GO. The
  HUD marks an unranked driver.

`rally_net_tests` runs four drivers with one-way delays of 0 to 5 ticks:
no motion or clock loss before GO, on the host or on any driver's screen,
every car launching on GO with the throttle held, cars that
touch without overlapping, and every driver agreeing with the host once
the cars coast to a stop. A second run covers a starter who misses the
loading deadline, a mid-stage join and a stale command. Two more check
the lead: one slows a driver's connection mid-stage and restores it, the
other measures how far apart two screens show the same car. A third checks
that rivals move evenly when snapshots don't arrive evenly.

Once every ranked driver has finished or run out of time, the host opens
the Service Park for 30 s. Each driver's purchases and refits go to the
host, which charges the bank at once; Ready only ends the wait sooner.
Then every loaded driver takes the next grid, ranked, with the front row
rotated. After stage eight every driver sees the final standings by
bank, equal banks sharing a place, and returns to the room on a key
press. A networked rally saves no solo score and spends no retries. A
member who leaves keeps their bank, gear and stages by member ID; back
after GO, they drive the rest of that stage unranked, so a reconnect
cannot undo a timeout or repeat a payout. If the host goes, a driver
keeps the standings so far on screen until a key press: the room's
scene change waits for it.

A third `rally_net_tests` run drives eight stages with three drivers: a
purchase that stands through a missed Ready and the deadline, a driver
who times out each stage and still starts the next one ranked, a
reconnect in stage three, a tie, the final standings on every device,
no saves, and the standings kept after the host's channel closes.

A driver who leaves the rally but stays in the room is out at once:
neither the stage nor the Service Park waits for them. They get back in
at the first try, from the Room screen or by opening the rally. The
`room` part of `rally_net_tests` checks this through a real room session.

Not yet: a playtest on real devices (see
[local multi-window sessions](../../src/features/PLAN.md#local-multi-window-sessions)).

### Timing and verification

Send a reliable future GO tick with enough lead for three full seconds.
At 60 Hz with GO at tick 780, show 3 at 600, 2 at 660 and 1 at 720. Take
those ticks from the clock the local car is predicted on, which runs ahead
of the host by the driver's own lead. Never hold that clock during the
countdown. Keep networking and input live.
Accept held controls for tick 780 in advance. Gate movement, contacts,
checkpoints and the first clock deduction together before stepping any
car. Every driver's lead follows its own connection, so the host's own
driver has the shortest. Reject stale commands
from a past rally, stage or previous occupant of a slot.

1. Verify the [shared session](../../src/features/PLAN.md#multiplayer-sessions)
   with Town Sweep before introducing rally simulation.
2. Let a stage hold [several cars](#several-cars-first) and confirm solo
   play is unchanged.
3. Run one stage with four virtual clients under uneven latency. Verify
   no motion or clock loss through tick 779, launch on 780, consistent
   contact results and immediate unranked driving for a mid-stage join.
   Let one client miss the loading deadline and check that the grid
   starts without it and it drives unranked.
4. Check that a timeout and late arrival can drive without affecting
   scoring or delaying service. Both must start the next stage ranked.
   Exercise eight stages with purchases, a reconnect and a tie. Verify
   no solo scores are written. Playtest grid advantage, blocking and
   impact corrections on two and four devices.

### Open questions

- **Placement bonus.** Should stage placement add bonus seconds to the
  bank? First playtest without bonuses. Then try a small, separately
  displayed award for finish order among ranked starters. Check whether
  it makes passing worth the risk and whether the leader can buy an
  unbeatable equipment advantage.
- **Handheld host.** Can a handheld host a rally, or only drive in one?
  Measure host frame time with four cars on the handheld before deciding.
