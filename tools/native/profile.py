#!/usr/bin/env python3
"""The compiler's profile of the game and its code's order (docs/building.md, "The profile"; plan rows 130 and 131).

    profile.py run ROM            race in ares with a PROFILE=make ROM (ARES: the emulator), then as `read`
    profile.py read LOG...        the counts printed in the logs, added up, into tools/native/profile/NAME.gcda
    profile.py sections MAP       a build's pieces of code, from the linker's map, for tools/native/layout.c
    profile.py script ORDER LD    the linker's script LD with the pieces of ORDER (tools/native/layout.txt) first

The game is built with both (the Makefile's PROFILE=use). They hold counts of branches and names of functions, nothing of
the game's data. To be made again when much of the code a race runs has changed: what no longer matches is compiled and
placed as without them."""
import os
import re
import struct
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
OUT = os.path.join(ROOT, "tools/native/profile")
GCOV_TOOL = os.path.join(os.environ.get("N64_INST", ""), "bin/mips64-elf-gcov-tool")
# What a race is: every course with the computer at the wheel, a person's recorded driving, night, rain, two players.
RACES = ("course=0 spectator=1", "course=1 spectator=1", "course=2 spectator=1", "course=0 script=1",
         "course=1 spectator=1 weather=1", "course=2 throttle=1 weather=3", "course=0 multiplayer=1 autopilot=1")
TICKS = 1500
AT_ONCE = 3
# What the compiler takes for hot (made fast) and for cold (made small and put away from the rest): what runs more than
# 32 times in one of the game's ticks, less than once in 2 (most of a race's code runs once a tick or a frame: there each
# line of code fetched costs more than what is on it, and small is fast). In its terms: sum_max / 10000 (hot-bb-count-fraction), and
# runs / 20 (unlikely-bb-count-fraction); the console's counts come with neither.
HOT, COLD = 1 / 32, 2


def run(rom):
    with tempfile.TemporaryDirectory(prefix="profile-") as work:
        logs, running = [], []
        for i, race in enumerate(RACES):
            one = os.path.join(work, "%d.z64" % i)
            subprocess.run([sys.executable, "-I", os.path.join(ROOT, "tools/test_opts.py"), rom, one, "settings=0",
                            "profile=%d" % TICKS, *race.split()], check=True, stdout=subprocess.DEVNULL)
            logs.append(os.path.join(work, "%d.log" % i))
            if len(running) == AT_ONCE:
                running.pop(0).wait()
            running.append(subprocess.Popen([os.path.join(ROOT, "tools/run-ares.sh"), one, "--timeout", "240", "--until", "GCDAEND"],
                                            stdout=open(logs[-1], "w"), stderr=subprocess.STDOUT,
                                            env=dict(os.environ, ARES_DISPLAY=":%d" % (81 + i))))
        for p in running:
            p.wait()
        read(logs)


def read(logs):
    total = None
    with tempfile.TemporaryDirectory(prefix="profile-") as work:
        for i, log in enumerate(logs):
            text = open(log, errors="replace").read()
            if "GCDAEND" not in text:
                sys.exit("%s: no whole profile in it" % log)
            here = os.path.join(work, "log%d" % i)
            os.mkdir(here)
            for part in text.split("GCDAFILE ")[1:]:
                name = os.path.basename(part.split("\n", 1)[0].strip())
                data = bytes.fromhex("".join(re.findall(r"^GCDA ([0-9a-f]+)\s*$", part.split("GCDAEND")[0], re.M)))
                with open(os.path.join(here, name), "wb") as f:
                    f.write(data)
            if total is None:
                total = here
                continue
            both = os.path.join(work, "sum%d" % i)
            subprocess.run([GCOV_TOOL, "merge", "-o", both, total, here], check=True)
            total = both
        os.makedirs(OUT, exist_ok=True)
        ticks = TICKS * len(logs)
        for name in sorted(os.listdir(total)):
            data = bytearray(open(os.path.join(total, name), "rb").read())
            order = "<" if data[:4] == b"adcg" else ">"
            if struct.unpack(order + "II", data[16:24]) != (0xa1000000, 8):
                sys.exit("%s: no summary where GCC 16 has it" % name)
            data[24:32] = struct.pack(order + "II", int(ticks * 20 / COLD), int(ticks * 10000 / HOT))
            with open(os.path.join(OUT, name), "wb") as f:
                f.write(data)
            print("%s: %d bytes" % (name, os.path.getsize(os.path.join(OUT, name))))


def sections(name):
    text = open(name).read()
    text = text[text.index("Linker script and memory map"):]
    # " .text.name  0xaddress  0xsize  file": a long name has the rest on the next line
    for m in re.finditer(r"^ (\.text\S*)\s+0x([0-9a-f]+)\s+0x([0-9a-f]+) (\S+)$", text, re.M):
        if int(m[3], 16):
            print("%x %x t %s@%s" % (int(m[2], 16) & 0xffffffff, int(m[3], 16), piece(m[1]), re.search(r"([^/()]+)\)?$", m[4])[1]))


def piece(section):
    """A section's name without what a rebuild may change: where the compiler put it, the numbers of its copies."""
    return re.sub(r"^\.text\.(hot|startup)\.", ".text.", re.sub(r"\.(\d+)$", ".*", section))


def script(order, ld):
    text = open(ld).read()
    lines = ["        /* tools/native/profile.py script */"]
    for l in open(order):
        if not l.strip() or l[0] == "#":
            continue
        name, file = l.strip().split("@")
        if name.startswith(".text.") and not name.startswith(".text.unlikely."):
            name = ".text.hot%s %s" % (name[5:], name)
        lines.append("        *%s(%s)" % (file, name))
    lines += ["        *(.text.hot.*)", "        *(.text.unlikely.*)"]
    at = text.index("        *(.text)\n")
    print(text[:at] + "\n".join(lines) + "\n" + text[at:], end="")


if __name__ == "__main__":
    commands = {"run": lambda a: run(a[0]), "read": read, "sections": lambda a: sections(a[0]), "script": lambda a: script(*a)}
    if len(sys.argv) < 3 or sys.argv[1] not in commands:
        sys.exit(__doc__)
    commands[sys.argv[1]](sys.argv[2:])
