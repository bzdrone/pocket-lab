"""Finds hot spots in a running program with nothing but GDB.

Stops the program many times a second, notes the call stack, and lets it go
on. A function that shows up in 60% of the stacks takes about 60% of the time.

    gdb -q -batch -ex "py PID, SECONDS = 1234, 20" -x scripts/gdb_profile.py PROGRAM

PID is the running program's process id and PROGRAM its file. Only the thread
that runs main() is counted. Expect 10 to 40 samples a second, so differences
of a few percent mean little. Use a build with debug information; in an
unoptimized one, small inline functions look more expensive than they are.
"""

import collections
import time

import gdb

SETTINGS = ("pagination off", "confirm off", "print thread-events off", "print inferior-events off")
TOP = 14


def main_stack():
    """Function names in the thread that runs main(), innermost first."""
    for thread in gdb.selected_inferior().threads():
        thread.switch()
        names, frame = [], gdb.newest_frame()
        while frame is not None and len(names) < 80:
            names.append(frame.name() or "?")
            frame = frame.older()
        if "main" in names:
            return names
    return []


def show(title, counts, samples):
    print("\n" + title)
    for name, count in counts.most_common(TOP):
        print("%5.1f%%  %s" % (100.0 * count / samples, name[:150]))


def profile(pid, seconds):
    for setting in SETTINGS:
        gdb.execute("set " + setting)
    inside, itself, paths = (collections.Counter() for _ in range(3))
    samples = 0
    end = time.time() + seconds
    while time.time() < end:
        try:
            gdb.execute("attach %d" % pid, to_string=True)
        except gdb.error as error:
            print("The program can't be sampled any more: %s" % error)
            break
        try:
            stack = main_stack()
        except gdb.error:
            stack = []  # caught where the stack can't be read
        gdb.execute("detach", to_string=True)
        if stack:
            samples += 1
            itself[stack[0]] += 1
            inside.update(set(stack))
            paths[" < ".join(stack[:4])] += 1
        time.sleep(0.01)
    print("%d samples" % samples)
    if samples:
        show("In the function or anything it calls:", inside, samples)
        show("In the function itself:", itself, samples)
        show("Innermost calls:", paths, samples)


profile(PID, SECONDS)  # noqa: F821, set on the command line
