# Wheels Up 2D

Drive the Bruiser from Port Calloway through the gate at Halberd Field.
Park near the Strix, get out, and walk to its cockpit to board. Follow
the yellow taxi line north, slow for the turn, then point east within
runway 09's centre lane. Hold throttle until liftoff. Once clear, bank
right and follow the HUD arrow back over the marked circle in town.
Flying over the circle at altitude ends the run. The cruiser follows
roads but stays outside the gate. Crossing the gate sounds the base
alarm, and the MP jeep pursues whichever body you're controlling on the
ground. Pursuit ends once the jet clears ground obstacles.

If a pursuer stays near you for 1.6 seconds while you're slow or on foot,
you're caught. The `BREAK CONTACT` bar shows that countdown. Move away
or pick up speed to clear it; a single bump isn't an automatic loss.

```sh
pl run wheels_up          # the complete car → foot → jet run
pl run wheels_up_flight   # practice from the apron in the jet
```

Both names also work with `pocket_lab --scene NAME` in an existing build.

| Action | Keyboard | Gamepad |
|---|---|---|
| Steer / bank | Left / Right | Left stick or D-pad left/right |
| Throttle | Up | Right trigger, bottom face button or D-pad up |
| Brake / car reverse | Down | Left trigger, right face button or D-pad down |
| Handbrake (car) | Space | Right shoulder |
| Walk | Arrow keys | Left stick or D-pad |
| Get out / get in | E | Top face button |
| Retry | R or Enter | Start |

The car must be stopped or moving slowly with at least one clear door.
On foot you can get back in the car or board the jet from near its
cockpit. Release held movement after a handoff to control the new body.
Retry works at any point and starts the selected scene over.

The jet lifts automatically when lined up and fast enough. It climbs on
its own and flies at cruise power without throttle; holding throttle
makes the airborne turn wider. The altitude display is relative to the
prototype's cruising height. Hitting an obstacle during the low part of
the climb or leaving the flight area ends the run.

`scenes/wheels_up.scene` owns the escape layout; `escape.cpp` owns the
active body assignment, ground movement and handoff rules. `pursuit.cpp`
handles the response zones, the road-following cruiser, and capture. The
standalone apron layout is `scenes/wheels_up_flight.scene`. Both use `flight.cpp` for
taxi, flight and finish rules. Camera lead, aircraft scale, shadow and
burner are presentation only. Vehicles use placeholder art; the city
reuses Pocket Lab block sprites. There's no menu entry yet.

`wheels_up_tests` drives the scene from the starting car through boarding
and flight to finish. It also checks handoff and takeoff rules, pursuit
at the gate, capture and retry. First-run guidance, chase balance,
handling and handheld controls still need a hand playtest. See the
[first playable plan](../../PLAN.md#wheels-up-2d--proposed-first-playable)
for the scope and open work.
