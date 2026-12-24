# Playtesting Pocket Lab

[Project README](../README.md) · [Build and run](BUILD.md) · [Debugging and performance](DEBUGGING-AND-PERFORMANCE.md)

Run the commands from the repository root.

[Test scenes](#test-scenes) · [Screenshots](#screenshots) · [Replays](#local-replay-experiment-sdl3) · [Several windows](#several-windows) · [Online sign-in](#online-sign-in)

## Test scenes

The window shows the 720×480 game screen, letterboxed to fit if the
window is resized. Esc quits; F1
shows the collision shapes (blue static, orange characters, green
areas, white tops on one-way platforms) and Town Sweep's road graph.
The bottom line shows the video driver and how many pen, touch and mouse
events have arrived.

- **`menu`** opens by default on desktop and handheld. Time to Spare,
  Town Sweep, Wheels Up, Boy Band Brawl: Afterparty Tag and Input Test
  share one screen. Use up/down to move and Enter, Space or the south
  face button to play. Click or tap any title or button directly.
  E or the north face button opens
  Online. T or the left shoulder button opens [Replays](#local-replay-experiment-sdl3)
  on SDL3. Esc, Select or Guide quits from the main menu. Prompts start
  with keyboard controls, even with a pad attached. Plugging in a pad
  after launch or using one switches the prompts to gamepad controls.
- **Menu controls** — Enter, Space or the south face button accepts a
  selection. In Online, Servers, Room and Replays, use the upper-right
  Back button, Esc, the east face button, Select or Guide to return to
  the main menu. Cancel resumes play when paused. In Room, Back keeps
  you connected. Choose Leave Room or Close Room to end the session.
- **Servers** — Once signed in, press B on the keyboard or the right
  shoulder button to browse rooms. Use up/down to move through the
  list, scroll with the mouse wheel, swipe the list or drag the scrollbar.
  Release over a row to select it. The same shortcut reopens an active room.
  Players connect to the host directly, without encryption, so play with
  people you trust; see [what a room does not protect](SERVER-BROWSER.md#what-a-room-does-not-protect).
- **`afterparty`** is [Boy Band Brawl: Afterparty Tag](../games/afterparty/README.md),
  an offline 3v3 match. Pick a role, two traits and a habit with the
  arrows and Enter. Move with WASD and hold Space to fire. First to
  three tags wins.
- **`wheels_up`** starts on foot. Steal the Bruiser with E or the top face
  button, evade city patrols and break into Halberd Field. Use the same
  button to get out and board the Strix. Take off and bank back over Port
  Calloway to finish.
  The score follows the chase, base alert and flight. Engines, sirens and
  the alarm fade independently. Use `wheels_up_flight` to practice from
  the apron without pursuit.
  See the [Wheels Up README](../games/wheels_up/README.md).
- **`side`** (direct-launch test fixture): a yard twice the screen's width, with
  the camera following the player. Move with the arrows or A/D, jump
  with Space, W or Up, and pause with `Esc`, `P`, `Start`, `Select`, or
  `Menu` (Guide) (`PauseMenu` is opt-in per scene). The shed and garage
  roofs are jump-through; the fence is too tall to jump from the ground,
  so the way past it is off the garage roof to reach the leaf pile orb
  and clear the yard (`"YARD CLEAR"`). A patroller on the garage roof
  costs a life. On a touch screen, touch the top band to jump and hold
  the left or right half to move.
- **`townsweep`** (the menu's Town Sweep entry): clear four waves of
  enemy tanks and buggies in each of Old Town, Canal District and Main
  Street USA. Score carries over; between towns you get a fresh tank and
  recover one life, up to three. Clear all three for `TOUR CLEAR`; losing
  your last life ends the tour. R, Enter or a tap starts over. Left/right
  turn the tank, up/down drive it, and Space, Z or J fire. Holding a
  pointer steers and fires. See the [Town Sweep README](../games/town_sweep/README.md).
  For the in-process server and client experiment, try
  `--scene townsweep --wingman --replicate reduced` and see
  [selective replication and prediction](../games/town_sweep/README.md#selective-replication-and-prediction).
- **`time_to_spare`**: top-down rally across eight timed stages on tarmac,
  gravel, mud and ice. Bank the seconds left after each stage and spend them
  on tyres or an engine upgrade between stages. Clear Stage 8 to see the
  local Top 10 ranked by unspent time; no sign-in or initials required.
  See [its README](../games/time_to_spare/README.md) for controls and save details.
- **`input`**: draw with a pen, the mouse or a finger, or plug in a
  gamepad. Dot size follows pressure and colour follows tilt; the pen's
  eraser end clears it. The readout shows the pointer's kind, position,
  pressure, tilt and eraser state, plus connected gamepad name, SDL3
  face labels, 4-button diamond, bumpers, triggers, D-pad and sticks.
  Exit via `Esc`, `Select` / `Menu` (Guide), or the on-screen `MENU` /
  `QUIT` button.
  Use it to check what a new device or controller passes through.

- **`online`**: optional guest sign-in (the menu's `ONLINE` button). Signed
  out by default; see [Online sign-in](#online-sign-in).

## Screenshots

`pocket_lab --scene townsweep --screenshot shot.png --frames 30` opens the
window, saves frame 30 as a PNG and quits: a way to check what the game
draws without watching it.

## Local replay experiment (SDL3)

Desktop SDL3 starts recording at launch for the main menu and built-in
game scenes. Menu navigation, game changes, retries and visits to Online
stay in one session. Quit normally or open **Replays** from the menu
with T, Tab, the left shoulder button or a click to finish the recording.

- The newest recording appears first. Use up/down to select, left/right
  to page and Enter, Space or the south button to play. You can tap a row.
- Playback starts in a fresh game world inside the same window. Esc,
  the east button, Select or the Stop area on the bottom right returns
  to the library.
  Back from the library starts a new session at the main menu.
- Playback and browsing are outside capture. The library also opens older
  automatic Wheels Up recordings. Use `--no-auto-record` to browse without
  recording. Headless runs, screenshots and SDL2 builds skip capture.
- Sessions record what the outside world answered, at the call that
  asked: each socket call's result and received bytes, the local address
  lookup, the account's view of each finished online request, saves and
  the local clock. Playback answers from the recording and never opens a
  socket, sends a request or touches a file, so a hosted or joined room
  plays back as it ran. Access and refresh tokens are never recorded;
  player IDs, display names, addresses and service replies are, so check
  a recording before you share it.
- Opening **Replays** leaves any room, settles any request in progress and
  holds score reporting until you return to the menu.

Look in `replays/auto/` under the save directory (on Windows,
`%APPDATA%\PocketLab\replays\auto`, or under `--save-dir DIR`).
Files stay local. At session start and finish the game keeps up to 20
newest automatic recordings totalling at most 100 MiB. An individual
capture over that limit is abandoned. Interrupted automatic files ending
in `.part` expire after 24 hours. To keep a favourite, copy it elsewhere
or rename it outside the `session-<digits>.replay` and legacy
`wheels-up-<digits>.replay` patterns. Cleanup
checks both the filename and automatic recording header. Explicit
recordings and traces are excluded.

To play the newest run from PowerShell with the same build and content:

```powershell
$recent = Get-ChildItem "$env:APPDATA\PocketLab\replays\auto" -Filter 'session-*.replay' |
    Sort-Object LastWriteTime -Descending | Select-Object -First 1
if ($recent) { .\build\windows-native\pocket_lab.exe --replay $recent.FullName }
```

Manual recording and playback work with `--scene wheels_up` and
`--scene townsweep` (the original Old Town arena). Press Esc or the
controller's Back button to finish. Recording overwrites the named file.

```sh
pocket_lab --scene wheels_up --record build/chase.replay
pocket_lab --scene wheels_up --replay build/chase.replay
pocket_lab --scene townsweep --record build/town-run.replay > build/town-record.txt
pocket_lab --scene townsweep --replay build/town-run.replay > build/town-replay.txt
```

Version 2 captures frame timing, bound keyboard input and the active
gamepad's logical buttons, sticks, triggers and connection changes.
Playback works without a controller. The reader also accepts version 1
keyboard recordings. Automatic version 3 sessions add the start scene,
visited screens, duration, online state and mouse, touch and pen input.
Version 4 adds the outside answers above; version 3 sessions still play
back offline. Use the same executable, scene content and machine.
Explicit recording runs in a window with saves and online services
disabled. Compare `replay probe:` lines every 60 frames and at exit.
Wheels Up reports the controlled body's position and heading. The
simulation trace examples below use Old Town's instrumentation.

### Trace comparison

Run the same recording twice to create a reference trace and check it:

```sh
pocket_lab --scene townsweep --replay build/town-run.replay --record-trace build/town-ref
pocket_lab --scene townsweep --replay build/town-run.replay --validate-trace build/town-ref
```

The prefix names two files, `build/town-ref.sim.trace` and
`build/town-ref.local.trace`. The simulation stream samples active vehicle
position and health and bot RNG draws. The local stream samples elapsed
time and physics step count for each rendered frame. Both use exact,
ordered bytes. Validation reports the first differing sample with the
frame, tick, payload byte offset, and expected and actual bytes. It
exits unsuccessfully if a trace ends early or has data left over.

`--record-trace` also works alongside `--record`. To add trace calls
while investigating a difference, regenerate the reference trace with the
new calls in place. The input recording itself is separate; if the replay
boundary hasn't changed, it can be used again.

### Several windows

`scripts/pl party [N]` builds the debug preset and opens N windows (2 to
4, default 4) on this computer, each with its own save directory
`build/party/p<K>` and its own `--server-port`. The first run signs each
window in as a new guest on the development service (`--service-url URL`
picks another, such as a local game service). The windows are packed
together from the upper left of the display: two side by side, three or
four in two rows. Window 1 hosts a room with a fresh name, the others
find and join it, and once all are in the room opens the rally
(`--room-scene NAME` for another game). Each window records its own
session; `scripts/pl party replay K` plays window K's newest recording
alone, and `--gdb` runs it under GDB. The launch options behind this are
`--host-room NAME --players N` and `--join-room NAME`, recorded with the
session so playback meets the room the same way.

`--window-tile K/N` does the tiling, and works for any windows you start
yourself: it places this one as window K of N (up to 4) and puts the
number in its title. The window keeps its normal 720×480, so the picture
isn't scaled, and shrinks only if that doesn't fit. It uses the display
the window opens on, less the taskbar. Desktops that don't let programs
place their own windows, such as Wayland, may ignore it.

Add `--autoplay` (`scripts/pl party 4 --autoplay`) and every window plays
itself: the rally driver presses the same actions a keyboard player uses,
steering with the kit's `PathFollower` along the stage, fits the next
surface's tyre in the Service Park when it can, readies up, and after the
final standings returns to the room. In solo play it starts a new rally.
Town Sweep (`--room-scene townsweep`) is played by the bot that drives its
enemies, in a role of its own; the host starts the next tour. Autoplay is
recorded with the session too.

To playtest with bots, take over any window: click it and press a game
control. It is yours at once, and stays yours until the window loses the
keyboard; then its bot plays on. Clicking alone, Esc, P and F1 don't take
over. The title says who is playing, and only the window you are in is heard.
Take window 2, 3 or 4 to play as a client; window 1 is the host. Closing
window 1 closes the others, each saving its recording.

```sh
scripts/pl party 4 --autoplay                            # rally
scripts/pl party 2 --room-scene townsweep --autoplay     # Town Sweep
```

`--replay FILE --screenshot OUT --frames N` saves what the window showed
at frame N, then stops. Debug builds stop in the debugger when one frame
runs over two seconds and print a warning without one (on Windows, GDB
stops in the watchdog's thread: `thread 1` then `bt` shows the frame).
`--watchdog SECONDS` changes the limit, and 0 turns it off.

## Online sign-in

Online features are optional: every game plays the same signed out, and
signed out the game sends no requests. The `ONLINE` screen signs in as a
guest of the game services backend's development deployment, a test service
whose players and scores may be reset at any time:
the game solves a small proof-of-work puzzle, gets a generated name such
as `Pilot 1350`, and saves the sign-in in `online-credential` in the save
directory: `%APPDATA%\PocketLab` on Windows, `pocketlab/save/` on the
handheld (its launcher passes `--save-dir`), `~/.local/share/PocketLab`
elsewhere, or `--save-dir DIR`. That file is the whole guest identity:
anyone holding it can play as that player, and deleting it (or `SIGN OUT`)
loses the guest for good. Windows (Schannel) and handheld builds (static
mbedTLS 3.6.8 with the device's system CA bundle) can both reach the service;
Linux desktop builds can enable it with `-DPOCKET_WITH_CURL=ON`.

If you finish Time to Spare signed in, or run out of retries (a DNF),
Pocket Lab also queues the score for the public online board. The
local Top 10 still works if you're offline, and the results screen shows
whether the online score is queued or posted. The service keeps your best
score and can publish your guest display name, opaque player ID, score and
finish date. A signed-in Windows finish posted to the development board end
to end on 2026-12-12. DNFs post the same way but have been tested
only against the local service.
See [docs/ONLINE.md](ONLINE.md).

To give the handheld a guest sign-in:

- **Separate guest (recommended when both devices play multiplayer):**
  1. Run `scripts/pl create login handheld`. It solves the sign-up puzzle on
     this computer and stages a fresh guest `online-credential` locally under
     `<save_dir>/handheld/` (no handheld connection needed yet), leaving this
     computer's sign-in untouched.
  2. When the handheld's share is reachable (as for `pl copy`), run
     `scripts/pl copy login handheld` to copy that staged guest to the
     handheld's `pocketlab/save/` (add `--replace` to overwrite a different
     guest).
- **Share this computer's guest:** sign in on Windows on the `ONLINE` screen
  (or run `scripts/pl create login pc`), then run `scripts/pl copy login` (or
  `scripts/pl copy login pc`). Both devices then hold the same player ID and
  refresh token, so signing out on one device does not sign out the other, and
  both cannot join the same multiplayer room together.

Use `scripts/pl show login` to inspect PC, staged handheld and handheld-device
logins locally without network requests or printing tokens, and
`scripts/pl check login` to verify them against the service (and refresh
changed display names). `scripts/pl create login local-gs [profile]` mints a
guest against `PL_LOCAL_URL` under `build/local-saves/<profile>`.
