# Wheels Up 2D — flight test

This is the first implementation slice, not the whole escape mission.
The test starts in the Strix on the apron at Halberd Field. Follow the
yellow taxi line north, slow down for the turn, then point east within
runway 09's centre lane. Hold throttle until liftoff. Once clear, bank
right and follow the HUD arrow back over the marked circle in town.
Flying over the circle at altitude ends the run. Restart works at any
point.

```sh
pl run wheels_up
# Or launch an existing build directly:
./build/windows-native/pocket_lab.exe --scene wheels_up_flight
./build/native-release/pocket_lab --scene wheels_up_flight
```

| Action | Keyboard | Gamepad |
|---|---|---|
| Steer / bank | Left / Right | Left stick or D-pad left/right |
| Throttle | Up | Bottom face button or D-pad up |
| Ground brake | Down | Right face button or D-pad down |
| Retry | R or Enter | Start |

The jet lifts automatically when lined up and fast enough. It climbs on
its own and flies at cruise power without throttle; holding throttle
makes the airborne turn wider. The altitude display is relative to the
prototype's cruising height. At low altitude the jet can still hit a
ground obstacle. A collision during that part of the climb or leaving
the flight area ends the run.

`scenes/wheels_up_flight.scene` owns the test layout. `flight.cpp` owns
fixed-tick taxi, flight and finish rules; camera lead, aircraft scale,
shadow and burner are presentation only. The jet is a drawn placeholder;
the scene reuses Pocket Lab's city block sprites. There is no car,
boarding, pursuit, or menu entry in this slice.

`wheels_up_tests` drives the real scene from taxi to finish at fixed
ticks, checks runway and speed requirements, and tests ground, low and
cleared obstacle encounters and retry. Camera feel, first-run legibility
and handheld controls still need a hand playtest. See the
[proposed first playable](../../PLAN.md#wheels-up-2d--proposed-first-playable)
for the follow-on slices.
