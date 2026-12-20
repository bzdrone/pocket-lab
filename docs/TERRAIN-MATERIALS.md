# Terrain materials: product-line domain requirements

**Status: first-pass domain analysis, not an implementation plan.**
This document analyses terrain materials as a cross-family concern in Pocket
Lab's product line; see the [PLE domain analysis](PLE-DOMAIN.md) for the
framing and terms, [product line scoping](PLE-SCOPING.md) for the games and
candidates that motivate it, [vehicles and seats](VEHICLES-AND-SEATS.md) for
vehicle/foot/aircraft transitions, and
[design principles](DESIGN-PRINCIPLES.md) for reviewing boundaries.

**Time to Spare's ice stage (`games/time_to_spare/`) is the first playable
consumer** of material-driven physics (packed ice, snowbank verge, hard snow
bank, and frozen lake interacting with gravel vs. spiked tyres). **Town Sweep**
(`games/town_sweep/`) exercises passable roads versus impassable blocks without
surface traction tables. Per the [rally plan](../games/time_to_spare/PLAN.md#first-playable),
rally handling and course geometry stay game-owned until a second game,
such as Command Seat or Wheels Up 2D, needs a shared terrain interface.

## Core insight

Surfaces such as **tarmac, gravel, mud, ice, snowbank, rough ground, and
water** are not merely visual themes or separate ad-hoc subsystems: they are
**terrain materials**—a single authoritative world property that drives both
**physics/locomotion** (traction, braking, lateral grip/slip, rolling or
viscous drag, speed caps, bank resistance) and **pathing/navigation**
(passability and traversal edge weights), modulated by the mover's locomotion
kind and equipment.

## Evidence and scope

| Game or reference | Surfaces and movers | Requirement it motivates |
|---|---|---|
| **Time to Spare** (playable ice slice + 2D previs) | Packed ice, snowbank verge, hard outer bank, frozen lake (plus planned tarmac, gravel, mud) × rally car with `street`, `gravel`, `mud`, or `spiked` tyres | Continuous spline/corridor spatial queries; equipment-modulated traction, lateral grip, drag, and surface tracks/spray; zero pathfinding needed. |
| **Town Sweep** (playable Pocket Lab scene) | Paved street grid vs. impassable city blocks × player tank, bot tanks, buggies | Degenerate two-state passability (`road` vs. `blocked`) on a road graph with zero physics-table overhead. |
| **Command Seat** (planned / 2D previs) | Road, grass, rough ground, lunar terrain, water × wheeled, tracked, on-foot soldiers, and aircraft | Shared material authority feeding both unit movement speed/traction and A* traversal costs per mover kind (e.g., cheap roads, slow mud/rough, impassable water for ground units). |
| **Wheels Up 2D** (candidate / 2D previs) | City tarmac, directed road lanes, off-road verge, air-base apron/runway × cars, pedestrians, aircraft (taxi vs. airborne) | Drifting/traction on wheeled surfaces; faction/zone access overlays orthogonal to physical material; airborne altitude layer bypassing ground materials. |
| **Battle Victory** (candidate / 2D previs) | Ground lane vs. flying gunship | Altitude/airborne units ignore ground material resistance while ground vehicles obey surface passability and slope/traction. |
| **Roguelike** (candidate / Rogue 5.4 reference) | Dungeon floor, corridor, rough/hazard/water/ice/impassable tiles × adventurer and monsters on real-time fixed ticks | Tile-based passability, hazard/cost rules, and line-of-sight/occupancy without vehicle tyre physics. |

## Required behaviour of terrain materials

- **TM1 — Material identity separate from spatial representation.** A logical
  terrain material (`tarmac`, `gravel`, `mud`, `ice`, `snowbank`, `rough`,
  `water`, `impassable`, etc.) is queried by world position or graph edge
  independently of how geometry is authored (tile grid, spline/corridor,
  overlapping region layers, or road graph).
- **TM2 — Mover and equipment interaction.** Material response is a function of
  `(material, mover/equipment profile)`, not one global scalar. The same mud or
  ice patch yields different grip and speed for `gravel` vs. `spiked` tyres,
  for tracked vs. wheeled vs. on-foot units, or for an airborne unit that
  bypasses ground materials altogether.
- **TM3 — Physics and locomotion effects.** Where surface physics is enabled,
  the queried material supplies physical parameters (acceleration/traction,
  braking deceleration, lateral grip/slip decay, rolling/viscous drag, speed
  cap, and verge/bank boundary resistance) on fixed simulation ticks. Games
  without surface physics (such as Town Sweep or a simple roguelike) query only
  passability and optional discrete costs.
- **TM4 — Pathing and navigation consistency (DRY).** Path planners (A\*,
  Dijkstra maps, road graphs, tile grids) derive edge passability and traversal
  costs from the same authoritative terrain material and mover/equipment profile
  used by physics, rather than maintaining a separate cost table that drifts
  out of sync. Edge weights must preserve heuristic admissibility: if a paved
  road or boosted surface makes an edge cheaper than its geometric length, the
  planner must either scale the heuristic by the minimum possible cost factor
  or use Dijkstra (see the [kit navigation plan](../src/features/PLAN.md#navigation-and-steering)).
- **TM5 — Presentation and audio as derived views.** Surface visuals, tyre
  tracks, dust/mud/snow spray, and surface audio (crunch, squeal, stud chatter,
  ice hiss) observe the same authoritative material query and slip state without
  redefining surface geometry or advancing simulation time.
- **TM6 — Dynamic overrides and invalidation (optional).** Static authored
  terrain is the baseline. Games that mutate surfaces at runtime (craters,
  destructible bridges, oil/ice slicks, weather, or rutting) update the single
  material authority and mark affected navigation regions/edges dirty for
  re-evaluation or path invalidation.
- **TM7 — Configuration, simplicity, and compatibility.** Validate material
  identifiers and mover/equipment lookup tables at configuration or load time
  where possible. A game that needs only passable roads and blocked walls must
  not have to configure traction, slip, or drag tables. Preserving Town Sweep's
  pinned headless runs and Time to Spare's ice-stage behaviour is required when
  a shared kit interface is later introduced.

## Variability and binding time

| Variation point | Choices and constraints | When bound |
|---|---|---|
| Spatial source | Tile grid, spline/corridor (`IceCourse`), layered shapes/regions, or road-graph edges. | Game authors level/scene geometry; queried at runtime. |
| Material catalogue | Binary (`passable` / `blocked`) or named materials (`tarmac`, `gravel`, `mud`, `ice`, `snowbank`, `rough`, `water`). | Game defines or selects materials; loaded per stage/level. |
| Mover / equipment profile | Locomotion class (`wheeled`, `tracked`, `foot`, `airborne`) and/or fitted equipment (`street`, `gravel`, `mud`, `spiked` tyres). | Unit/vehicle definition sets class; equipment may change at runtime (service park, toggle, boarding). |
| Physics coupling | None (passability only), speed multiplier/drag, or full traction + lateral grip/drift model. | Game enables surface physics; simulation applies per tick. |
| Pathing coupling | None (player-only rally), unweighted road graph, or material-weighted graph/grid with per-profile costs. | Game enables navigation; graph weights build/update from materials. |
| Altitude / bypass | Ground-bound or altitude-layered (airborne clears ground materials; landing/taxi obeys surface). | Unit locomotion state (`grounded` vs. `airborne`) at runtime. |
| Mutability | Static authored terrain vs. runtime dynamic overrides with dirty-region nav invalidation. | Game enables runtime terrain changes; events mutate at runtime. |
| Derived FX / audio | None, surface tracks/spray, surface audio cues; all read-only against simulation state. | Presentation/audio layer observes material and slip each frame/tick. |

## Platform boundary (engine, kit, game)

- **Engine:** fixed simulation ticks, collision bodies/shapes, drawing
  primitives, and audio playback. Knows nothing about tarmac, mud, or tyres.
- **Kit (future shared interface once a 2nd consumer needs it):** a spatial
  material query (`sample_material(pos)` / material ID + query adapter) and a
  navigation cost bridge connecting terrain materials + mover profiles to
  `NavGraph` edge weights and dirty invalidation—kept orthogonal to faction/zone
  access rules (such as Wheels Up 2D's base gate restrictions).
- **Game:** the concrete material list, physical tuning tables (`TyreSpec` or
  unit traction tables), course/map geometry, dynamic surface rules, and visual/
  audio rendering.

## Checks that would demonstrate the boundary

1. **Single authority across physics and pathing:** place a mud patch across
   one road branch in a test map and verify that both (a) a wheeled unit's
   physical speed/traction drops on that patch and (b) A\* routes around it when
   an alternate tarmac route has lower total time/cost, while a tracked or
   mud-equipped unit still takes it.
2. **Multiple spatial backends behind one query:** verify both a `TileGrid`
   map and a `CorridorSpline` stage answer point material queries through the
   same contract without duplicating vehicle physics code.
3. **Airborne bypass:** verify a unit transitions from tarmac taxiing (subject
   to surface traction) to airborne flight (ignoring mud, ice, and water below).
4. **Zero-overhead simple consumer:** verify Town Sweep continues to run on its
   road graph with no surface traction or drag configuration.
