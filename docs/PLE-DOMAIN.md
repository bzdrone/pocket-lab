# Product line engineering (PLE) domain: real-time 2D games

**Status: draft.** Pocket Lab is being built as a small software product
line: a shared platform (the engine and the kit) and a family of games
built on it. This file is the product line's **domain analysis** in
product line engineering (PLE) terms: the scope of the family of games,
what they have in common, what varies, and the feature model that
records it. Start here for the framing and the terms used across the
repository.

**"Domain" in Pocket Lab means the PLE domain:** the family of games the
platform serves. It does not mean a domain-driven design (DDD) model or
just a subject area. A "domain analysis" elsewhere in `docs/` analyses
one area of that family, such as weapons or vehicles.

The analysis is done by the agent from the current code and public,
general knowledge of the genre; the user steers it (accepting, rejecting
or redirecting at a high level).

**Sources rule (decided 2026-12-01):** the analysis uses only public,
genre-level knowledge. It does not ask for, use or record specifics from
commercial games the user has worked on (their designs, numbers, code or
internal practices); the games here are original.

The [project plan](../PLAN.md) sets the order of work and links to
engine, kit and game decisions. [Product line scoping](PLE-SCOPING.md) maps games
and reference projects (drivers) to candidate platform features and
game-owned policy.
Focused analyses of single areas: [weapons](WEAPONS.md),
[vehicles and seats](VEHICLES-AND-SEATS.md),
[terrain materials](TERRAIN-MATERIALS.md), and
[leaderboards](LEADERBOARDS.md). System designs are
reviewed against the [design principles](DESIGN-PRINCIPLES.md).

## Terms

Pocket Lab has everyday names and PLE names for the same parts; see
"Which terms when" below.

| Pocket Lab term | PLE term | Scope |
|---|---|---|
| **Engine** | Part of the shared platform | Lower-level services such as physics, input, rendering, and scene loading. |
| **Kit** | Domain-specific part of the shared platform | Reusable gameplay features such as vehicle combat, teams, and controller interfaces. |
| **Game** | Application or product | A playable title such as Town Sweep, with its own rules, bot behavior, scenes, and tuning. |

In PLE terms, the **platform** is the engine and kit together. The
**domain** is the family of games they serve. **Domain engineering**
builds the shared platform, and **application engineering** builds a
game using it. For example, the engine supplies physics, the kit applies
vehicle commands, and Town Sweep decides where its bots drive.

- **Feature:** a capability a game can have. It is *shared* (every game
  has it), *optional*, one of several *alternatives*, or an *or* group
  (one or more).
- **Variation point / binding time:** where a choice is made, and when:
  at build time (CMake), load time (scene files, manifests) or run time.
- **Commonality and variability analysis:** sorting what is the same
  across the family from what varies. This document is that analysis.
- **Scoping:** deciding which games are in the product line, what
  belongs in the shared platform, and what stays in a single game. The
  games, candidates and reference projects that inform those decisions
  are called *drivers* (see [PLE-SCOPING.md](PLE-SCOPING.md)).

**Which terms when.** Formal PLE terms belong to **planning and slice
design** — scoping the product line, comparing games, checking where a
boundary goes, and deciding variation points and binding times (for
example, analysing a powerup in `WEAPONS.md` as `Single` +
`TimedModifier` versus `RuleDrivenEquip` or `IndependentMounts`).

The switch happens at the **handoff from slice design to
implementation**. The moment a slice is ready to plan and build, drop
the PLE labels and switch to plain **game-dev and player terms**:
**engine**, **kit** and **game**, plus ordinary words like weapon,
mount, fire-rate boost, powerup, rapid fire, and triple shot. Use those
plain terms in implementation plans, C++ types and methods, comments,
scene and game files, commit messages, and docs for game authors. A
game's author or player should never have to learn PLE vocabulary to
use the kit.

This boundary became explicit when moving Town Sweep's rapid-fire
powerup from `WEAPONS.md` into its implementation plan: formal terms
settled *what* the slice tests (modifying a gun's fire rate without
swapping weapons or adding inventory), and then the implementation plan
translated straight into game-dev and player language (a tank gun, a
rapid-fire powerup on the road, a HUD countdown). Loose use of the
near-synonyms (domain for shared kit work, application for a game) is
still fine; don't rewrite one into the other just for consistency.

