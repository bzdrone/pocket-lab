# Wheels Up 2D

Start on foot in Port Calloway. Walk up to the orange Bruiser and press
**E** or the **top face button** when `GET IN` appears above it. Take
as long as you like to practice walking and turning. Stealing the car
starts the chase, even if you stay parked. Release any held movement,
then accelerate. Use that same button to get out and board the Strix.

Port Calloway has eight north–south streets and four east–west streets
spaced 520 pixels apart. Choose any route. The map shows you in white,
active police in red and the gate in amber. The HUD arrow points toward
the gate. The second street from the north continues east past the fields.
Break through the barrier and turn north onto the apron.
Park near the Strix, get out, and walk to its cockpit to board. Follow
the yellow taxi line north, slow for the turn, then point east within
runway 09's centre lane. Hold throttle until liftoff. Once clear, bank
right and follow the HUD arrow back over the marked circle in town.
Flying over the circle at altitude ends the run.

### Police tactics

The three bars count dispatched cruisers. The Bruiser can reach 320
pixels per second. Speed limits stay fixed even if you pull away.
The siren fades when you open a gap. The red warning and flashing
chevrons show where a reserve plans to enter. Change speed or turn
away to make it miss.

| Profile | Top speed (px/s) | Reaction | Tactic |
|---|---:|---:|---|
| Trail | 290 | 0.45 s | Follow by road and leave room at speed |
| Cross | 280 | 0.40 s | Signal for 0.55 s and drive through the predicted crossing |
| Block | 315 | 0.30 s | Signal for 0.50 s and briefly occupy one side of the road |

Reserves wait on north–south streets. They estimate when you will cross
their street, commit to the crossing, then pursue. They can also join
directly if you pass their post. City police stop at the gate. Breaking
the barrier sounds the alarm immediately. The MP jeep waits three seconds
before leaving its post, then pursues you inside the base at up to 200 px/s.
The HUD counts down to dispatch. How soon the jeep reaches you depends on
where you drive and park. Crossing the gate again cannot restart the delay.

### Capture

The `BREAK CONTACT` bar fills while a pursuer is within 54 pixels and
you're on foot or travelling below 76 px/s. Get clear or pick up speed
in a vehicle to empty it. A full bar means you're caught.

| Controlled body | Time to fill an empty bar |
|---|---:|
| Bruiser | 1.6 seconds |
| Driver on foot | 4 seconds |
| Strix | 5 seconds |

The bar resets when you cross between city and base, the first time you
get out inside the base, and when you board the Strix. Otherwise, getting
in or out of the car during close pursuit keeps the bar at the same
percentage and changes how fast it fills. Pursuit ends at ground clearance.

```sh
pl run wheels_up          # the complete foot → car → foot → jet run
pl run wheels_up_flight   # practice from the apron in the jet
```

Both names also work with `pocket_lab --scene NAME` in an existing build.
The main menu lists Wheels Up on page one and Wheels Up / Flight Practice
on page two.

| Action | Keyboard | Gamepad |
|---|---|---|
| Steer / bank | Left / Right | Left stick or D-pad left/right |
| Throttle | Up | Right trigger, bottom face button or D-pad up |
| Brake / car reverse | Down | Left trigger, right face button or D-pad down |
| Handbrake (car) | Space | Right shoulder |
| Turn on foot, including in place | Left / Right | Left stick or D-pad left/right |
| Walk forward / back up | Up / Down | Right / left trigger, bottom / right face button or D-pad up/down |
| Get out / get in | E | Top face button |
| Retry | R or Enter | Start |

The car must be stopped or moving slowly with at least one clear door.
You exit facing the same direction as the car. The small amber arrow
ahead of the driver shows which way you will walk. Steering reverses
when backing up, as in the car. Release movement to stop immediately.
On foot you can get back in the car or board the jet from near its
cockpit. An amber ring marks the cockpit and the HUD shows `GET IN STRIX`
when you're within 45 pixels and the path is clear. Press interact to board.
Release held movement after a handoff to control the new body.
If you board while holding movement, the jet stays parked and shows
`RELEASE MOVEMENT TO TAXI`. Release the controls, then apply throttle.
Retry works at any point and starts the selected scene over.

The jet lifts automatically when lined up and fast enough. It climbs on
its own and flies at cruise power without throttle; holding throttle
makes the airborne turn wider. The altitude display is relative to the
prototype's cruising height. Hitting an obstacle during the low part of
the climb or leaving the flight area ends the run.

`scenes/wheels_up.scene` owns the escape layout; `escape.cpp` owns the
active body assignment, ground movement and handoff rules. `pursuit.cpp`
handles the response zones, the city road graph and police profiles, and capture. The
standalone apron layout is `scenes/wheels_up_flight.scene`. Both use `flight.cpp` for
taxi, flight and finish rules. Camera lead, aircraft scale, shadow and
burner are presentation only. Both scenes use the [Strix and burner sheets](../../assets/sprites/README.md#wheels-up-aircraft).
The canopy closes on boarding. The jet and its shadow rotate continuously,
with a separate flame that flickers at half and full power.

The [ground sheet](../../assets/sprites/README.md#wheels-up-ground-sprites)
covers the Bruiser, police cruiser, MP jeep and driver. Each uses the
nearest of 32 headings and rotates the remaining angle in `ground_sprite.h`.
Braking lights the Bruiser's tail lights. Each light bar flashes in sync
with its glow and goes dark when idle. The driver takes alternating steps
based on distance traveled. The city reuses Pocket Lab block sprites.

## Sound

The [score](../../assets/music/wheels-up/) plays the title once while
you approach the car. Stealing it starts the city loop. The gate brings in the
base loop, and liftoff switches to the flight theme. Escape and failure
each have a one-shot ending. Practice starts with the base loop and taxi
engine, without sirens.

The [effects](../../assets/sfx/wheels-up/) follow speed, tyre slip,
door and canopy changes, walking distance and jet power. The gate impact
starts a two-second alarm. The MP siren starts at dispatch and plays
during the pursuit inside the base.
The Audio node runs after the simulation and only changes tracks when
the selected clip changes. Scene exit fades the active tracks.

## Tests

`wheels_up_tests` walks to the car, steals it and completes the escape
through boarding and flight. It also checks handoffs, takeoff, dispatch,
jeep travel time, capture and retry. First-run guidance, chase balance,
handling and handheld controls still need a hand playtest. See the
[first playable plan](../../PLAN.md#wheels-up-2d--proposed-first-playable)
for the scope and open work.
