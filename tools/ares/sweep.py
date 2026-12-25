#!/usr/bin/env python3
"""Short races in ares in which every pair of settings occurs, on every course: what random runs seldom meet (docs/testing.md).

    sweep.py ROM [SECONDS [AT_ONCE]]     45 seconds each, two emulators at once: 75 races, about half an hour

Five settings of five values each in 25 races (every pair of values of any two of them once), three courses. Nothing is drawn.
A line a race: its options, the races started, the least memory left and the largest piece of it (KiB), and what went wrong. The
exit status is 1 if anything did: an assertion or exception, a tick refused, no race at all, objects left out for want of memory."""
import concurrent.futures
import os
import re
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
MODES = ("", "multiplayer=1 autopilot=1", "multiplayer=1 time_trial=1 autopilot=1", "time_trial=1 autopilot=1", "spectator=1")
OTHERS = ("", "mirror=1", "unfiltered=1 effects_off=1", "japanese=1 fps=1", "fit_w=-20 engine_vol=1 mirror=1")
SETTINGS = ("weather=%d", "resolution=%d", MODES, "superspeed=%d", OTHERS)
BAD = re.compile(rb"assert|exception|stopped at|rejected|refused|no memory", re.I)


def races():
    for course in range(3):
        for a in range(5):
            for b in range(5):
                values = [a, b] + [(a + k * b) % 5 for k in (1, 2, 3)]
                yield " ".join(["settings=0 course=%d" % course] + [s % v if isinstance(s, str) else s[v] for s, v in zip(SETTINGS, values)])


def race(work, rom, seconds, number, options):
    one = os.path.join(work, "%d.z64" % number)
    subprocess.run([sys.executable, "-I", os.path.join(ROOT, "tools/test_opts.py"), rom, one, *options.split()], check=True, stdout=subprocess.DEVNULL)
    env = dict(os.environ, ARES_NO_RDP="1", ARES_DISPLAY=":%d" % (81 + number))
    log = subprocess.run([os.path.join(ROOT, "tools/run-ares.sh"), one, "--timeout", str(seconds), "--until", "ASSERTION"], env=env,
                         stdout=subprocess.PIPE, stderr=subprocess.STDOUT).stdout
    os.remove(one)
    least = lambda pattern: min(map(int, re.findall(pattern, log)), default=0)
    started, skipped = log.count(b"GAME race started"), max(map(int, re.findall(rb"skipped (\d+)", log)), default=0)
    wrong = sorted({line.decode(errors="replace").strip() for line in log.splitlines() if BAD.search(line)})[:3]
    if not started:
        wrong.append("no race started")
    if skipped:
        wrong.append("%d objects left out" % skipped)
    print("%-150s races %d, left %d, piece %d%s" % (options, started, least(rb"heap low (\d+)"), least(rb"block (\d+) KiB"),
                                                    "".join("\n    WRONG: " + w for w in wrong)), flush=True)
    return bool(wrong)


def main():
    rom, seconds, at_once = sys.argv[1], int((sys.argv + ["45"])[2]), int((sys.argv + ["", "2"])[3] or 2)
    with tempfile.TemporaryDirectory(prefix="sweep-") as work, concurrent.futures.ThreadPoolExecutor(at_once) as pool:
        wrong = sum(pool.map(lambda r: race(work, rom, seconds, *r), enumerate(races())))
    print("%d of 75 went wrong" % wrong)
    sys.exit(wrong > 0)


if __name__ == "__main__":
    main()
