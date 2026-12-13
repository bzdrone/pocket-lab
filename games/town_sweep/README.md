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

## Files

| File | Role |
|---|---|
| `town_sweep.cpp` | Tour progression, map composition, road graph, tactical bots, waves and powerups |
| `scenes/townsweep.scene` | Ordered towns and time between them |
| `scenes/towns/old_town.scene` | Original arena and the shared grid, kit nodes, pickups, player tank and HUD |
| `scenes/towns/*.scene` | Art, landmark and wave schedules for Canal District and Main Street USA |
| `scenes/units/buggy.scene` | Instanced enemy buggy (`Player` + `BotController` + `Enemy`) |
| `scenes/units/enemy_tank.scene` | Instanced enemy tank (`Player` + `BotController` + `Enemy`) |
| `game.conf`, `game.yaml` | Kconfig feature selection and generated runtime feature list |
