# Rollback: what a networked client does

How a networked game in Pocket Lab keeps every screen close to the truth,
and what a game has to supply. The first half is about ideas and would
apply to any engine. The [second half](#in-the-kit) maps them to our code.

## The model

The host runs the real game. Every tick it uses each player's controls for
that tick, steps the world, and sends out the result: a **snapshot**.

News takes time to travel, so a client can't wait for it. Each client
**runs a little ahead of the host** and simulates the whole world itself.
When a snapshot arrives, it goes back to that tick, takes the host's state,
and simulates every tick again up to the present.

```
host's tick           100
snapshot heard         97      the newest news
client's present      103      what the player sees

on a new snapshot:  restore 97, then simulate 98, 99, 100, 101, 102, 103
```

Players see their own controls act at once, and everything on the screen
belongs to the same tick.

## The rules

Each rule says what goes wrong without it.

### 1. Simulate everything, together

Roll back and simulate every object that can move or be touched, in the
same steps and the same order as the host.

It's tempting to simulate only the player's own object and to draw the rest
from past snapshots. Then one screen shows two moments. Cars that are side by
side look far apart, and your own car hits others where they used to be, so the
host keeps correcting it.

Leaving something out is an optimization. Measure the cost first. An
object that is left out is shown in the past, so keep it away from anything
it could collide with.

### 2. Run just far enough ahead

A client's controls for a tick have to reach the host just before the host
runs that tick. Too late, and they are lost. Too early, and everything on
screen is a longer guess than it needs to be.

Only the host can see how early they arrive, so it reports that in each
snapshot. The client moves its clock to suit, rarely and a tick at a time.
See [clocks and input timing](../src/features/PLAN.md#clocks-and-input-timing).

### 3. The clock moves with time, not with the mail

The present moves one tick per tick. Snapshots arrive unevenly: none in one
tick, two in the next. They decide what is known, never which tick is
shown. If arrivals move the clock, uneven mail becomes uneven motion.

### 4. Number everything

Every input and every snapshot carries the tick it is for. Use an input on
its own tick. When one is missing, host and client both repeat the last
one, so they agree about the gap. Ignore a snapshot older than the newest.

### 5. Restore all of it

The state in a snapshot is everything that decides what happens next, and
the controls each object was last given. Anything left out keeps its value
from the abandoned timeline, and the client drifts from the host in ways that
are hard to trace.

When a snapshot leaves an object out, to save bandwidth, that object can't
keep its present state: it has to go back to the same tick as the others.
Keep the client's own copy of the world at the last snapshot, step the copy to
the new one, and then put in what arrived.

### 6. Guess the others simply

Nobody knows what another player will do in the next few ticks. "The same as
last time" is a good guess, because people change their controls far less
often than sixty times a second. A computer player can be guessed better from
its goal than from its controls.

The guess is wrong for as long as the news takes to arrive. It gets worse
with delay, and it is worst for sudden changes.

### 7. Correct the simulation at once, and the picture gradually

When a guess was wrong, the simulated object jumps to where it belongs
immediately. The drawing glides there over a few frames. Compare the old
picture with the new timeline **at the same tick**: ordinary motion isn't an
error. Never feed the drawn position back into the simulation. A very large
correction is better shown as a jump.

### 8. A tick may run many times, its effects once

Sounds, sparks and tyre marks play the first time a tick is shown, not
each time it is simulated. Effects that can't be taken back, such as a
death or a score, wait for the host.

### 9. The host decides

Scores, purchases, joining, leaving and the start of a race aren't guessed.
Objects that appear or disappear are the host's too: a simulated tick on a
client doesn't create or remove anything the rules depend on.

### 10. Stop when the news stops

A client that has heard nothing for a second is only making things up. It
waits.

## How to tell that it works

- **Steady controls give no corrections.** If nobody changes their controls,
  each screen shows exactly what the host then does, contact included. Any
  difference is a bug in what is restored or in the order of steps, not network
  delay. This is the best single test.
- **After a change, screens agree again** once the news has travelled.
- **Compare two screens at the same moment**, not just one screen with the
  host. Players sitting side by side do.
- **Make arrivals uneven in the test.** A test in perfect lockstep hides
  timing faults.
- **Use drivers who change their minds.** Steady ones make guessing look
  better than it is.

What remains is honest: two players with different delays run different
distances ahead, so their screens differ by that many ticks.

## In the kit

[`features/rollback.h`](../src/features/rollback.h) has the shared parts. A
game keeps its own messages and rules.

| Part | Does |
|---|---|
| `RollbackClient` | The whole client loop: clock, sending inputs, their history, going back, simulating to the present, effects once, smoothing |
| `InputQueue` | The host's side of rule 4, and the report for rule 2 |
| `SnapshotTiming` | The first fields of every snapshot |
| `RollbackBody` | Something simulated and drawn, with its smoother |
| `RollbackGame` | What a game supplies, below |

| A game supplies | Expected |
|---|---|
| `restore_snapshot` | Every body at the newest snapshot, with its last controls (rule 5) |
| `collect_bodies` | All of them, in the host's order (rule 1). They have to outlive the tick. |
| `apply_local_input` | The player's controls, from the bytes the game encoded |
| `guess_controls` | Optional: something better than "the same as last time" (rule 6) |
| `send_input` | One message per input, with its tick |
| `get_pace` | Optional: when the clock may change freely, and when it must not wait |

In each body's step, ask `SceneTree::allows()` before playing an effect
(rule 8). Draw the body at its pose plus `smoother.get_offset()` (rule 7).

The smallest complete example is the runners in
[`multiplayer_tests.cpp`](../tests/multiplayer_tests.cpp).

### Who follows it

- **Time to Spare** follows all the rules. Every snapshot has every car, so
  the second half of rule 5 doesn't come up.
  `rally_net_tests report` prints what the drivers see for a range of delays.
- **Town Sweep** has its own older loop. It simulates everything, but takes
  the other vehicles only as far as the host's tick and the player's own tank
  further, which breaks rule 1. Its snapshots leave vehicles out, so it needs
  the second half of rule 5, which the kit doesn't have yet.
