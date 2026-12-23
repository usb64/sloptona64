#!/usr/bin/env python3
"""Upstream's tools/prepare_hud.py for the arcade's COUNTRY setting (docs/performance-plan.md row 13).

    prepare_hud_region.py COUNTRY PREPARE_HUD_ARGS...

COUNTRY is 5fe5ba: 0 USA, 1 JPN, 2 EXPORT. The traces are the JPN board's (docs/building.md). Upstream reads the entries the program takes with bit 0 set (JPN,
its board). With it clear the program takes others, put in place here, each found by its exact text:
  a748  the CONDITION label: block 28203be in place of 281e196 (same place);
  a818  the wrong-way message: table 234bc8's entry 0, "REVERSE" 28260fa at (21, 21), in place of entry 1;
  ced0  with 5fe5ba == 0 (USA) the speed in mph (game/hud.c) and its unit block 2827130 (cf80) in place of the
        km/h cell; EXPORT keeps km/h.
COUNTRY 1 runs upstream's tool as it is. ROM-derived output: build/ only.
"""
import os
import sys

TOOLS = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'extern', 'daytona-arcade-recomp',
                     'platform', 'dreamcast-native', 'tools')
SOURCE = os.path.join(TOOLS, 'prepare_hud.py')

NOT_JPN = (
    ("'CONDITION_LABEL': (0x281e196, 0x1000ae2)", "'CONDITION_LABEL': (0x28203be, 0x1000ae2)"),
    ("struct.unpack_from('<hhI', program, 0x34bc8+8*1)", "struct.unpack_from('<hhI', program, 0x34bc8+8*0)"),
    ("if (x, y, address) != (23, 21, 0x282602e):", "if (x, y, address) != (21, 21, 0x28260fa):"),
)
USA = (
    ("tile_sprite('SPEED_UNIT', 2, 2, [0x8120+4*10+i for i in range(4)])",
     "tile_sprite('SPEED_UNIT', *block_tiles(main_data, 0x2827130))"),
)


def patched(country):
    text = open(SOURCE).read()
    edits = () if country & 1 else NOT_JPN + (USA if country == 0 else ())
    for old, new in edits:
        if text.count(old) != 1:
            sys.exit('prepare_hud.py changed: no single "%s"' % old)
        text = text.replace(old, new)
    return text


def main():
    if len(sys.argv) < 2 or sys.argv[1] not in ('0', '1', '2'):
        sys.exit(__doc__)
    country = int(sys.argv.pop(1))
    sys.path.insert(0, TOOLS)
    sys.argv[0] = SOURCE
    exec(compile(patched(country), SOURCE, 'exec'), {'__name__': '__main__', '__file__': SOURCE})


if __name__ == '__main__':
    main()
