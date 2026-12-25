#!/usr/bin/env python3
"""Upstream's tools/prepare_hud.py for the arcade's COUNTRY setting (docs/performance-plan.md row 13).

    prepare_hud_region.py COUNTRY PREPARE_HUD_ARGS...

COUNTRY is 53e59a: 0 USA, 1 JPN, 2 EXPORT. The traces are the JPN board's (docs/building.md). Upstream reads the entries the program takes with bit 0 set (JPN,
its board). With it clear the program takes others, put in place here, each found by its exact text:
  a748  the CONDITION label: block 2874dfe in place of 2872c26 (same place);
  a818  the wrong-way message: table 236830's entry 0, "REVERSE" 28769e0 at (21, 21), in place of entry 1;
  b1a4  with 53e59a == 0 (USA) the speed in mph (game/hud.c) and its unit block 2877a16 (b250) in place of the
        km/h cell; EXPORT keeps km/h.
COUNTRY 1 keeps upstream's entries. ROM-derived output: build/ only.
"""
import os
import sys

TOOLS = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'extern', 'daytona-arcade-recomp',
                     'platform', 'dreamcast-native', 'tools')
SOURCE = os.path.join(TOOLS, 'prepare_hud.py')

NOT_JPN = (
    ("'CONDITION_LABEL': (0x2872c26, 0x10009e2)", "'CONDITION_LABEL': (0x2874dfe, 0x10009e2)"),
    ("struct.unpack_from('<hhI', program, 0x36830+8*1)", "struct.unpack_from('<hhI', program, 0x36830+8*0)"),
    ("if (x, y, address) != (25, 21, 0x2876914):", "if (x, y, address) != (21, 21, 0x28769e0):"),
    # The label's TRAFFIC glyphs are not the shared loader's: the race loads them over its slots (on either
    # board); taken as the running game has them.
    ("    snapshot_chars = (args.trace/f'chars_{steady[0]}.bin').read_bytes()\n",
     "    snapshot_chars = (args.trace/f'chars_{steady[0]}.bin').read_bytes()\n"
     "    chars = bytearray(chars)\n"
     "    for _tile in block_tiles(main_data, 0x2874dfe)[2]:\n"
     "        _at = (_tile & 0x3fff)*32; chars[_at:_at+32] = snapshot_chars[_at:_at+32]\n"
     "    chars = bytes(chars)\n"),
)
USA = (
    ("tile_sprite('SPEED_UNIT', 2, 2, [0x8120+4*10+i for i in range(4)])",
     "tile_sprite('SPEED_UNIT', *block_tiles(main_data, 0x2877a16))"),
)

# Every sprite as one quad: upstream's search for the cheapest cut into rectangles (tight_pieces, 20 minutes) is for the
# Dreamcast. game/hud.c reads only that table's `fixed`, which stays; the sheets and the palette do not depend on it.
ALL = (("        if fixed:\n", "        if False:\n"),)
# Its fits to eight decimals: the digits after them are the machine's, and every build is to make the same ROM.
FIT = 'np.linalg.lstsq('
ROUNDED = """
def rounded_lstsq(a, b, rcond=None):
    solution, *rest = np.linalg.lstsq(a, b, rcond=rcond)
    return (np.round(solution, 8)+0.0, *rest)

"""


def patched(country):
    text = open(SOURCE).read()
    edits = ALL + (() if country & 1 else NOT_JPN + (USA if country == 0 else ()))
    for old, new in edits:
        if text.count(old) != 1:
            sys.exit('prepare_hud.py changed: no single "%s"' % old)
        text = text.replace(old, new)
    if text.count('\ndef main(') != 1:
        sys.exit('prepare_hud.py changed: no single main')
    head, tail = text.split('\ndef main(')
    return head.replace(FIT, 'rounded_lstsq(') + ROUNDED + '\ndef main(' + tail.replace(FIT, 'rounded_lstsq(')


def main():
    if len(sys.argv) < 2 or sys.argv[1] not in ('0', '1', '2'):
        sys.exit(__doc__)
    country = int(sys.argv.pop(1))
    sys.path.insert(0, TOOLS)
    sys.argv[0] = SOURCE
    exec(compile(patched(country), SOURCE, 'exec'), {'__name__': '__main__', '__file__': SOURCE})


if __name__ == '__main__':
    main()
