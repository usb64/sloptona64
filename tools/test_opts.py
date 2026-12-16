#!/usr/bin/env python3
"""Set a built ROM's runtime test switches without rebuilding it.

    test_opts.py ROM OUT [name=value ...]

The game's filesystem holds test.opt (game/testopt.c): a fixed-size text file
that starts with the marker TESTOPT1 and is read once at boot. This copies ROM
to OUT with that file rewritten to hold the given name=value pairs (integers);
names the game does not know are listed in its log ("TESTOPT unknown"). With no
pairs, OUT has every switch at its default. The names: game/testopt.h.
"""
import re
import sys

MARK = b"TESTOPT1"
SIZE = 256        # game/testopt.c TESTOPT_SIZE, the Makefile's test.opt
CHECKSUMMED = 0x101000   # the boot code checks the ROM up to here: test.opt must lie after it


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    rom, out, pairs = sys.argv[1], sys.argv[2], sys.argv[3:]
    for p in pairs:
        if not re.fullmatch(r"[a-z_][a-z0-9_]*=-?\d+", p):
            sys.exit("not name=integer: %s" % p)
    data = bytearray(open(rom, "rb").read())
    at = data.find(MARK + b" ")
    if at < 0 or data.find(MARK + b" ", at + 1) >= 0:
        sys.exit("%s: not exactly one test.opt (build with this repository's Makefile)" % rom)
    if at < CHECKSUMMED:
        sys.exit("%s: test.opt inside the checksummed boot area" % rom)
    text = (MARK + b" " + " ".join(pairs).encode()).ljust(SIZE - 1) + b"\n"
    if len(text) != SIZE:
        sys.exit("too many switches for %d bytes" % SIZE)
    data[at:at + SIZE] = text
    open(out, "wb").write(data)
    print("%s: %s" % (out, " ".join(pairs) or "defaults"))


if __name__ == "__main__":
    main()
