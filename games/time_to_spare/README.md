# Time to Spare

A single-player, top-down rally game against the clock. Each stage has a
different surface; finishing with time to spare earns banked seconds to spend on
tyres for later stages.

The visual and design reference is the code-rendered
[Time to Spare previs](../../../video-toolkit/videos/2026-12-09-time-to-spare/README.md).
The pre-rotated rally car sprite sheet is exported from `video-toolkit`; the
tracks, terrain materials, verges, scenery, tyre marks and spray are drawn in
code.

## Status (Slice 1 — Multi-surface stages)

Eight playable stages across two rounds are in place in `time_to_spare.scene`
(with live stage and tyre cycling for hand playtesting):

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

Driving feel and par-time tuning still need hand playtesting.

From the Pocket Lab root, using the `pl` workflow helper (or running the built
executable directly):

```sh
pl run time_to_spare
./build/windows-native/pocket_lab.exe --headless --scene time_to_spare --frames 60
```

CTest includes `rally_tests` (8-stage geometry and non-overlap checks, the 4×4
terrain-material × tyre handling matrix, localized surface patches,
tyre/stage cycling, restart, autopilot clears on all 8 stages, and timeout) and
`headless_time_to_spare`.

## Controls

| Action | Keyboard | Gamepad |
|---|---|---|
| Steer | Left / Right or A / D | Left Stick or D-Pad Left / Right |
| Accelerate | Up or W | South button (A) or Right Trigger |
| Brake / Reverse | Down or S | East button (B) or Left Trigger |
| Handbrake | Space or Shift | West button (X) or R bumper |
| Swap tyres (Street ↔ Gravel ↔ Mud ↔ Spiked) | T or Tab | L bumper |
| Next stage (1 → … → 8 → 1) | N | North button (Y) |
| Restart stage | R or Enter | Start |

## First Playable Roadmap

- **Slice 1 (built):** Terrain materials (`Tarmac`, `Gravel`, `Mud`, `Ice`,
  `Verge`, `HardBank`), localized surface patch overrides, 4×4 `(material, tyre)`
  handling matrix, surface-derived tracks/spray, and 8 playable stages across
  2 rounds.
- **Slice 2 (next):** Run progression (`Tarmac → Gravel → Ice`), **Time Bank**,
  and **Service Park** shop where banked seconds buy tyres (arcade retry/restart
  on `TIME UP` without soft-lock safety yet).
- **Slice 3:** Race pacing (`3 - 2 - 1 - GO!`, upcoming-corner pace notes) and
  rally audio exported from `video-toolkit/lib/time-to-spare/audio.ts`.
- **Slice 4:** Title screen, economy/timer balance pass, and `handheld-arm64`
  (SDL2) verification.

## Files

- `time_to_spare.h` / `time_to_spare.cpp`: `RallyCourse`, `RallyEffects`,
  `RallyCar`, `RallyStage`, `RallyHud`, 4×4 handling matrix, and registration.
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
