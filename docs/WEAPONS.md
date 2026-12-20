# Weapons: product-line domain requirements

**Status: partially implemented.** Pocket Lab's vehicle combat kit now
implements single-mount firing, timed fire-rate boosts, temporary
rule-driven weapon swaps with multi-projectile spread, and fire-time
weapon attribution (exercised by Town Sweep and `tests/combat_tests.cpp`).
Slots, independent mounts, finite ammo, magazine reloads, heat, and
pack/wield remain proposed. The reusable kit is a primary deliverable;
games exercise different configurations of it. The scope includes
combined arms and roguelike-style dungeon games, all running on
real-time fixed ticks.
See the [PLE domain analysis](PLE-DOMAIN.md) for the feature model and
the [kit plan](../src/features/PLAN.md#shared-gameplay) for implementation
decisions. The [vehicles and seats analysis](VEHICLES-AND-SEATS.md) covers who may control a mount,
including in multiplayer; the weapon retains its state across handoffs.

## Evidence and scope

| Game or reference | What it shows | Requirement it motivates |
|---|---|---|
| Town Sweep, playable Pocket Lab scene | One fixed player gun with rapid-fire (timed modifier) and triple-shot (temporary alternate spread weapon) powerups; rotating weapon mounts on bot vehicles; interval-limited shells, no ammo inventory | A single-mount game can use modifiers and temporary weapon swaps without slots, ammo, or a manual equip action. |
| Town Sweep, 2D previs | Pickups temporarily change cadence or shot pattern without replacing the gun | Modifying a weapon is distinct from equipping one. |
| Command Seat, 2D previs | A vehicle fires shells and shows remaining ammo. The sequence is scripted. | Finite supply and a status readout do not imply spare magazines or a reload action. |
| Battle Victory, 2D previs | One gunship uses a gun, rockets and flares, with separate readouts. The sequence is scripted; it does not establish the input bindings. | A unit may have independently activated equipment rather than one selected slot. A countermeasure need not be a damage-dealing weapon. |
| Arcade Shooter, Gun Game | The rules replace the player's weapon on advancement. Progress survives respawn; an old shot keeps its old weapon. | A rule can equip a replacement with no manual selection or inventory. Progression and respawn persistence are game policy. |
| Phaser Shooter, Portal simulator | Manual primary/sidearm selection when equipped. Ammo is per item; swapping cancels reload and has an equip delay. | Selection, per-item state, and switch timing are separate concerns. This is one policy, not the kit default. |
| Roguelike, Rogue 5.4 reference | Carry items in a pack, wield one weapon, strike in melee, or throw an item as a turn action. A matching launcher changes how ammunition is used. A cursed wielded weapon can block a swap. | Carrying is not equipping; an attack may use a carried item without equipping it. Item state can block a swap. Adapt those mechanics to real-time ticks rather than inheriting turn costs. |

Sources for the external examples: video-toolkit's `lib/town-sweep/sim.ts`,
`lib/command-seat/timeline.ts`, and Battle Victory's `world.ts` and
`Overlay.tsx`; Arcade Shooter's `gungame.ts` and `shooter.ts`; Phaser
Shooter's `src/portal/weapons.js` and `src/simulator-main.js`. The shooter
projects are reference cases, not Pocket Lab products or dependencies.
Wheels Up's vehicle handoff changes which body is controlled, not which
weapon that body has equipped.

Roguelike evidence: Rogue 5.4 at
`9d0dcccc8ec82454bd4d4310f4638985a4726d83`, player guide §7.1 in
`rogue.doc.in`, and `command.c`, `move.c`, `weapons.c`, and `fight.c`. No code or ruleset dependency is proposed.

## Required behaviour of the weapon feature

- **W1 — Definition, mounting or wielding, and instance.** A definition
  identifies a kind of weapon and its attack behaviour. A mount or
  wielded position supplies the origin, aim constraints and controlling
  role where applicable. Mount aim is separate from body movement: a
  standalone turret is a stationary vehicle that can still aim and fire.
  Instance state can include cooldown, ammo, or item properties such as
  enchantment. Two units may share a definition without sharing state.
  A unit may be unarmed.
- **W2 — Intent, not input bindings.** Human and bot controllers request
  a logical attack or equipment action and provide the needed target or
  direction. The kit validates and resolves that request on a simulation
  tick. A rejected attack must not emit a hit or spend ammo; an accepted
  attack can miss and still spend ammo. Inspecting equipment does not
  issue an attack. A game rule can equip a weapon without faking input.
- **W3 — Timing and resources.** Attack cooldown, equip delay, magazine
  reload, and effect duration are distinct. Where used, each is measured
  in simulation time and advanced by ticks, not turns or rendering.
  Ported actions may use a cooldown or recovery time if needed; there is
  no required conversion from a Rogue turn to seconds. A weapon can use
  unlimited supply, an internal supply, or a carried stack without a
  magazine. An accepted throw removes the item
  or decrements the stack once. Firing, refilling, and equipping are
  separate operations.
- **W4 — Attack identity and effects.** When an attack is committed,
  capture its source and the weapon or item identity and parameters needed
  to resolve it. If the attack uses a carried item and a launcher,
  distinguish them where the rules need both. Re-equipping, boost expiry
  or destruction of the attacker must not relabel or retune an attack
  already in flight. A hit still uses the target and world state at
  impact. Carry the source's team in the attribution; apply the game's
  damage and friendly-fire policy. Team affiliation does not require a
  player record. Do not look up the attacker's current weapon to identify
  a late hit.
- **W5 — Equip versus modify.** Equipping changes which weapon instance
  answers an action. Selecting an occupied slot changes which already
  equipped item is active; it does not replenish that item's ammo. A
  modifier changes effective settings without changing weapon identity.
  Picking up a carried item need not wield it; use from the pack need not
  replace the wielded item. A rejected equip or selection (for instance,
  a locked wielded item) leaves the active item unchanged. Define what
  happens to pending reloads, cooldown, equip delay and effects; switching
  must not accidentally bypass the game's action limits.
- **W6 — Ownership and lifetime.** A game's configuration or rules must
  say what survives stowing, changing bodies or dungeon floors,
  death/respawn, or starting a new run or match. Player progression can
  survive the loss of a body without transferring that body's ammo or
  effects. No live state should survive a scene restart unless explicitly
  restored by the game.
- **W7 — Observation.** Expose the state and outcomes needed by the
  selected features: equipped item, readiness, visible ammo or effect
  time when applicable, and the source of a hit or elimination. Respect
  the game's item knowledge rules: showing equipment state need not reveal
  an unidentified property. Presentation neither advances time nor
  performs actions.
- **W8 — Configuration and compatibility.** Validate definitions and
  unsupported feature combinations at configuration/load time where
  possible. A game that uses one fixed, unlimited weapon can use the
  feature without any optional path changing its behaviour. Preserve
  current Town Sweep firing and headless results unless a gameplay
  decision deliberately changes them.

## Variability and binding time

| Variation point | Choices and constraints | When bound |
|---|---|---|
| Equipment arrangement | No weapon, one fixed mount, one wielded item from a pack, one active item from slots, or independently triggered mounts. A game can combine arrangements on different units. | Game enables capabilities; unit definition selects arrangement; active item is runtime state. |
| Who can change it | No change, rule-driven equip, player selection, or both. Rule-driven equip need not bring an inventory. Pack or slot selection requires the relevant inventory; unavailable choices are rejected. | Game enables operations; controller or game rule requests the transition at runtime. |
| Aim and activation | Fixed to body, aimed mount, target tile or direction, or move into an occupied tile to strike. | Unit and controller define actions and their input bindings; target and intent are selected at runtime. |
| Delivery and pattern | Melee, immediate ranged resolution or a travelling projectile; one or several effects per action. A thrown item may land on the map instead of being destroyed. | Attack definition selects a policy; the target, impact and item disposition resolve during play. |
| Action timing | A weapon or action can have a cooldown, recovery time, or equip delay. Fixed simulation ticks are common, not a per-game feature choice. | The definition or rule sets timing parameters; the simulation advances them. |
| Resources | Unlimited, direct count, compatible carried stack, or magazine and reserve. Heat is an independent optional limit. | Definition selects the policy; consumption, recovery, reload and replenishment happen at runtime. |
| Effects and lifecycle | None, timed modifier, or rule-driven temporary equip; refresh/replace/stack and reset/carry-over rules only where needed. | Game or reward definition sets policy; application, expiration, and restore at runtime. |
| Acquisition | Fixed at spawn, progression/script, pickup, or another game rule. Picking up something can award score, refill supply, apply a modifier, or equip a weapon. | Game declares the reward and eligibility; events grant it at runtime. |

A game declares feature choices in its product configuration. Runtime
manifest validation is planned, not an assumption of this analysis.
Keep tuning in data when the configuration route is available. For
parameters introduced by a slice, document units, defaults and valid
ranges (for example, a shot interval in seconds, finite and positive).
Do not add a configuration flag for every row before a game needs it.
In the existing scene format, `reload` means time **between shots**;
it must not silently become time to refill a magazine.

## Responsibility and pickup boundary

- **Engine:** scene and fixed-tick lifecycle, transforms, input actions,
  overlap and collision queries. It has no loadout or pickup rewards.
- **Kit:** the attack contract, weapon state and selected transitions,
  attack resolution and attribution, and state exposed to observers.
  A game can grant rewards without duplicating combat. Dungeon and
  battlefield games use the same fixed-tick simulation contract.
- **Game:** starting equipment, available rewards, eligibility, spawn
  timing and locations, progression, persistence choices, tuning, and
  HUD presentation. Ineligible overlap or uncollected expiry grants
  nothing. A successful collection grants the reward once. A score-only
  pickup must not require weapons.

## Acceptance examples and first slice

- **Baseline:** two users of one definition keep separate state. Human
  and bot requests follow the same kit gates. An unarmed unit cannot fire
  an equipped weapon but may have an unarmed melee action. Existing
  fixed-gun behaviour stays intact.
- **Stationary turret:** aim and fire against an opponent without moving
  the base or requiring a driver. Hits carry the turret's team even when
  no player controls it. The same friendly-fire policy applies as for a
  mobile vehicle.
- **Timed modifier:** eligible overlap grants a temporary rapid-fire
  effect once; expiry without collection grants nothing. Use a finite,
  positive duration and an interval multiplier greater than 0 and less
  than 1. The effect speeds subsequent shots, leaves damage and weapon
  identity alone, and does not fire or cancel an in-progress cooldown.
  For the proposed Town Sweep policy, recollecting refreshes rather than
  stacks; death or restart clears the effect. Verify base cadence returns
  and the HUD observes the same timer the simulation uses.
- **Rule-driven equip:** a rule replaces the active weapon, with no slot
  UI. A shot fired before the change still resolves with its original
  weapon and source. If the equip is temporary, test that expiration
  restores the intended prior weapon and does not grant a free shot or
  replenish state unless that is the stated policy.
- **Manual slots (later):** swap away and back without gaining ammo;
  reject an empty slot; verify the configured equip delay and reload
  policy. For independently triggered equipment, check that activating
  one item does not spend another item's supply.
- **Real-time pack and wield (future dungeon game):** taking a weapon
  into the pack does not auto-equip it. Wielding an eligible weapon
  changes the active item under the configured equip policy; a locked
  item prevents replacement. A legal throw takes exactly one item from
  its stack, leaves the wielded item unchanged, and considers the
  launcher if the attack defines one. Test these actions on simulation
  ticks without a turn scheduler. Inspecting equipment does not spend
  items or issue actions, and only reveals permitted properties. Whether
  the game pauses while the pack is open is a separate design choice.

**Implemented in Town Sweep:** both initial slices are now built and
tested in `tests/combat_tests.cpp` — rapid fire exercises collection
plus a timed fire-rate modifier, and triple shot exercises collection
plus temporary rule-driven equip, multi-projectile spread, restore, and
late-shot `weapon_id` attribution. They compose cleanly when active
together, with no weapon wheel, general inventory, or magazine reload.
