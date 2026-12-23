#!/usr/bin/env python3
"""The name entry screen, for the N64.

    convert_name.py IMAGES POST_DIR OUT.t2d OUT.nms

IMAGES: the daytona93 program images. POST_DIR (see convert_results.py) holds name-colours.txt
(m2segment --export-name-label-colors) and name-models/ (--export-native-name-models).

OUT.t2d (T2D1, tools/scene/convert_title.py): the name screen's 2D art as upstream's prepare_result_labels.py
--name-scene reads it (its `extract`), coloured by the arcade's palette and reduced to the N64's scale. Roles:
1..4 the four static blocks at their places (the SEGA background, the title, the timer's frame...), 16+i the
countdown digits 0-9, 32+i the small time font (0-9, ', "), 48+i the rank font (0-9, st, nd, rd, th) relative
to their draw place. Data: per static block its foreground flag (drawn over the 3D letters).

OUT.nms: the 30 name models (29 glyphs: A-Z, '.', back, end; the marker) for the RDP, big-endian: "NMS1",
model count (u16), pad; per model its face count (u16) and per face: vertex count (u8), flags (u8: bit 0 drawn
from behind too, the face attribute's bit 17), material header (4 x u16), normal (3 floats), diffuse, ambient,
specular scale (floats), specular control (u8, then 3 pad), the vertices (3 floats each). Model order is the
export's (upstream's nm_name_model_addresses). ROM-derived: keep under build/.
"""
import os
import struct
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(1, os.path.join(HERE, '..', '..', 'extern', 'daytona-arcade-recomp', 'platform', 'dreamcast-native',
                                'tools'))
from convert_results import Out, rgba_of  # noqa: E402
from convert_title import write_t2d  # noqa: E402
import prepare_podium_screen as podium  # noqa: E402
from prepare_result_labels import extract  # noqa: E402


def labels(images, post, out_path):
    program = open(os.path.join(images, 'program.bin'), 'rb').read()
    main_data = open(os.path.join(images, 'main_data.bin'), 'rb').read()
    assets, _, _, meta = extract(program, main_data, True)
    cols = podium.colours(os.path.join(post, 'name-colours.txt'))

    def rgba(name):
        a = assets[name]
        if 'pens' not in a:
            sys.exit('name label %s: unresolved art' % name)
        return rgba_of(a['width'], a['height'], [cols[p] | 0xff000000 if p else 0 for p in a['pens']])

    out = Out(fit=True)   # inside the title-safe area (game/name_screen.c places it with RENDER_FIT)
    foreground = []
    for i, (name, destination) in enumerate(zip(meta['fixed'], meta['tilemap_destinations'])):
        priorities = {int(bool(t & 0x8000)) for t in assets[name]['tiles']}
        if len(priorities) != 1:
            sys.exit('name block %s: mixed priorities' % name)
        foreground.append(priorities.pop())
        offset = (destination - 0x1000000) & 0x3fff
        out.screen(1 + i, ((offset >> 1) & 63) * 8, (offset >> 7) * 8, rgba(name))
    for i, name in enumerate(meta['countdown'][1:]):
        out.relative(16 + i, rgba(name))
    for i, name in enumerate(meta['time_glyphs']):
        out.relative(32 + i, rgba(name))
    for i, name in enumerate(meta['rank_glyphs']):
        out.relative(48 + i, rgba(name))
    size = write_t2d(out_path, out.records, foreground, out.pixels)
    print('name labels: %d parts, %d KiB' % (len(out.records), size // 1024))


def meshes(post, out_path):
    src = os.path.join(post, 'name-models')
    order = []
    for line in open(os.path.join(src, 'instances.txt')):
        f = line.split()
        if f and not line.startswith('#'):
            order.append(int(f[0]))
    blob = struct.pack('>4sHH', b'NMS1', len(order), 0)
    faces_total = 0
    for mesh in order:
        lines = [l.split() for l in open(os.path.join(src, 'mesh_%d.txt' % mesh)) if l.strip() and not l.startswith('#')]
        faces, i = [], 0
        while i < len(lines):
            f = lines[i]
            if f[0] != 'face':
                i += 1
                continue
            count, attribute = int(f[1]), int(f[2])
            header = [int(v) for v in f[3:7]]
            normal = [float(v) for v in f[7:10]]
            diffuse, ambient, control, scale = float(f[10]), float(f[11]), int(f[12]), float(f[13])
            verts = [[float(v) for v in lines[i + 1 + k][1:4]] for k in range(count)]
            i += 1 + count
            faces.append(struct.pack('>BB4H3f3fB3x', count, 1 if attribute & (1 << 17) else 0, *header, *normal,
                                     diffuse, ambient, scale, control) +
                         b''.join(struct.pack('>3f', *v) for v in verts))
        blob += struct.pack('>H', len(faces)) + b''.join(faces)
        faces_total += len(faces)
    open(out_path, 'wb').write(blob)
    print('name models: %d models, %d faces, %d KiB' % (len(order), faces_total, len(blob) // 1024))


def main():
    if len(sys.argv) != 5:
        sys.exit(__doc__)
    images, post, t2d, nms = sys.argv[1:]
    labels(images, post, t2d)
    meshes(post, nms)


if __name__ == '__main__':
    main()
