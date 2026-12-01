# Domain analysis: 2D combined-arms games

**Status: draft.** This is Pocket Lab's domain analysis, in product line
engineering (PLE) terms: the scope of the family of games, what they
have in common, what varies, and the feature model that records it. The
breakdown below was proposed by the agent from the current code and
general knowledge of the genre. The user has worked on games at the
centre of this genre, and their own analysis (a brain dump is planned)
takes precedence wherever it differs.

Decisions and the order of work stay in [PLAN.md](PLAN.md) ("Product
line direction").

## Terms

- **Domain:** the family of games the shared code serves.
- **Domain engineering:** building the shared part (the **platform**:
  engine and shared features) once, well tested.
- **Application engineering:** building each game from the platform by
  choosing features and setting their parameters.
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
| `Vehicle` (heading, sprite columns, drives the way it faces) | `Waves` / `Wave` / `Spawn` timing | Point-and-select orders |
| Turrets, `Bullet`, `Explosion`, health, damage | Road-roaming AI | Follow camera with limits |
| Teams | Fixed camera setup | Navigation on and off roads |
| Terrain with a road layer | "TOWN CLEAR" text (now a `Match` property) | Radar, fog of war, economy (later) |
| `Match`, `Score`, `Lives`, win conditions, instancing unit scenes | | |

Undecided: navigation (Town Sweep could roam with it) and spawning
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
│   ├── Navigation (shared):     A* over tile costs, roads cheapest
│   ├── Elevation (optional):    heightmap: slopes, line of sight
│   └── FogOfWar (optional)
├── Teams (shared):              every unit and building has a team;
│                                damage, targeting and colours follow it
├── Units:                       kind: Soldier | Vehicle | Aircraft;
│   │                            Turrets, Combat (health, bullets)
│   ├── DamageAttribution (shared): hits record attacker, team, cause
│   └── AI (alternative):        RoamRoads | MoveToOrders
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
             Waves ⇒ WavesCleared; KillFeed ⇒ Teams ∧ DamageAttribution;
             HUD Status needs ≥1 Rules feature;
             cross-device replay ⇒ fixed-point real_t
```

## Open in this analysis

- The user's own commonality analysis of the genre (planned brain dump):
  what every game had, what varied, the minimum combined-arms set.
- Further kinds the user expects: tickets, squad or team panels,
  capture-point state, respawn screens.
- Whether objectives and announcements are one system (an objective
  change announces itself) or separate.
- The short name for the product line (see PLAN.md, "Open").
