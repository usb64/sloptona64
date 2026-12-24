#!/usr/bin/env python3
"""The arcade's own names for its sounds, into the game's sound index.

    sound_names.py PROGRAM.BIN INDEX_IN INDEX_OUT

PROGRAM.BIN holds the arcade's sound test: a table of 28-byte records from
3d150 to 3eb00, a sound command (32 bits: ae10xx music, 9exx00 a kit note,
aexxxx an effect or a voice) and its name. INDEX_IN is
tools/soundtest_assets.py's index.txt (kind, path, loops, title); INDEX_OUT
the same with these names as titles, a few of our own where the arcade has
none (its short menu versions and some kit notes). The options menu's sound
test (game/sound_test.c) shows them. ROM-derived: keep it out of git.
"""
import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
MUSIC_MAP = os.path.join(HERE, "..", "extern", "daytona-arcade-recomp", "platform", "dreamcast-native", "include", "audio", "music_map.h")
OWN = {0xae102b: "SHORT PIECE", 0xae102c: "THE KING OF SPEED (SHORT)", 0xae102d: "POUNDING PAVEMENT (SHORT)",
       0xae102e: "LET'S GO AWAY (SHORT)", 0xae102f: "SKY HIGH (SHORT)"}


def names(program):
    found = {}
    for m in re.finditer(rb"(..[\xae\x9e]\x00)([ -~]{2,})\x00", program[0x3d000:0x3eb00], re.S):
        command = struct.unpack("<I", m.group(1))[0]
        if command >> 16 == 0x9e:
            command |= 0x7f   # the recordings are of the loudest
        found.setdefault(command, m.group(2).decode().strip())
    if found.get(0x9e047f) != "TIRE SQUEAL 2 LOOP":
        sys.exit("sound_names.py: the sound test's table is not where it should be in %s" % sys.argv[1])
    return found


def main():
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    found = names(open(sys.argv[1], "rb").read())
    tracks = {int(t): int(c, 16) for c, t in re.findall(r"\{0x([0-9a-f]{6}), (\d+), \d\}", open(MUSIC_MAP).read())}
    with open(sys.argv[2]) as f, open(sys.argv[3] + ".tmp", "w") as out:
        for line in f:
            kind, path, loops, title, *command = line.rstrip("\n").split("\t")   # command: soundtest_assets.py
            shared = "\t" + command[0] if command else ""
            command = tracks[int(path[7:9])] if kind == "M" else int(command[0][:6] if command else path[5:11], 16)
            name = found.get(command) or OWN.get(command) or ("KIT NOTE %02X" % (command >> 8 & 255) if command >> 16 == 0x9e else title.upper())
            out.write("%s\t%s\t%s\t%s%s\n" % (kind, path, loops, name, shared))
    os.replace(sys.argv[3] + ".tmp", sys.argv[3])


main()
