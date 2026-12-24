#!/usr/bin/env python3
"""The attract's 2D layer (tile layer A over the 3D picture), for the N64.

    convert_attract_2d.py IMAGES PENS WORK_DIR OUT_HEADER OUT.t2d

Runs upstream's tools/prepare_attract_2d.py (the characters every writer of include/attract_2d.h can put on the
layer, their colours from the board's final pens of an attract frame: PENS, `m2segment --dump-2d`'s pens_N.bin)
into WORK_DIR and OUT_HEADER (attract_2d_data.h: the atlas keys, the blocks, the program's tables and strings).
Its atlas is a twiddled Dreamcast texture; OUT.t2d (T2D1, tools/scene/convert_title.py) holds it as one linear
RGBA5551 part (role 0) at half size, slot i being the 4x4 tile (i % 32, i / 32): each 8x8 character area-reduced
2:1, so the whole layer is drawn 1:1 as 248x192, inside the N64's title-safe area (game/attract_layer.c).
ROM-derived: keep under build/.
"""
import os
import shutil
import struct
import subprocess
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
UPSTREAM_TOOLS = os.path.join(HERE, '..', '..', 'extern', 'daytona-arcade-recomp', 'platform', 'dreamcast-native',
                              'tools')
sys.path.insert(0, HERE)
sys.path.insert(1, UPSTREAM_TOOLS)
from convert_title import reduce, write_t2d  # noqa: E402
from extra_font import place as place_extra_font  # noqa: E402
from prepare_material_crops import block_index  # noqa: E402


def main():
    if len(sys.argv) != 6:
        sys.exit(__doc__)
    images, pens, work, header, out = (os.path.abspath(a) for a in sys.argv[1:])
    if os.path.isdir(work):
        shutil.rmtree(work)
    os.makedirs(os.path.dirname(work), exist_ok=True)
    subprocess.run([sys.executable, 'prepare_attract_2d.py', images, pens, work, header], check=True,
                   cwd=UPSTREAM_TOOLS, stdout=subprocess.DEVNULL)
    blob = open(os.path.join(work, 'attract-2d.dt'), 'rb').read()
    if blob[:4] != b'DcTx':
        sys.exit('attract-2d.dt: not a DcTx texture')
    width, height = struct.unpack_from('<HH', blob, 12)
    texels = blob[32:]
    image = np.zeros((height, width), np.uint16)
    for y in range(height):
        for x in range(width):
            v = struct.unpack_from('<H', texels, 2 * block_index(x, y, width, height))[0]
            # ARGB1555 -> RGBA5551
            image[y, x] = ((v >> 10) & 31) << 11 | ((v >> 5) & 31) << 6 | (v & 31) << 1 | (v >> 15)
    rgba = np.stack([(image >> 11 & 31) << 3, (image >> 6 & 31) << 3, (image >> 1 & 31) << 3, (image & 1) * 255],
                    axis=2).astype(np.uint8)
    half = reduce(rgba, False, (width // 2, height // 2))   # 8-aligned tiles: no tile bleeds into another
    place_extra_font(half)   # below them: the lower case and signs the arcade's text font lacks
    write_t2d(out, [(0, 0, 0, width // 2, height // 2, 0)], [], half.astype('>u2').tobytes())
    print('attract 2D: atlas %dx%d, stored %dx%d' % (width, height, width // 2, height // 2))


if __name__ == '__main__':
    main()
