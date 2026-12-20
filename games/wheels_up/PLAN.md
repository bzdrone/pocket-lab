# Wheels Up 2D plan

[Project plan](../../PLAN.md) / [Game guide](README.md) / [Kit plan](../../src/features/PLAN.md)

## First playable

One solo, replayable escape from Port Calloway to Halberd Field and back
**over** the city. Start on foot across the intersection from the Bruiser.
Steal it to start the chase.
Drive six blocks east, one north and then east again toward the gate.
The city cruiser stops outside; the base alarm and an MP jeep take over.
Stop on the apron, get out, run to the Strix, board, taxi and take off.
Finish by climbing and banking back over a marked landmark in town. The
chase sets up the flight; liftoff isn't the finish.

The [2D previs](../../docs/PLE-SCOPING.md#games-and-candidate-games) suggests
several cues worth keeping: a break in the pursuit at the gate, an open
canopy and a `GET IN` prompt at the cockpit, a marked taxi line, a
spooling burner, and a shadow that drops away on climb-out. Use its
avenue → turns → gate → apron → taxiway → runway → bank layout as a
reference. The escape map scales its blocks, apron and runway to the
Bruiser’s length. In play the alarm responds to breaking the barrier, the jeep follows the active body, and
liftoff comes from lining up and reaching speed on the runway, not from
an elapsed timer. Try automatic liftoff first; add a separate pull-up
control only if it gives the player a meaningful choice.

**First playable is in place:** `pl run wheels_up` opens the
[escape run](README.md) with three cruisers and one MP jeep.
Any street can lead to the gate. City police use a road graph built from
the town grid. The trail, cross and block profiles act on delayed
observations and commit to a destination. Crossing and blocking drivers
signal before moving. The shared planner handles paths. Chase timing
and choosing an interception point stay in Wheels Up, as described in
[Bot goals and movement orders](../../docs/PLE-DOMAIN.md#bot-goals-and-movement-orders).
The MP jeep follows the active body inside the gate. A recoverable capture meter, base warning and
clear-of-pursuit cue mark the transitions. `pl run wheels_up_flight`
keeps the standalone apron-to-overflight test without pursuers.
Wheels Up uses separate tracks for the score, motor, siren and base
alarm. They change on game events, with 180 ms music fades and 90 ms
effect fades. Brief impacts and footsteps use the one-shot pool.
The opening teaches steering and boarding without a timer. Show the same
`GET IN` prompt above the car and the cockpit. The theft starts pursuit.
The gate alarm starts a three-second dispatch delay once per run. The MP
jeep drives from its post toward the current target, so the player's route
and parking choice determine contact time. Keep capture durations in the
escape scene. Allow 1.6 seconds in the car, 4 on foot and 5 in the jet.
Clear the meter on the first exit inside the base and on jet boarding to
give the player time to use the new controls. Preserve the filled fraction
on repeat door use during continuous contact.
The driver uses car-relative steering and can pivot in place at 300
degrees per second. Forward and reverse follow the driver’s heading.
Held movement at boarding keeps the jet parked with a release prompt.
Fixed-tick tests complete the chase and check its boundaries.
Playtest guidance, pursuit speeds and capture
margin by hand before adding more traffic or routes.

## Slices

1. **Prove the flight first.** Spawn in the Strix on the apron in a test
   scene. Build a marked taxiway and runway with scene geometry; implement
   taxi, takeoff roll, climb and a steerable bank back over a landmark.
   Use a distinct clearance threshold so low flight still meets ground
   obstacles and enough height clears them. Start with velocity lead on
   the existing following camera. It has no zoom: test the 720×480 view
   at flight speed and add a small, presentation-only zoom only if lead
   doesn't give enough lookahead and sense of height. Keep the jet image,
   shadow and burner separate; their visual scale and offsets don't affect
   collision. Reset quickly when testing a missed approach or failed roll.
2. **Connect foot → car → foot → jet.** Add the city blocks, gate and compact
   apron, with one full run in `games/wheels_up/scenes/wheels_up.scene`.
   Use Time to Spare as the handling reference for steering, braking and
   drift, without coupling to rally stages, tyres or combat. Use one
   interact action for exit and entry: allow a slow/stopped car exit only
   where there is room, and board near the jet's cockpit. Keep one player
   identity and switch input and camera target together on the fixed tick;
   a refused handoff leaves the current body in control. Use `GET OUT` /
   `GET IN` prompts and a visible taxi/flight objective. Make the complete
   run and one-action retry reachable on keyboard and gamepad.
3. **Put the pressure back in.** Add one road-following cruiser and one MP
   jeep. Use the existing road graph if it suits the route; the gate is
   game policy, not an engine rule. Trigger the base response on crossing
   and make the jeep pursue the current ground body. Try a short, visible
   capture grace period when a pursuer closes on a stopped or slow player;
   don't end the run for a single bump. Give the player room to recover
   from a poor approach. Once this works, try one traffic car or a second
   route only if the drive needs another decision. Three choreographed
   jeeps, a forced runway block, a fuel-truck explosion, wanted tiers, and
   a harbour district are not required for the first playable.

## Assets and verification

- Use the right-facing jet and shadow poses from the 48 px car format
  and rotate them continuously with the burner. The compact strip keeps
  texture dimensions small and preserves smooth steering at 720×480.
  Keep the existing ground length and altitude scaling independent of
  the collision shape. Check texture loading on the handheld before
  claiming device support. Use the 40 px car format for the Bruiser,
  cruiser, MP jeep and driver. Keep all 32 headings for the baked
  shadows and rotate the remaining angle for continuous steering.
  Record source, checksum, layout and license
  alongside imported sheets. Use the existing city block sprites and
  draw streets, concrete and runway markings from scene geometry.
- Keep capture, handoff, flight tuning and mission policy game-owned;
  reconsider shared kit interfaces after a second concrete use. Exercise
  blocked exit, valid boarding, no stale input after handoff, low-speed
  and off-runway takeoff rejection, obstacle clearance, gate pursuit
  boundaries, finish and retry in fixed-tick tests. Use screenshots for
  legibility and a hand playtest for handling and timing. A first-time
  player should be able to find the jet, take off, and steer back over
  town without coaching. The first slice is the flight test, not a
  commitment to change the existing project's work order.
