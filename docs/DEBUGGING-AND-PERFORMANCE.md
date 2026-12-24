# Debugging and performance

How to find out why something looks wrong or runs slowly. The rule for both:
**show the cause before changing code.** A change that makes a symptom go
away without an explanation often moves it somewhere else.

## From a symptom to a cause

1. **Get a recording.** Debug and test sessions record themselves, and
   `--replay` plays the same run again, tick for tick. See
   [local replay](PLAYTESTING.md#local-replay-experiment-sdl3), and
   [several windows](PLAYTESTING.md#several-windows) with
   `scripts/pl party replay K` for networked games.
2. **Turn the symptom into a number.** "It jitters" becomes "how far did each
   car move this tick, against its speed?" Count it on every tick.
3. **Find a control.** Look for a window, device or object without the
   problem, and ask what is different about it. If only the host's window is
   smooth, look at what the host doesn't have to wait for.
4. **Explain it, then test the explanation on the same data.** It has to
   predict when the symptom appears and when it doesn't. Counting how many
   of the cases it explains is much stronger than finding a few that fit.
5. **Try the fix on the data too,** before writing it into the game. A few
   lines of Python over the printed values will often do.
6. **Write a test that fails,** then make the change.
7. **Compare old and new on the same scenario,** including a hard one.

### Printing values from a replay

GDB can print state on every tick without changing the program. Break on a
function, not a line number, so the script survives edits:

```gdb
set pagination off
python
class Tick(gdb.Breakpoint):
    def stop(self):
        car = gdb.parse_and_eval("pocket::find_rally_car(this->get_tree(), 0)")
        if int(car) == 0:
            return False  # no cars yet
        print("TICK", gdb.parse_and_eval("present_tick"), car["position"]["x"], car["velocity"]["x"])
        return False  # carry on
Tick("pocket::RallyStage::step_client")
end
run
```

```bash
SDL_VIDEO_DRIVER=offscreen SDL_RENDER_DRIVER=software SDL_AUDIO_DRIVER=dummy \
  gdb -q -batch -x ticks.gdb --args build/windows-debug/pocket_lab.exe --watchdog 0 --replay FILE
```

- The three variables keep the replay from opening a window or making sound.
- `--watchdog 0` is needed because stopping makes frames slow.
- Measure a stretch of the run and stop there. Several recordings can be
  played at the same time.
- A replay stops when the program sends something else than it did in the
  recording. After a change to a networked game that can happen on purpose, so
  measure the old behaviour first.

### Traps

- **A rig in perfect lockstep hides timing faults.** Give test connections
  uneven arrivals and unequal delays.
- **Easy opponents hide wrong guesses.** Include players who brake and
  swerve at random.
- **The first and the last value aren't a trend.** Look at the whole series.
- **Drawing can be at fault too.** Compare the simulated and the drawn
  position before blaming the network.

## Finding hot spots

Don't pick what to optimize by reading the code. Take samples: stop the
program many times a second and see where it is.

### With GDB, on any system

[`scripts/gdb_profile.py`](../scripts/gdb_profile.py) needs nothing but GDB:

```bash
./rally_net_tests.exe eight_stages &        # something that runs long enough
gdb -q -batch -ex "py PID, SECONDS = 1234, 20" -x scripts/gdb_profile.py rally_net_tests.exe
```

On Windows, `tasklist` shows the process id. The output lists the share of
samples in each function including what it calls, in the function itself, and
the innermost calls together.

It takes 10 to 40 samples a second. That's enough to find something that takes
a tenth of the time, and too few to compare differences of a few percent.
GDB slows the program down, so use the shares, not the running time.

### Other tools

| Tool | Where | Good for | Notes |
|---|---|---|---|
| `perf record -g`, `perf report` | Linux | The same question with thousands of samples a second and little slowdown | In WSL it has to match the kernel |
| `bpftrace` | Linux | Timing or counting calls to one function, system calls and scheduling, through eBPF probes | Needs root |
| `gprof` | GCC builds | Exact call counts | Needs a build with `-pg`, which slows small functions most |
| Windows Performance Recorder (`wpr`) | Windows | Waiting, drivers and what other programs do | Needs an administrator, and doesn't read GCC's debug information |
| `std::chrono` around one call | Anywhere | The cost of something known, over many runs | `rally_net_tests report` does this for a client's tick |

Ask before installing any that are missing.

### Judging the result

- **Use an optimized build for costs.** Debug builds are several times
  slower and make small inline functions look expensive. A debug build is fine
  for finding where to look.
- **Compare with the budget.** A tick has 16.7 ms at 60 Hz, on the slowest
  device we support, not on a development PC.
- **Check that results are identical** after a speedup. Solo games have
  fingerprint tests that hash every tick.
- **Take a new sample afterwards.** The next hot spot may be a different kind.

### An example

Once clients simulated every car, one rally test took 102 s. Sampling showed
64% of the time in the search for the nearest road segment, which looked at
the whole course twice per car and tick, and 17% in finding nodes by group.
Skipping road that is too far away gave the same results exactly, and the test
took 16 s. Group lookups are now about a third of the time, and are the next thing
to look at.
