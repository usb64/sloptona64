#!/usr/bin/env python3
"""The course's sky panorama, for the N64.

    convert_sky.py SKY_DIR OUT.sky

SKY_DIR: `m2segment ROM 240 --export-native-sky DIR` (upstream): panorama.tga,
2048 wide, the sky layer's authored rows from layer row 48; sky.txt, the
uniform fills above and below them. The panorama has few colours (tile art:
36 on course 0), so CI8 holds it exactly. The rows of its lower band repeat
across it (course 0's grass every 256 pixels): those are kept once.

Output, big-endian: "SKY1", width, sky rows, ground width, ground rows, fill
colours (sky, ground; RGBA5551), colour count, padding to 32 bytes; a 256-entry
RGBA5551 palette; the sky rows as width / 512 pages of 512 x sky rows (CI8:
the RDP's textures are at most 1024 wide); one period of the ground rows
(ground width x ground rows, CI8). ROM-derived: keep under build/.
"""
import os
import struct
import sys

import numpy as np
from PIL import Image


def rgba5551(r, g, b):
    return (r >> 3) << 11 | (g >> 3) << 6 | (b >> 3) << 1 | 1


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    src, out = sys.argv[1:]
    pano = np.asarray(Image.open(os.path.join(src, "panorama.tga")).convert("RGB"))
    height, width = pano.shape[:2]
    fills = {}
    for line in open(os.path.join(src, "sky.txt")):
        parts = line.split()
        if len(parts) == 2 and parts[0].startswith("fill_"):
            argb = int(parts[1], 16)
            fills[parts[0]] = rgba5551(argb >> 16 & 255, argb >> 8 & 255, argb & 255)

    # The lower band repeats across the panorama (grass, a sea of clouds, the
    # ocean): from the first tile row on which every row below repeats with a
    # period of at most 1024 pixels, it is kept once.
    def period_of(rows):
        return next((p for p in (64, 128, 256, 512, 1024) if (rows[:, : width - p] == rows[:, p:]).all()), None)
    horizon, period = height, None
    for y in range(0, height, 8):
        p = period_of(pano[y:])
        if p:
            horizon, period = y, p
            break
    if period is None:   # nothing repeats: all rows are sky rows, a token ground row
        horizon, period = height - 8, 256
    sky, ground = pano[:horizon], pano[horizon:]
    ground = ground[:, :period]

    colours = np.unique(pano.reshape(-1, 3), axis=0)
    if width % 512 or period > 1024:
        sys.exit("unsupported panorama layout")
    if len(colours) > 256:
        sys.exit("panorama has %d colours: more than CI8 holds" % len(colours))
    lookup = {tuple(c): i for i, c in enumerate(colours)}

    def indices(img):
        flat = img.reshape(-1, 3)
        return bytes(lookup[tuple(c)] for c in flat)

    palette = [rgba5551(*map(int, c)) for c in colours] + [0] * (256 - len(colours))
    with open(out, "wb") as f:
        f.write(struct.pack(">4sHHHHHHH", b"SKY1", width, horizon, period, ground.shape[0],
                            fills["fill_blue_argb"], fills["fill_ground_argb"], len(colours)))
        f.write(b"\0" * (32 - f.tell()))
        f.write(struct.pack(">256H", *palette))
        for page in range(0, width, 512):
            f.write(indices(np.ascontiguousarray(sky[:, page:page + 512])))
        f.write(indices(ground))
    print("sky %dx%d, ground %dx%d (period), %d colours" % (width, horizon, period, ground.shape[0], len(colours)))


if __name__ == "__main__":
    main()