## Scope

**In:** small real-time 2D games in three families, targeting the
handheld, Chromebook and web:

- **Combined arms:** units fight over terrain; vehicle movement, teams,
  and battlefield objectives matter. Members: Town Sweep (fixed camera,
  waves), Command Seat (following camera, orders and economy), Battle
  Victory (side-scrolling battlefield), and candidate Wheels Up 2D
  (following camera with lead/zoom, vehicle-to-foot-to-aircraft handoff,
  road-lane pursuit). Including Wheels Up 2D stretches the shared
  platform to unarmed vehicles, boarding, altitude layers, and
  zone-restricted road graphs without creating a separate unrelated
  domain family.
- **Roguelike-style dungeon games:** an adventurer explores a dungeon,
  encounters monsters, and acquires and uses items over a run. Rogue 5.4
  is the behavioural reference. A Pocket Lab adaptation would use the same real-time simulation as
  the other games; it would port mechanics, not Rogue's turn scheduler.
  No such game is implemented here.
- **Racing:** Time to Spare is a single-player rally against the clock,
  with changing surfaces and equipment bought using saved time. Its first
  playable ice-stage slice (`games/time_to_spare/`) is in place; its
  surfaces (`tarmac`, `gravel`, `mud`, `ice`, snowbank) motivate terrain
  materials as a cross-family platform concern, while rally handling,
  stage rules, and progression remain game-owned until another consumer
  supports sharing them.

**Out:** turn-based simulation, standalone platformers outside these
families, and 3D games.

## Commonality and variability in the combat-oriented families

| Concern | Combined-arms examples | Roguelike example |
|---|---|---|
| Simulation | Real-time, fixed simulation ticks | Same clock; movement and attacks don't wait for a player turn |
| Space | Continuous movement on authored terrain, sometimes along roads | Tile occupancy is an option on authored or generated levels; it does not imply turn-based play |
| Actors | Players, bots, mobile vehicles, and fixed turret vehicles | Adventurer and monsters can be on opposing teams without a player record per monster |
| Combat | Aim and fire; projectiles can resolve on later ticks | Melee, ranged attacks and throws; action timing is tuned for real-time play |
| Equipment | Fixed guns, slots, independent mounts, or temporary rewards | Carry an item, wield one, or throw one from the pack; wielding can be blocked |
| Progress | Match goals, waves, lives or respawns | Dungeon depth and run goals; death can end the run |

Teams are common to combat in these two families. **Terrain materials**
(`tarmac`, `gravel`, `mud`, `ice`, `rough`, `water`) span all three
families, driving passability, pathing costs, and surface physics
according to each game and mover/equipment profile. Other candidates for
sharing include action intent, equipment definition versus instance
state, combat results, and acquiring items or rewards. All three families
use the same simulation clock but need not share movement, dungeon
generation, or battlefield rules; racing does not require combat.

## Teams and stationary vehicles

- **Teams describe combat affiliation.** A solo adventurer and the
  monsters can belong to opposing teams just as player and bot units do
  in Town Sweep. An actor can have a team without a persistent player
  record, vehicle occupant, or team score. A team isn't a requirement
  for scenery or items. The kit uses affiliation for targeting and hit
  attribution; each game chooses policies such as friendly fire and
  whether to show team scores or colours.
- **A standalone turret is a stationary vehicle.** Its base does not
  translate or follow routes. Its weapon can still aim and fire. It
  uses the same vehicle combat rules for teams, health, targeting,
  weapons and damage as a mobile vehicle, without needing a driver or
  movement controller. A **turret mount** is different: it is the
  aiming part on a vehicle, mobile or stationary, not a separate unit.

## Commonality and variability: the first two combined-arms games

| | Town Sweep | Command Seat |
|---|---|---|
| Camera | Fixed | Follow |
| Control | DirectDrive | PointSelect |
| Terrain | flat: road, building, plaza | road, grass, rough, water…; Elevation on |
| AI | RoamRoads | MoveToOrders via Navigation |
| Rules | Score, Lives, Health, Waves | Economy (harvest, build), bases |
| Win | WavesCleared | BaseDestroyed |
| Extra | — | FogOfWar, Radar |

