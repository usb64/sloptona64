#!/usr/bin/env python3
"""The controls of a scripted race for the game's watch mode and its benchmark (docs/building.md, Watch mode).

    race_script.py INPUTS FIRST_FRAME OUT.h

INPUTS: a race's raw inputs, as upstream's tests/drive_race_native.c writes them (`A-B steer=0x..`, later lines win),
from FIRST_FRAME, the frame of the race's first tick, to the last one it names. Each frame's samples go through the
arcade's decode (4e34..4fd8; upstream's include/vehicle.h nm_controls_decode): a 1:3 blend with the frame before, dead
zones, clamps, scales. OUT.h: one row a tick, as upstream's trace_race_native --script-header writes them.
"""
import re
import sys

REST = dict(steer=0x80, accel=0x20, brake=0x20)


def main():
    source, first, out = sys.argv[1], int(sys.argv[2]), sys.argv[3]
    ranges = [(int(a), int(b), name, int(value, 16)) for a, b, name, value in
              re.findall(r'^(\d+)-(\d+) (steer|accel|brake)=0x([0-9a-f]+)', open(source).read(), re.M)]
    last = max(b for _, b, _, _ in ranges)
    raw = {name: [rest] * (last + 1) for name, rest in REST.items()}
    for a, b, name, value in ranges:
        raw[name][a:b + 1] = [value] * (b + 1 - a)
    rows, before = [], (255, 0)   # the pedals of the tick before, for the edges
    for frame in range(first - 1, last + 1):
        steer, accel, brake = ((3 * raw[n][frame - 1] + raw[n][frame]) >> 2 for n in REST)
        wheel = abs(steer - 128)
        wheel = (0 if wheel <= 5 else min(wheel, 80) - 5) * 255 // 150
        accel = (min(max(accel, 56), 184) - 56) * 255 // 128
        brake = (min(max(brake, 56), 152) - 56) * 255 // 96
        edges = (~before[0] & accel) >> 7 | (~before[1] & brake) >> 7 << 1
        rows.append((wheel if steer > 128 else -wheel, accel, brake, edges))
        before = accel, brake
    rows = rows[1:]
    rows[0] = rows[0][:3] + (rows[0][1] >> 7 | rows[0][2] >> 7 << 1,)   # the race's first tick: every pedal new
    with open(out, 'w') as f:
        f.write('/* Made by tools/native/race_script.py. */\n#ifndef DAYTONA_RACE_SCRIPT_DATA_H\n#define DAYTONA_RACE_SCRIPT_DATA_H\n'
                '#include <stdint.h>\n/* edges: bit0 accelerator, bit1 brake rising bit7 (nm_controls_t), bit2 START rising. */\n'
                'typedef struct { int8_t steer; uint8_t accel, brake, edges; } nm_race_script_tick_t;\n'
                f'enum {{ NM_RACE_SCRIPT_TICKS = {len(rows)} }};\n'
                'static const nm_race_script_tick_t nm_race_script[NM_RACE_SCRIPT_TICKS] = {\n')
        for i in range(0, len(rows), 8):
            f.write(''.join('{%d,%d,%d,%d},' % r for r in rows[i:i + 8]) + '\n')
        f.write('};\n#endif\n')


if __name__ == '__main__':
    main()
