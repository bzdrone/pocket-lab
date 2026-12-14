# Product line scoping: games and drivers

This is Pocket Lab's **product line scoping** record: the projects
(**drivers**) that shape what belongs in the shared platform (engine and
kit) and what stays with an individual game or source project. A
reference can test a design without being a Pocket Lab product or a
dependency. A scripted previs shows a player-facing idea, not proof of
the underlying gameplay.

The [PLE domain analysis](PLE-DOMAIN.md) records scope, shared concepts
and the [terms](PLE-DOMAIN.md#terms) used here;
[PLAN.md](../PLAN.md) owns implementation order. All Pocket Lab games
use real-time fixed ticks. Teams are common to combat, and
[terrain materials](TERRAIN-MATERIALS.md) are a cross-family candidate
affecting both physics and pathing; inventory, roads, vehicle seats and
team scoring are not universal.

## Games and candidate games

| Project and evidence | Projection into the shared platform | Keep in the game or owning project |
|---|---|---|
| **Town Sweep — current Pocket Lab consumer**. The scene and rules are in `games/town_sweep/`. Proven in `townsweep.scene` and `tests/combat_tests.cpp`. | Exercises teams, controller intent, vehicle movement, firing, destruction attribution (`weapon_id`), health repair, timed fire-rate boosts (rapid fire), and temporary alternate spread weapons (triple shot) without inventory. | Wave schedule, road-roaming choices, spawn sites, pickup eligibility and rewards, score and HUD presentation. |
| **Command Seat — planned Pocket Lab consumer**. The 2D previs shows driving while issuing orders, scouting, harvesting and building. | First test of move-to orders: the game chooses a goal, the kit follows it and reports arrival or failure. Also tests allied units using the same combat as the player, and terrain materials driving both off-road movement physics and per-unit-kind A* traversal costs. Finite ammo, visibility and production are later candidates, not prerequisites. | Selection interaction, lunar levels, mission goals, economy and build policy. Do not read the scripted previs as a finished order or navigation system. |
| **Battle Victory — side-view candidate**. The 2D previs shows a gunship supporting an advancing column and attacking defended bases. | Tests teams and damage across ground, airborne and stationary units. A standalone turret is a stationary vehicle; aiming and firing must not depend on driving. Separately triggered equipment may have independent supply or heat. A second use alongside Command Seat may justify a production feature. | Lane tactics, production schedule, gunship controls and tuning, and the base-destruction mission. Side-view gravity and camera are engine concerns. |
| **Roguelike-style dungeon game — adaptation candidate**. Its behavioural reference is Rogue 5.4. No Pocket Lab game exists yet. | Tests two hostile teams without multiplayer or vehicle assumptions. Separates pickup into a pack, wielding, and using or throwing a carried item. Attacks can use instance state and stacks without magazine reload. Tile movement, if used, still runs on fixed ticks. | Dungeon generation, item naming, run progression, loot tables, equip policy, and real-time combat pacing belong to the adaptation. Do not port the turn scheduler. |
| **Wheels Up 2D — top-down candidate**. The 2D previs (`video-toolkit`, `lib/wheels-up/`) follows a driver from car to foot to aircraft through a city and air base. | Exercises body handoff / enter-exit (`car → on foot → aircraft`) without changing participant, team, or each body's equipment; unarmed vehicles without weapon mounts; mixed locomotion (non-holonomic drifting wheeled vehicles on tarmac/off-road terrain materials, on-foot movement, and aircraft transitioning from runway taxi to an airborne altitude layer that clears ground materials and obstacles); road graphs with directed lanes and per-faction/zone access costs (police stopping at a base gate while military police pursue inside); pursuit/traffic/blocking navigation; and a following camera with velocity lead and speed/altitude zoom, plus interaction prompts (`GET IN`) and alert banners. | Heat/wanted-tier escalation rules, city/air-base map and escape objective, traffic/chase choreography, vehicle tuning and flight feel, and art/sound. A city sandbox stays under the real-time 2D vehicle/combined-arms family rather than starting a separate domain family. |
| **Time to Spare — current Pocket Lab consumer (8-stage, 4-surface slice)**. Proven in `games/time_to_spare/` (`time_to_spare.scene` and `tests/rally_tests.cpp`); the 2D previs also sketches the service park. | Exercises fixed-tick arcade driving, a following camera with lead/shake, and terrain materials (`tarmac`, `gravel`, `mud`, `ice`, snowbank/verge, hard bank, and frozen lake) modulating traction, lateral grip, drag, and surface FX by equipment/tyre profile (`street`, `gravel`, `mud`, `spiked`). Also motivates local Top-10 Stage 8 leaderboards without initial entry ([leaderboards](LEADERBOARDS.md)). Shared terrain-material and leaderboard interfaces wait for a second concrete consumer where needed. | Rally course geometry, driving physics and tuning, timer, tyre choices, Stage 1→8 progression, Time Bank, Service Park, and Stage 8 run eligibility/formatting. |

The 2D previs source is **video-toolkit** ([GitHub](https://github.com/bzdrone/video-toolkit),
`videos/` and the corresponding `lib/` directories). It owns the
storyboards, animations and asset production, not kit gameplay.
Pocket Lab's sprite sheets (`town-sweep-units-48.png` and
`town-sweep-blocks-88.png`) are separate asset transfers with their
sources and checksums in [the asset notes](../assets/sprites/README.md).

## References that test particular boundaries

Use shooter-genre research when reviewing the kit's match modes,
objectives, teams, equipment, and player life cycle. Keep the source
evidence and the candidate feature boundaries separate from Pocket Lab's
design decisions.

| Reference project | What it contributes | What it does not imply |
|---|---|---|
| **Arcade Shooter** ([GitHub](https://github.com/bzdrone/arcade-shooter), `gungame.ts`, `shooter.ts`) | A game rule can replace a weapon without manual selection or inventory. An in-flight shot keeps its original weapon identity; the game decides whether it advances progression. | No need to import a weapon ladder, MakeCode runtime, or Portal API. |
| **Phaser Shooter** ([GitHub](https://github.com/bzdrone/phaser-shooter), `src/portal/weapons.js`) | Manual slot selection is distinct from equipping a replacement. Item ammo persists across swaps; reload cancellation and equip delay are policies. Contrasts with Town Sweep's single gun. | No default inventory, magazine, or Portal compatibility layer for Pocket Lab. |
| **Multiplayer networking** (the author's writing, starting with [The Shared Simulation](https://battlestuffsgv.net/shared-simulation.html)) | A future platform concern: fixed-tick commands and outcomes should be observable so prediction, traces and playback can be tested. Keep simulation state separate from presentation. | No networking requirement for every game, and no lockstep commitment. |
| **A small side-view platformer** (separate project) | Engine and scope comparison: a small project can exercise side-view collision and overlap pickups without needing the combat kit. | Not a kit consumer; standalone platformers are outside scope, and its previs is not a source for reuse. |
| **Game services backend** (separate project) | External online services that Pocket Lab will consume as a client (remote leaderboards, cross-device run sync), keeping Pocket Lab local-first with HTTP/network transport behind `Platform`. | Backend hosting, accounts/auth, and remote score storage belong in the backend, not in Pocket Lab; integration contract to be revisited later. |

## How to use the list

1. **Name the consumer and observable behaviour.** A test should be able
   to tell whether the feature worked. Mark whether the evidence is a
   playable implementation, a scripted previs, or a proposed adaptation.
2. **Check a contrasting consumer.** For example, Town Sweep can grant a
   temporary firing modifier, Arcade Shooter demonstrates replacing the
   equipped weapon, and a dungeon game may grant a carried item that
   never auto-equips. Those are separate operations. See the
   [weapons requirements](WEAPONS.md) for the detailed contract.
3. **Place the behaviour before extracting it.** The engine provides
   ticks, input and collision. The kit resolves reusable operations such
   as aiming, firing and damage. The game chooses policy and content,
   such as who is eligible or when a reward spawns. If only one title
   needs a rule, keep it there unless there is a clear shared boundary.
4. **Record what was proven.** Point to a scene or focused test when a
   game actually uses the kit feature. Keep the rest marked as a
   candidate; the list is not a commitment to build every variant.
