# Domain analysis: 2D combined-arms games

**Status: draft.** This is Pocket Lab's domain analysis, in product line
engineering (PLE) terms: the scope of the family of games, what they
have in common, what varies, and the feature model that records it. The
analysis is done by the agent from the current code and public, general
knowledge of the genre; the user steers it (accepting, rejecting or
redirecting at a high level).

**Sources rule (decided 2026-12-01):** the analysis uses only public,
genre-level knowledge. It does not ask for, use or record specifics from
commercial games the user has worked on (their designs, numbers, code or
internal practices); the games here are original.

Decisions and the order of work stay in [PLAN.md](PLAN.md) ("Product
line direction").

## Terms

Use **engine**, **kit**, and **game** in everyday Pocket Lab discussions.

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

## Scope

**In:** small 2D games where teams of units (soldiers or characters,
vehicles, aircraft) fight over terrain with roads and buildings, with
scores and a win condition; seen top-down or side-on; played on the
handheld, the Chromebook and the web.

**Members:** Town Sweep (top-down, fixed camera, waves), Command Seat
(top-down, following camera, orders and economy), Battle victory
(side-scrolling battlefield).

**Out:** Leaf Leap (a platformer; it may use the engine, but not the
domain features). Anything 3D.

## Commonality and variability: the two first games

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
| **Screens** (modal) | pre-match, respawn timer, pause, end-of-match results | the end state (banner, score, restart prompt) |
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

- **Damage attribution:** every hit records its attacker, team and cause.
  Today a `Bullet` does not record its shooter.
- **A domain event** `unit_destroyed(victim, attacker, cause)` that any
  feature listens to: the kill feed adds a line; Score awards points by
  the application's rules (today `Enemy` adds its own score); Waves sees
  its enemies go (today it polls the `enemies` group); later, end-screen
  statistics count kills per team.

## Players, soldiers and vehicles

Steered by the user (2026-12-01): a **player** is separate from what it
controls, and humans and NPCs follow the same rules.

- **Player:** a participant that lasts the whole match: team, name,
  score and statistics, and a controller. Every combatant is a player,
  including NPCs; an NPC is simply a player with a bot controller.
- **Controller** (one per player): **human** (local input; later a
  remote human over the network) or **bot** (AI). Any player can be
  switched to a bot, for example to fill a team or replace a human who
  leaves.
- **What the player controls:** at any moment, exactly one of
  - a **soldier** (on foot),
  - a **vehicle**, with the player's soldier inside it, or
  - **nothing**, while dead (waiting to respawn, or out).
- **Vehicles have seats** (driver, gunner, passenger). A vehicle may be
  empty. The player in the driver's seat steers it; a gunner aims its
  turret.
- **Same rules for everyone:** bots enter vehicles, die and respawn the
  way humans do, so the rules are written once.

**Why it helps:**

- Humans and bots produce the same thing, *commands per physics tick*
  (move, aim, fire, enter or exit), so a bot, a local human and later a
  remote human are interchangeable. This is also what netcode prediction,
  traces and replay work on.
- Body code (soldier, vehicle) holds no input or AI logic; controller
  code holds no physics. Today `Tank` mixes player input with the
  vehicle, and `Enemy` mixes AI with the vehicle.

**Variation points (games differ here):**

| Variation | Options | Town Sweep | Command Seat |
|---|---|---|---|
| Soldiers on foot | yes / no (vehicle-only) | no: the soldier is implicit in the tank | yes |
| Enter and exit vehicles | yes / no | no | yes |
| Seats per vehicle | driver only / driver + gunner / + passengers | driver only | to decide |
| Vehicle destroyed with occupants | occupants die / eject | die | to decide |
| Respawn | lives / timer / team tickets / none | lives (player); none (wave enemies) | to decide |
| Spawn location | fixed start / spawn points / base or vehicle | fixed start | base |
| Orders to other players | none / commander orders bots | none | yes (point-and-select) |
| Players per team | 1 human + bots / several humans | 1 human vs bots | 1 human + bots |
| Vehicle collision | blocked by teammates, pass through opponents / blocked by everyone | teammates only (built) | to decide |
| Who collects pickups | the human's body / any teammate | the human's body (built) | to decide |

In Town Sweep the attacking buggies and tanks become bot players in
vehicles with no respawn, and the player's tank is a human player whose
soldier never leaves it.

## Navigation

**Path planning** (finding a route) and **path following** (driving or
walking it) are shared by every game and every bot.

- **Planning:** a search such as A* over a graph built from the terrain:
  the tile grid with movement costs per tile type, the road graph, or
  both (roads as cheap edges). Results are a list of waypoints.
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

**Variation points:**

| Variation | Options | Town Sweep | Command Seat |
|---|---|---|---|
| Graph | road graph / tile grid / both | road graph | tile grid with cheap roads |
| Costs | per tile type, per unit kind (soldier vs vehicle) | roads only (off-road impassable) | per tile type and unit kind |
| Vehicle movement | turn-then-drive (tanks) / free (soldiers) | turn-then-drive | both |
| Avoidance | none / avoid other units / formations | avoid other units | avoid; formations later |
| Re-planning | on block / on timer / when the goal moves | on block | on block and when the goal moves |

## Feature model (first draft)

```
Game
├── View (alternative):          SideOn | TopDown
├── Camera (alternative):        Fixed | Follow
├── Platform (build time):       Native | Web | Handheld
├── Input (or):                  Keyboard | Gamepad | Touch | Pen
├── Control (alternative):       DirectDrive | PointSelect (orders)
├── World
│   ├── Terrain (shared):        tile types (passable, move cost, look)
│   ├── Roads (shared):          road layer + road graph
│   ├── Navigation (shared):     path planning (A*) over tile costs and/or
│   │                            the road graph; path following to commands
│   ├── Elevation (optional):    heightmap: slopes, line of sight
│   └── FogOfWar (optional)
├── Teams (shared):              every unit and building has a team;
│                                damage, targeting and colours follow it
├── Players (shared):            team, score, stats, one controller
│   ├── Controller (alternative per player): Human (local; later remote) | Bot
│   ├── Controls (one at a time): Soldier | Vehicle (soldier inside) | none
│   ├── Respawn (alternative):    Lives | Timer | Tickets | None
│   ├── SpawnLocation (or):       FixedStart | SpawnPoints | Base
│   └── Orders (optional):        commander gives orders to bot players
├── Units:                       kind: Soldier | Vehicle | Aircraft;
│   │                            Turrets, Combat (health, bullets)
│   ├── SoldiersOnFoot (optional)
│   ├── Seats (shared):          Driver | Gunner | Passenger (or)
│   ├── EnterExit (optional):    requires SoldiersOnFoot
│   ├── OccupantsOnDestroy (alternative): Die | Eject
│   ├── DamageAttribution (shared): hits record attacker, team, cause
│   └── AI (for Bot controllers): plan and follow paths (shared);
│                                choosing goals (alternative): RoamRoads | MoveToOrders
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
             EnterExit ⇒ SoldiersOnFoot; Eject ⇒ SoldiersOnFoot;
             Orders ⇒ Bot controllers on the commander's team;
             Waves ⇒ WavesCleared; KillFeed ⇒ Teams ∧ DamageAttribution;
             HUD Status needs ≥1 Rules feature;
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