Both are top-down, with terrain crossed by roads; the town is flat
terrain where everything off-road is impassable.

**The kit never depends on a game.** Dependencies point one way: games
use the engine and kit, and nothing in `src/engine/`, `src/platform/` or
`src/features/` includes or names a game's code. Only the launcher
(`src/game/`) and the build register games. When shared code needs
something from a game, the game supplies it through a setting, a node
property or an interface the kit defines.

**Domain or application, from the current code** (first pass). Anything
in two minds stays in its own game until a second game needs it.

| Domain (both games) | Town Sweep only | Command Seat only |
|---|---|---|
| `Vehicle` (heading, sprite columns, drives the way it faces) | `Waves` / `Wave` / `Spawn` (moved into Town Sweep's code) | Point-and-select orders |
| Turrets, `Bullet`, `Explosion`, health, damage | Road-roaming choice of destination | Follow camera with limits |
| Teams | Fixed camera setup | Off-road movement costs |
| Terrain with a road layer | "TOWN CLEAR" text (now a `Match` property) | Radar, fog of war, economy (later) |
| `Match`, `Score`, `Lives`, win conditions, instancing unit scenes, `HudStatus` (a game's own HUD status line) | | |
| Path planning and path following (bots) | | |

**The game chooses move locations and targets.** The kit carries out
those orders across simulation ticks. It plans and follows paths, steers,
aims, and decides when to fire at the assigned target. Games supply the
graph and movement costs and can issue a new order when their rules call
for it. See "Navigation" below.

**Firing policy belongs mostly in the kit.** Given a target, the kit
should make the routine firing decision using range, line of sight,
aim alignment, reload state, and ammo conservation where ammo is modeled.
A game can set higher-level intent, such as hold fire, or tune the kit's
policy if its rules call for it. The exact ammo conservation policy is
open. Line-of-sight and ammo-aware firing are future work.

**References across game and kit code.** Keep raw pointers and references
to the immediate call. If a game needs to refer to an object across ticks
or inside a suspended event handler, store an ID, a handle, or a weak
reference and resolve it when needed. The lookup must be able to report
that the object is gone. A bot's target order is the first use case. If
the target disappears, the kit can report a lost target and the game can
choose another. The representation is open. If IDs or slots are reused,
a generation or equivalent check should keep an old reference from
resolving to a new object.

Undecided: spawning
(Command Seat's factories produce units, close to `Spawn`).

## Weapons and pickups

[Weapons: product-line domain requirements](WEAPONS.md) records the
common firing contract, variation points and binding times, and the
reference games that motivate them. Equipping a different weapon,
selecting one already carried, and temporarily modifying a weapon are
separate operations. The kit executes the selected behaviour; the game
chooses when equipment or rewards are granted. A shot keeps the weapon
and source it had when fired, even if the unit switches before impact.

Town Sweep uses single-mount vehicle guns with no ammo inventory,
exercising both a timed fire-rate modifier (rapid fire) and temporary
rule-driven weapon equipping (triple shot with spread), alongside a
health-repair powerup, covered in `tests/combat_tests.cpp`.

## HUD and on-screen text

What games in the genre show, by kind:

| Kind | Examples | Pocket Lab today |
|---|---|---|
| **Status** (persistent readouts) | health, armour, ammo, fuel, lives, score, resources, tickets, team scores, timer, round | SCORE, LIVES, health bar, WAVE n/m |
| **Objective** (the current goal) | "Destroy the enemy base", "Hold B", "Survive 3:00", "2/3 points" | none (waves are an implied objective) |
| **Prompt** (instructions, hints) | "Press E to enter vehicle", tutorial steps, control hints, "Tap to respawn" | "R OR TAP TO PLAY AGAIN", "F1 SHAPES" |
| **Announcement** (big, transient, centred) | "WAVE 2", "ROUND START", "VICTORY", "OVERTIME" | the `Match` banner |
| **Feed** (stacked, transient events) | **kill feed** (very common), "Flag captured", "+100", medals | none |
| **Alert** (urgent) | "Missile lock", "Low fuel", "Base under attack", "Return to the battle area: 5" | none |
| **World labels** (anchored in the world) | name tags, health pips, waypoints, objective markers, damage numbers | enemy health pips, spawn markers |
| **Screens** (modal) | pre-match, respawn timer, pause, leaderboard, end-of-match results | opt-in `PauseMenu` and the end state (banner, score, restart prompt) |
| **Debug** | FPS, collision shapes, input readouts | F1 shapes, the input scene's readout |

**Axes that group them:**

1. **Lifetime:** persistent (status, objective), transient (announcement,
   feed, alert) or modal (screens).
2. **Anchor:** a fixed screen region, the screen centre, or the world.
3. **Scope:** the player, the team or the match.
4. **Urgency:** info, warning or critical (colour, sound, interruption).
5. **Input-dependence:** prompts name the control for the active input
   scheme ("R or tap", "press A"). This ties prompts to the Input
   feature; today's hard-coded "R OR TAP TO PLAY AGAIN" will be wrong on
   the handheld.

**Proposed domain model:**

- **Status:** slots of persistent readouts, each with a scope.
- **Objective:** one current goal, with optional progress.
- **Prompt:** text built from action names and the active input scheme.
- **Message:** transient text with a style: announcement (centre), feed
  (stacked) or alert (urgent).
- **World labels:** drawn by the units themselves (as the health pips
  are).
- **Screens and debug:** outside the in-game HUD.

The domain owns the kinds, their layout and behaviour; features and
applications publish into them (Town Sweep's waves publish a status
entry "WAVE 2/4", an announcement "WAVE 2" and an objective "Clear all
waves"); each application chooses which kinds it shows and its layout
(smaller screens on the handheld). Only the kinds a game uses get built.

**Kill feed.** Structured, not free text: attacker, cause (often an
icon), victim, sometimes modifiers (assist, vehicle kill, team kill);
names in team colours; a few short-lived lines in a corner. It needs:

- **Damage attribution:** vehicle hits and `unit_destroyed` events
  record attacker, team, cause, and fire-time `weapon_id`.
- **A domain event** `unit_destroyed(victim, attacker, cause)` already
  drives Score and Town Sweep's wave tracking. A future feed can add a
  line from the same event; end-screen statistics can count it per team.

## Players, soldiers and vehicles

This participant model is for combined arms. The first-pass analysis of
[vehicle-enabled shooters](VEHICLES-AND-SEATS.md) covers seats,
control assignments, and multiplayer. Network play is a design target,
not part of the current Pocket Lab build.

- **Player:** a match participant with identity, team and statistics,
  separate from the body they control. A bot may be a participant; an
  autonomous turret or dungeon monster need not have a player record.
- **Controller:** a source of command intent (local human, remote human,
  or bot). All use the same gameplay rules; in a network session the
  server, not the controller, decides the outcome.
- **Control context:** on foot, a vehicle assignment, or none (such as
  waiting to respawn). A vehicle assignment can be implicit in a
  vehicle-only game or granted by a seat. Multiple participants can
  control different parts of one vehicle at the same time.
- **Seat:** grants particular controls: drive, aim and fire a mount,
  both, or neither. The gunner seat in a stationary turret works like
  the one in a tank: the seat grants control and the mount keeps its
  weapon state. Empty seats do not need fake occupants for automation.

Body code applies commands; controller code supplies intent. Town
Sweep already separates those roles, but each vehicle currently has one
controller and no enterable seats. Multiplayer should use the same
command semantics rather than a parallel set of combat rules.

**Variation points (games differ here):**

| Variation | Options | Town Sweep | Command Seat | Wheels Up 2D |
|---|---|---|---|---|
| Soldiers on foot | yes / no (vehicle-only) | no: the soldier is implicit in the tank | yes | yes |
| Enter and exit vehicles | yes / no | no | yes | yes (car ↔ foot ↔ aircraft) |
| Seats per vehicle | combined seat / separate driver and gunner / passengers | implicit drive and fire, no seat transitions | to decide | driver/pilot (unarmed vehicles allowed) |
| Vehicle destroyed with occupants | occupants die / eject | die | to decide | to decide |
| Respawn | lives / timer / team tickets / none | lives (player); none (wave enemies) | to decide | to decide |
| Spawn location | fixed start / spawn points / base or vehicle | fixed start | base | fixed start / world vehicles |
| Orders to other players | none / commander orders bots | none | yes (point-and-select) | none (AI traffic and pursuers) |
| Players per team | 1 human + bots / several humans | 1 human vs bots | 1 human + bots | 1 human vs police/MP/civilian factions |
| Vehicle collision | blocked by teammates, pass through opponents / blocked by everyone | teammates only (built) | to decide | blocked by world and vehicles (airborne clears ground) |
| Who collects pickups | the human's body / any teammate | the human's body (built) | to decide | n/a (interact to board vehicles) |

In Town Sweep the attacking buggies and tanks become bot players in
vehicles with no respawn, and the player's tank is a human player whose
soldier never leaves it.

## Terrain materials

[Terrain materials: product-line domain requirements](TERRAIN-MATERIALS.md)
records the cross-family contract for surfaces such as `tarmac`, `gravel`,
`mud`, `ice`, `snowbank`, `rough`, and `water`:

- **One authoritative surface source:** physics/locomotion, pathfinding,
  and derived surface visuals/audio read the same terrain-material truth
  rather than maintaining separate cost grids and grip maps.
- **Modulated by mover and equipment:** material response depends on both
  the surface and the unit's locomotion class or fitted gear (e.g., gravel
  vs. spiked tyres on ice in Time to Spare; wheeled vs. tracked vs. foot
  on mud/rough in Command Seat; airborne units bypassing ground materials
  while flying in Wheels Up 2D and Battle Victory).
- **Independent of spatial storage:** tile grids, corridor splines
  (`IceCourse`), overlapping regions, and road graphs can all answer the
  same point or edge material queries. Games without surface traction
  (such as Town Sweep) pay no configuration cost for physics tables.

## Leaderboards and local run records

[Leaderboards: product-line domain requirements](LEADERBOARDS.md) records the
cross-family contract for persistent local high scores and run histories:

- **Zero-friction identity:** entries identify runs automatically by calendar
  date and per-day run counter (`day + month + daily #`, with a clean fallback
  when a handheld lacks a synced clock) instead of forcing arcade initial entry.
- **Game-owned rules and formatting:** games decide what qualifies (such as
  beating Stage 8 with accumulated extra time in Time to Spare, vs. any finished
  run in Town Sweep or a roguelike) and how the canonical metric displays.
- **Isolated, crash-safe saves:** persistence stays behind the platform save
  path outside deployed binaries/assets (`pl copy` never overwrites scores),
  with zero overhead and test isolation for scenes that do not use it.

## Navigation

For the combined-arms games, **path planning** (finding a route) and
**path following** (driving or walking it) are candidate shared features.
A roguelike can use tile-based planning without continuous steering.

- **Planning:** a search such as A* over a graph built from the terrain:
  the tile grid with movement costs derived from terrain materials per unit
  or equipment profile, the road graph, or both (roads as cheap edges).
  Material costs used by pathing should stay consistent with surface physics
  (using an admissible heuristic or Dijkstra whenever an edge is cheaper
  than its geometric length). Results are a list of waypoints.
- **Following:** a controller-side behaviour that turns waypoints into
  the same per-tick commands a human produces (turn, drive): steer
  towards the next waypoint, slow for corners, arrive and stop, and
  re-plan when blocked. Because it outputs commands, a bot drives the
  same vehicle body a human does (see "Players, soldiers and vehicles").
- **Game orders:** a game can give a bot a move location, a target, or
  both. Town Sweep can pick a road junction to move to and a player to
  target. Command Seat can translate the commander's selections into
  orders. The kit continues executing each order across ticks and can
  report outcomes such as arrival, a blocked path, or a lost target so
  the game can decide what to do next.

### Bot goals and movement orders

A **profile** sets how a driver observes, chooses and revisits a goal.
A **tactic** selects a destination and how long to commit to it.
Navigation plans a path to that point. Following and steering depend on
the kind of vehicle. These choices vary independently.

| Tactical goal | Decision made by the game | Movement and completion |
|---|---|---|
| Pursue | Estimate where the target will be after a short delay | Move there, reconsider on a timer |
| Intercept | Pick a crossing where the driver's arrival time overlaps the target's predicted arrival | Announce the move, drive through, then reassess even if the target turns away |
| Block | Choose a point that closes part of the predicted route | Approach and hold briefly, then release |
| Hold | Decide what ends the wait | Remain stopped until the decision changes |

Town Sweep already chooses flank, intercept and standoff destinations.
Its controller issues a `MoveOrder` with a destination and reconsideration
time. Wheels Up uses the shared `RoadGraph` and A* planner with its own
car steering. Its two reserves can reach different crossings depending on
the street the player takes. Timing, advance warnings and the chance to
fool a driver belong to Wheels Up. A generic intercept order would need
agreement on prediction, feasible arrival times and what counts as a
miss across games. Keep those rules local while they differ.

**Variation points:**

| Variation | Options | Town Sweep | Command Seat | Wheels Up 2D |
|---|---|---|---|---|
| Graph | road graph / tile grid / both | road graph | tile grid with cheap roads | road graph (directed lanes + apron/runway; airborne bypasses ground) |
| Costs | per tile type, per unit kind (soldier vs vehicle) | roads only (off-road impassable) | per tile type and unit kind | per faction/zone (e.g. police stop at base gate; MP inside base; traffic in lanes) |
| Vehicle movement | turn-then-drive (tanks) / free (soldiers) | turn-then-drive | both | non-holonomic cars/jeeps (turn radius, drift), pivot and walk on foot, taxi/takeoff/banked flight |
| Avoidance | none / avoid other units / formations | avoid other units | avoid; formations later | lane traffic yielding, spacing between pursuers |
| Re-planning | on block / on timer / when the goal moves | on block | on block and when the goal moves | on block, moving target (pursuit), and zone boundaries |

## Feature model (first draft)

The families below describe scope, not runtime manifest switches.
Real-time fixed ticks are common to all. A tile step is a movement
choice, not a simulation clock.

```
Pocket Lab game
├── Simulation (shared):         RealTimeFixedTick
├── Session (per game):          Standalone | Multiplayer (or; multiplayer planned)
├── Movement (per game):         Continuous | TileStep
├── TerrainMaterials (optional, cross-family): see TERRAIN-MATERIALS.md
│   ├── Spatial source (alt):    TileGrid | CorridorSpline | RegionLayers | RoadGraph
│   ├── Effects (or):            Passability | PathingCost | SurfacePhysics | SurfaceFX
│   ├── ModulatedBy (or):        MoverKind | Equipment
│   └── DynamicOverrides (opt):  runtime surface changes + nav invalidation
├── Leaderboards (optional, cross-family): see LEADERBOARDS.md
│   ├── Ordering (alt):          HigherIsBetter | LowerIsBetter
│   ├── Identity (alt):          AutoDateRunCount | CustomTag
│   └── View (optional):         Overlay720x480 | EndScreenSummary
├── Combat (optional):
│   ├── Teams (shared for combat): affiliation for targeting and attribution
│   └── Equipment:              see WEAPONS.md
├── CombinedArms (family)
│   └── Battlefield features:   see detail below
├── Roguelike (family)
│   ├── Dungeon:                 tiles, occupancy, levels or floors
│   ├── Layout source:           Authored | Generated (or both)
│   ├── Loot (optional):         Carry | Wield | Use | Throw (or)
│   └── Run rules:                progression, death and completion
└── Racing (family)
    └── Rally:                   stages, TerrainMaterials (SurfacePhysics + equipment grip),
                                 clock, equipment, and local run leaderboard (8-stage run,
                                 Time Bank, and Service Park playable)
```

### Combined-arms detail

Features marked shared here are shared candidates within combined arms,
not requirements imposed on roguelikes.

```
Combined-arms game
├── View (alternative):          SideOn | TopDown
├── Camera (alternative):        Fixed | Follow (optional Lead, Zoom)
├── Platform (build time):       Native | Web | Handheld
├── Input (or):                  Keyboard | Gamepad | Touch | Pen
├── Control (alternative):       DirectDrive | PointSelect (orders)
├── World
│   ├── Terrain (shared):        TerrainMaterials + spatial layout (passable, move cost, physics, look)
│   ├── Roads (shared):          road layer + road graph (directed lanes, zone/faction costs)
│   ├── Navigation (shared):     path planning (A*) over tile costs and/or
│   │                            the road graph; path following to commands
│   ├── Elevation (optional):    heightmap: slopes, line of sight
│   └── FogOfWar (optional)
├── Players (shared):            team, score, stats, one controller
│   ├── Controller (alternative per player): Human (local or remote) | Bot
│   ├── Control context:         OnFoot | VehicleAssignment (implicit or seat) | None
│   ├── Respawn (alternative):    Lives | Timer | Tickets | None
│   ├── SpawnLocation (or):       FixedStart | SpawnPoints | Base
│   └── Orders (optional):        commander gives orders to bot players
├── Units:                       kind: Soldier | Vehicle | Aircraft;
│   │                            Combat (health, damage)
│   ├── Vehicles:                mobility: Mobile | Stationary (e.g. turret);
│   │                            optional AltitudeLayer for Aircraft (clears ground obstacles)
│   ├── SoldiersOnFoot (optional)
│   ├── Seats (optional):        Driver | Gunner | Combined | Passenger (or)
│   ├── EnterExit (optional):    requires Seats and SoldiersOnFoot
│   ├── OccupantsOnDestroy (alternative): Die | Eject
│   ├── Weapons (optional per unit):
│   │   ├── Firing (shared when armed): intent, mount, cadence, shot effect
│   │   ├── Arrangement (alternative per unit): Single | WeaponSlots | IndependentMounts
│   │   └── Options (or):        RuleDrivenEquip | ManualSlotSelection |
│   │                            TimedModifier | FiniteAmmo | MagazineReload | Heat
│   ├── DamageAttribution (shared): hits record attacker, team, cause, weapon_id
│   └── AI (for Bot controllers): plan and follow paths (shared);
│                                choosing goals: RoamRoads | MoveToOrders | Pursue | Intercept | Block
├── Buildings (optional):        static; Destructible | Capturable |
│                                ProducesUnits (optional, or)
├── Events (shared):             unit_destroyed(victim, attacker, cause)
├── Rules (optional, or):        Match | Score (per team) | Lives |
│                                Health | Waves | Economy
├── WinCondition (alternative):  WavesCleared | BaseDestroyed |
│                                ScoreReached | TimeLimit | Survive
└── HUD
    ├── Status (shared)
    ├── Announcement (shared)
    ├── Prompt (shared):         input-aware control names
    ├── Objective (optional)
    ├── Feed (optional)
    │   └── KillFeed (optional)
    ├── Alert (optional)
    └── Radar (optional)
Constraints: Handheld ⇒ Gamepad; PointSelect ⇒ Pointer ∨ VirtualCursor;
             EnterExit ⇒ Seats ∧ SoldiersOnFoot; Eject ⇒ SoldiersOnFoot;
             Orders ⇒ Bot controllers on the commander's team;
             ManualSlotSelection ⇒ WeaponSlots; MagazineReload ⇒ FiniteAmmo;
             Waves ⇒ WavesCleared; KillFeed ⇒ Teams ∧ DamageAttribution;
             HUD Status needs ≥1 Rules feature;
             PathingCost ∧ SurfacePhysics ⇒ shared TerrainMaterials authority;
             cheaper-than-Euclidean material costs ⇒ admissible heuristic or Dijkstra;
             cross-device replay ⇒ fixed-point real_t
```

## Open in this analysis

- The minimum combined-arms feature set: which features every member
  game must have (to be proposed, then steered by the user).
- Further kinds the user expects: tickets, squad or team panels,
  capture-point state, respawn screens.
- Whether objectives and announcements are one system (an objective
  change announces itself) or separate.
- The short name for the product line (see PLAN.md, "Open").
