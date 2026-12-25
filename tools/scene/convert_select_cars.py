#!/usr/bin/env python3
"""The transmission screen's two turning cars, for the N64.

    convert_select_cars.py TRACE MODELS_DIR VIDEO_DIR WORK_DIR OUT.act OUT.scr [--spin-at-trace N]

TRACE, MODELS_DIR: `m2segment ROM 1835 --inputs scripts/inputs/race_to_end.txt --trace-objects TRACE 1800 1830
--trace-objects-models MODELS_DIR` (upstream; patches/upstream/0003-trace-objects.patch): every object the arcade
draws on the transmission screen, with its object-to-view matrix, the focus and its light (view space), and
each model's mesh (before the script's VR1 press at 1800, which changes the textures). VIDEO_DIR: the video
tables at that time (m2segment ROM 1701 --dump-video).

The cars are the objects lit by a car's light (the 3D small map and the background quad are not: they are 2D
on the N64). Each car turns about its vertical axis as the select object's spin (+5a, include/select.h) grows,
128 a tick: its body's matrix gives the car's frame at the first traced frame, the next frame the turn's
direction, and every part (body, windows, wheels) keeps its pose in that frame.

OUT.act: the cars' meshes (tools/scene/convert_actors.py --catalog over the traced models, in WORK_DIR).
OUT.scr, big-endian: "SCR1", part count (u16), pad; focus (float); the two cars' lights (3 floats each, view
space); the turn: the angle at the trace (radians), its change per spin unit, the spin at the trace (float);
per car its position (3 floats); per part: mesh (u16), car (u8), pad, its matrix in the car's frame (12 floats,
column-major 3x4). ROM-derived: keep under build/.
"""
import argparse
import math
import os
import shutil
import struct
import subprocess
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))


def rows(trace, frame):
    out = []
    for line in open(trace):
        f = line.split()
        if len(f) == 22 and f[0] == 'O' and int(f[1]) == frame:
            out.append(dict(addr=int(f[2], 16), m=[float(v) for v in f[4:16]], focus=float(f[16]),
                            light=tuple(float(v) for v in f[18:21]), mesh=int(f[21])))
    return out


def affine(m):
    """Column-major 3x4 -> 4x4."""
    a = np.eye(4)
    for c in range(4):
        a[0:3, c] = m[3 * c:3 * c + 3]
    return a


def main():
    ap = argparse.ArgumentParser()
    for name in ('trace', 'models', 'video', 'work', 'output', 'scr'):
        ap.add_argument(name)
    ap.add_argument('--first', type=int, default=1700)
    # The select object's spin at the first traced frame: its state 9 had run 137 ticks there (the front end
    # trace, m2segment --trace-frontend: t56 = 503), one turn of 128 each plus state 8's.
    ap.add_argument('--spin-at-trace', type=float, default=128.0 * 138)
    args = ap.parse_args()

    f0, f1 = rows(args.trace, args.first), rows(args.trace, args.first + 1)
    lights = []
    for r in f0:
        if r['light'] not in lights and r['light'] != (0.0, 0.0, 1.0):
            lights.append(r['light'])
    if len(lights) != 2:
        sys.exit('expected the two cars\' lights, found %r' % lights)
    parts = [r for r in f0 if r['light'] in lights]
    # Each car's frame: its body, the part whose matrix keeps the vertical axis (0, 1, 0).
    frames, positions = [], []
    angle0 = angle1 = None
    for car, light in enumerate(lights):
        mine = [r for r in parts if r['light'] == light]
        body = next(r for r in mine if abs(r['m'][4] - 1.0) < 1e-4 and abs(r['m'][3]) < 1e-4)
        frames.append(affine(body['m']))
        positions.append(body['m'][9:12])
        if car == 0:
            angle0 = math.atan2(body['m'][6], body['m'][8])        # Ry: col2 = (sin, 0, cos)
            nxt = next(r for r in f1 if r['addr'] == body['addr'] and r['light'] == light)
            angle1 = math.atan2(nxt['m'][6], nxt['m'][8])
    step = math.remainder(angle1 - angle0, 2 * math.pi)
    per_unit = step / 128.0
    if abs(abs(per_unit) - 2 * math.pi / 65536) > 1e-5:
        sys.exit('the cars turn %.6f a tick, not 128 units' % step)

    # The meshes: a catalogue of the traced models the cars use.
    used = sorted({(r['mesh'], r['addr']) for r in parts})
    if os.path.isdir(args.work):
        shutil.rmtree(args.work)
    os.makedirs(args.work)
    for name in os.listdir(args.models):
        src = os.path.join(args.models, name)
        if name != 'instances.txt':
            os.symlink(os.path.abspath(src), os.path.join(args.work, name))
    with open(os.path.join(args.work, 'instances.txt'), 'w') as f:
        for mesh, addr in used:
            f.write('%d %d\n' % (mesh, addr))
    cat = os.path.join(args.work, 'cars.cat')
    subprocess.run([sys.executable, '-I', os.path.join(HERE, 'convert_actors.py'), '--catalog', args.work, args.video,
                    args.output, cat], check=True)
    blob = open(cat, 'rb').read()
    n = struct.unpack_from('>I', blob, 4)[0]
    addresses = struct.unpack_from('>%dI' % n, blob, 8)
    meshes = struct.unpack_from('>%dH' % n, blob, 8 + 4 * n)
    mesh_of = dict(zip(addresses, meshes))

    kept = [r for r in parts if mesh_of.get(r['addr'], 0xffff) != 0xffff]
    out = struct.pack('>4sHH', b'SCR1', len(kept), 0)
    out += struct.pack('>f', parts[0]['focus'])
    for light in lights:
        out += struct.pack('>3f', *(round(float(x), 6) + 0.0 for x in light))
    out += struct.pack('>3f', round(angle0, 7), round(per_unit, 11), args.spin_at_trace)
    for p in positions:
        out += struct.pack('>3f', *(round(float(x), 5) + 0.0 for x in p))
    for r in kept:
        car = lights.index(r['light'])
        local = np.linalg.inv(frames[car]) @ affine(r['m'])
        m = [round(float(local[a, c]), 7) + 0.0 for c in range(4) for a in range(3)]   # the last digits are the machine's
        out += struct.pack('>HBx12f', mesh_of[r['addr']], car, *m)
    open(args.scr, 'wb').write(out)
    print('select cars: %d parts, turn %.5f a unit, focus %.0f' % (len(parts), per_unit, parts[0]['focus']))


if __name__ == '__main__':
    main()
