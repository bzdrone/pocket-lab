# Vehicle-enabled shooters: vehicles, seats, and control

**Status: first-pass domain analysis, not an implementation plan.**
It analyses one area of Pocket Lab's product line; see the
[PLE domain analysis](PLE-DOMAIN.md) for the framing and terms.
Scope: real-time shooters where players can fight on foot and use
vehicles or emplacements, plus vehicle-only games that reuse the same
combat kit without boarding. **Multiplayer is a supported design target.**
Pocket Lab does not yet implement network play or enterable seats. The
analysis uses genre-level cases, not any commercial game's internal design.
See [weapons requirements](WEAPONS.md) and
[design principles](DESIGN-PRINCIPLES.md).

## Cases the kit should account for

| Shooter case | What it asks of the kit | What can vary by game |
|---|---|---|
| Mounted emplacement | A soldier enters a stationary turret, aims and fires, then exits. No drive command is involved. | Who may enter; whether it is idle or automated when empty. |
| Crewed tank | One participant drives while another aims and fires the tank's mount. Both can act on the same tick. | Number of gunners, eligible seats, and whether the driver has a weapon of their own. |
| Solo vehicle | One seat provides drive and combat controls; aim may be fixed to the hull or independent. Town Sweep is the present fixed-gun example, with an implicit crew and no seat transitions. | Aim constraints, seat display, and whether dismounting exists. |
| Transport | A passenger rides without receiving the driving or gun controls. | Whether passengers can use personal weapons, switch seats, or deploy from the vehicle. |
| Empty or autonomous vehicle | A vehicle can be unoccupied or operated by a bot. An automated mount can fire without inventing an occupant or driver. | Whether an empty vehicle holds position, defends itself, or can be taken over. |
| Unarmed / multi-vehicle handoff (Wheels Up 2D) | A participant exits a car onto foot and boards an aircraft (`GET IN`), changing locomotion mode (`wheeled → on foot → airborne`) without requiring weapon mounts or creating a new participant. | Interaction prompt/key, boarding distance, ground-to-air altitude clearing, and whether any vehicle can be hijacked. |

## Common concepts and rules

- **Participant, controller, and soldier are different.** The participant
  owns match identity and can keep team and score across lives. The
  controller supplies intent (local human, remote human, or bot). The
  soldier is the on-foot actor and may occupy a seat. A seat change does
  not create a new participant. Being controlled by a bot does not make
  a unit an enemy; teams and game rules determine who is an opponent.
- **Vehicle and mount are different.** A vehicle owns its body and
  mobility; a standalone turret is a stationary vehicle. A mount aims
  and carries a weapon. Neither the mount nor the weapon requires that
  the vehicle can drive. Ammo and cooldown belong to the weapon, not to
  the gunner, and do not reset just because the occupant changes.
- **A seat grants specific controls, not ownership of the vehicle.** A
  seat may grant movement, aim/fire for a particular mount, both, or
  neither. A tank gunner and a fixed-turret gunner use the same aim and
  fire rules. One participant may occupy at most one seat; one seat has at
  most one occupant. Each control has one effective source at a time
  under the proposed baseline. A bot participant can occupy a seat;
  uncrewed automation is a separate control source, not a fake occupant.
- **Entry, exit, and transfer are state transitions.** Validate the
  participant, vehicle, seat availability, and game policy. A failed
  ordinary transition does not discard a valid existing seat or give
  partial control. On a successful transfer, stop applying the previous
  occupant's input. A request to drive or fire is not itself permission
  to do so. Forced removal (death, disconnect, vehicle removal) cannot
  leave a seat occupied or commands active indefinitely, even if an
  ordinary exit would be blocked.
- **Teams and credit are independent of occupancy.** The game determines
  who can board and whether taking a seat changes vehicle affiliation.
  A committed attack records the firing unit, weapon, team, and
  participant where applicable. A late hit must not be credited to a new
  gunner who happened to take over before impact. Scoring stays in the
  game; the weapon kit resolves the attack once.

## Variability and binding time

| Choice | Options to account for | When decided |
|---|---|---|
| Mobility and mounts | Mobile or stationary independently of fixed or aimable mounts. May have no weapon or multiple mounts. | Vehicle definition; instances may become unavailable during play. |
| Seat capabilities | Driver, gunner, combined seat, passenger. Grant aim/fire for specific mounts, not every weapon on the vehicle. | Vehicle definition; occupancy and controller assignment at runtime. |
| Getting seated | Implicit/preassigned crew, board from on foot, deploy into a seat, or transfer between seats if supported. | Game enables operations and eligibility; requests resolve on ticks. |
| Access and exits | Team restrictions, reachable entry, clear exit, moving-vehicle restrictions; forced removal on death/destruction can kill or eject as configured. | Game selects policies; live occupancy and world state determine the result. |
| Vacant controls | Idle, bot takes over a seat, or automation takes over a mount. | Game/vehicle policy; handoff at runtime. |
| Session | Standalone or multiplayer. Both use the same seat permissions and combat rules. | Game declares supported modes; a session selects one. |

The **engine** supplies ticks, collision, input and network transport
services as available. The **kit** resolves control assignments, seat
transitions and combat. The **game** chooses policies and presentation:
which seats can be used, rules for capture and destruction, and what the
player sees for available, occupied, pending or rejected interactions.
Don't introduce a new abstraction just to make every row configurable.

## Multiplayer requirements

- **Distinguish control from simulation authority.** A human can control
  the gun without owning the vehicle's simulation. In a network session
  the server decides occupancy, assignments, movement, shots and damage.
  In standalone play the local simulation applies the same rules.
- **Resolve contention once.** If two players request the same seat, the
  server grants at most one occupant. Repeated requests must not create
  a second entry/exit or duplicate consequences. Report outcomes so a
  client can correct an optimistic UI or camera.
- **Reject stale intent after a handoff.** The server checks that a
  command belongs to the current control assignment, not just that a
  seat is occupied. Delayed input from the old gunner, or from a previous
  occupancy by the same player, must not fire the mount. Driver and
  gunner are independent command sources; neither claims the other's
  actions just by sharing the vehicle.
- **Keep peers consistent.** Replicate enough authoritative state for
  relevant peers to show who's seated, who controls what, and the
  resulting motion and mount aim. A peer receiving state after a seat
  change must not need its full event history to understand it. State
  must converge after death, exit, disconnect, or vehicle destruction.
  Client prediction, smoothing, transport and protocol are separate
  design choices, not prerequisites to define the seat rules.

## Checks that would demonstrate the boundary

1. **Same gunner behaviour:** use the same aim/fire actions in a fixed
   turret and a tank's gunner seat. The turret base stays fixed; in the
   tank, a second participant can drive without changing gunner input.
2. **Handoff:** leave a mount mid-cooldown, then enter as a different
   participant. Ammo and cooldown stay with the weapon. An attack already
   fired keeps its original attribution.
3. **Real multiplayer:** a host and remote player contest one seat, then
   occupy separate driver and gunner seats and act concurrently. Verify
   both see the authoritative occupants, a losing or stale request does
   not act, and disconnect frees only the affected controls. A local-only
   test does not establish these properties across peers.
4. **Existing game:** Town Sweep still plays without seat interactions or
   multiplayer. Don't force scene authors to add a seat graph to retain
   the current single-controller vehicle.

**Open:** Which title first needs boarding (Command Seat or Wheels Up 2D)? Do we support seat switching
in the first slice or only exit/re-entry? What happens on blocked exits,
vehicle destruction, and takeover of an automated mount? What local
feedback should appear while the server is deciding? Settle policy with
an actual game and playtest before expanding the kit.
