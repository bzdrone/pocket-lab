# Time to Spare

A single-player, top-down rally game against the clock. Each stage has a
different surface; finishing with time to spare earns banked seconds to spend on
tyres for later stages.

The visual and design reference is the code-rendered
[Time to Spare previs](https://github.com/bzdrone/video-toolkit/blob/main/videos/2026-12-09-time-to-spare/README.md).
The pre-rotated rally car sprite sheet is exported from `video-toolkit`; the
tracks, terrain materials, verges, scenery, tyre marks and spray are drawn in
code.

## The rally (Slices 1–2)

Start on Street tyres and drive eight stages in order across two rounds. Cross
every checkpoint in order and finish before the clock hits zero. Each checkpoint
adds 2.0 s to the clock. They sit about 1,500 units apart, so each Round 1
sprint has one and each long Round 2 stage has five or six. Each clear deposits
its remaining time, rounded to a tenth of a second, in the **Time Bank**. Between stages
the **Service Park** lets you buy and fit tyres (Gravel 4.0 s, Mud 5.0 s, Spiked
6.0 s) or fit an engine upgrade (10.0 s, +15% forward acceleration). Bought
gear stays owned for the run. Select the fitted engine upgrade in Service Park
to remove it (no refund); select it again to refit it for free. Refitting owned
tyres is free too. You can always continue without buying anything.

A run starts with **3 retries**. On `TIME UP`, a retry restarts the current
stage with your existing bank and equipment; restarting mid-stage spends one
too. `TIME UP` with no retries left ends the run as a **DNF**, which records
and reports a score like a finish. Back to the lab menu (or quit when launched
directly) abandons the run without a record. The results screen shows the
local **Top 10**: finishes rank first, by the time you have left **after**
purchases, then DNFs by the stage reached and then the bank (shown as
`DNF S5  +12.3S`). Equal scores favour the earlier run. A recorded run
(finish or DNF) consumes the next daily run number even below the Top 10; the
results always show your placement. There
are no initials or sign-in: records are labelled like `10 DEC #3`, or `RUN #3`
if the clock is unavailable or reports a date before 2020. Abandoned runs do
not write records.

The score is one integer, ruleset 1 on the public board: stages cleared × 100,000
plus the bank in deciseconds (capped at an hour, 36,000), so a finish ranges
800,000–836,000. The file is `time_to_spare-2` in Pocket Lab's user save
directory (or `--save-dir DIR`; the handheld launcher supplies its own save
directory). An older `time_to_spare` file holds records from before DNFs and is
no longer read.
Do not run two writers against the same save directory simultaneously.
Headless runs keep any completed result in memory only. A signed-in finish or
DNF also queues that score for the public online leaderboard; the results
screen shows its posting status and your online best if accepted. Runs while
signed out are never uploaded later. Ruleset 1 is the game's work-in-progress
ruleset and changes in place until released. A signed-in Windows finish posted
to the development board on 2026-12-12; DNFs are tested only locally.
The `RallyStage` settings `retries` and `checkpoint_bonus`, and the
`RallyCourse` setting `checkpoint_spacing`, are part of the ruleset. When
modifying the stock course or these settings, set `report_online = false` to
keep those scores out of the public ruleset. See
[local leaderboard requirements](../../docs/LEADERBOARDS.md) and
[online submission](../../docs/ONLINE.md#time-to-spare-submission).

The stage routes are defined by the `time_to_spare.scene` course:

### Round 1 — Sprint stages

1. **Stage 1 · Tarmac** (18 s par) — village sweepers, dashed center line, kerbs
   and cottages; `Street` tyres hook up cleanly.
2. **Stage 2 · Gravel** (20 s par) — pine forest S-bends and twin ruts;
   `Gravel` tyres carve cleanly while `Street` slides wide.
3. **Stage 3 · Mud** (21 s par) — bog woods, deep ruts, and standing puddles
   with higher rolling drag; `Mud` tyres pull cleanly while `Street` bogs
   down.
4. **Stage 4 · Ice** (22 s par) — mountain switchbacks onto a frozen lake;
   `Spiked` tyres bite while other compounds slide into snowbanks.

### Round 2 — Long technical stages (~2x length, hairpins & S-sections)

5. **Stage 5 · Tarmac 2** (40 s par) — long alpine village route with
   S-chicanes and double hairpins.
6. **Stage 6 · Gravel 2** (44 s par) — long timber canyon with stacked
   hairpins and switchback S-bends.
7. **Stage 7 · Mud 2** (46 s par) — long peatland course with deep
   switchbacks and S-chicanes.
8. **Stage 8 · Ice 2** (48 s par) — long glacier hairpin climbs leading onto
   an expanded frozen lake.

Driving feel, shop prices, and par times still need hand playtesting.

From the Pocket Lab root, using the `pl` workflow helper (or running the built
executable directly):

```sh
pl run time_to_spare
./build/windows-native/pocket_lab.exe --headless --scene time_to_spare --frames 60
```

CTest covers course geometry, checkpoint spacing and boosts, handling, a
complete eight-stage run with purchases and retries, a DNF after the retries
run out, submission of finishes and DNFs only, and leaderboard persistence,
ranking, and recovery from bad saves.

## Controls

| Action | Keyboard | Gamepad |
|---|---|---|
| Steer | Left / Right or A / D | Left Stick or D-Pad Left / Right |
| Accelerate | Up or W | South button (A) or Right Trigger |
| Brake / Reverse | Down or S | East button (B) or Left Trigger |
| Handbrake | Space or Shift | West button (X) or R bumper |
| Restart / retry the stage, or start fresh from the results | R or Enter | Start |
| Move in Service Park | Up / Down | D-Pad Up / Down |
| Select in Service Park | Space or Enter | South button (A) |

**Touch or pen:** Start a swipe anywhere on the race view. Swipe up for
throttle, down to brake (keep holding to reverse), and left or right to steer.
Swipe diagonally to steer while accelerating or braking. The farther you move
from where you touched, the stronger the input. Hold there to keep driving;
lift to coast. There’s no touch handbrake yet. To try a local web build on a
tablet, run `scripts/pl run web time_to_spare --lan --no-open` and open the
printed **on this network** link on the tablet.

Tap Service Park rows to select them, or tap the Time Up or results screen to
retry or start a new run. For playtesting, copy the scene and set
`practice = true` on its `RallyStage` node. Practice restores live
`T` / L bumper tyre cycling and `N` / North button stage skipping; practice
clears never bank time or submit records.

## First Playable Roadmap

- **Slice 1 (built):** Terrain materials (`Tarmac`, `Gravel`, `Mud`, `Ice`,
  `Verge`, `HardBank`), localized surface patch overrides, 4×4 `(material, tyre)`
  handling matrix, surface-derived tracks/spray, and 8 playable stages across
  2 rounds.
- **Slice 2 (built):** Stage 1 → 8 progression, Time Bank, Service Park,
  checkpoint time boosts, limited retries with DNF results, and the local
  Top 10 on the results screen.

See the [game plan](PLAN.md#first-playable) for the remaining slices and
the [multiplayer proposal](PLAN.md#multiplayer) for four-player racing.

## Files

- `time_to_spare.h` / `time_to_spare.cpp`: `RallyCourse`, `RallyEffects`,
  `RallyCar` and its per-tick `RallyInput`, `RallyCamera`, `RallyStage` with
  a `RallyDriver` per car slot, `RallyHud`, 4×4 handling matrix, and
  registration.
- `rally_autopilot.cpp`: `RallyAutopilot`, which plays the local driver
  with `--autoplay` by pressing the player's own actions.
- `rally_net.cpp` (declared in `src/game/rally_net.h`): `RallyServer`,
  `RallyClient` and `RallyNetSession`, a networked eight-stage rally for up to four
  drivers in a room.
- `scenes/time_to_spare.scene`: multi-surface rally scene, copied into the
  executable's `scenes/` folder at build time.
- `../../assets/sprites/time-to-spare-car-40.png`: 32-heading × 2-row
  pre-rotated rally car sprite sheet (see `assets/sprites/README.md`).
- `game.conf` and `game.yaml`: empty runtime feature selection (rally rules and
  terrain-material handling stay in `games/time_to_spare/` until a second game
  shares them). Generate the YAML feature list with:

  ```sh
  python3 scripts/sync_game_features.py games/time_to_spare
  ```

  Runtime feature loading is not implemented.
