#!/usr/bin/env python3
"""The course's sky panorama, for the N64.

    convert_sky.py SKY_DIR OUT.sky

SKY_DIR: `m2segment ROM 240 --export-native-sky DIR` (upstream): panorama.tga,
2048 wide, the sky layer's authored rows from layer row 48; sky.txt, the
uniform fills above and below them. The rows of its lower band repeat across
it (course 0's grass every 256 pixels): those are kept once.

Both are reduced to the N64's scale (320/496: 2048 columns become 1321) by
area and requantized to one palette, so the renderer draws them 1:1 in the
RDP's copy mode.

Output, big-endian: "SKY2", width, sky rows, ground width (period), ground
rows (all reduced), fill colours (sky, ground; RGBA5551), colour count, the
arcade's width, sky rows, ground period and ground rows; padding to 32 bytes;
a 256-entry RGBA5551 palette; the sky rows as ceil(width / 512) pages of
512 x sky rows (CI8: the RDP's textures are at most 1024 wide; the last page
wraps to the start); one period of the ground rows (ground width x ground
rows, CI8). ROM-derived: keep under build/.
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

    if width != 2048 or period > 1024:
        sys.exit("unsupported panorama layout")

    # Reduced to the N64's scale (320 columns for the arcade's 496, rows the
    # same), by area, so the renderer copies it 1:1 (the RDP's copy mode, four
    # pixels a cycle) instead of scaling it through the filter in many chunks.
    k = 320.0 / 496.0
    sw, srows = round(width * k), max(1, round(horizon * k))
    gw, grows = max(1, round(period * k)), max(1, round(ground.shape[0] * k))
    sky_small = Image.fromarray(np.ascontiguousarray(sky)).resize((sw, srows), Image.BOX)
    ground_small = Image.fromarray(np.ascontiguousarray(ground)).resize((gw, grows), Image.BOX)
    # One palette for both, at most 256 colours.
    both = Image.new("RGB", (max(sw, gw), srows + grows))
    both.paste(sky_small, (0, 0))
    both.paste(ground_small, (0, srows))
    quant = both.quantize(colors=256, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE)
    pal = quant.getpalette()[:768]
    idx = np.asarray(quant)
    sky_idx, ground_idx = idx[:srows, :sw], idx[srows:, :gw]
    colours = len(set(idx.reshape(-1).tolist()))
    palette = [rgba5551(pal[3 * i], pal[3 * i + 1], pal[3 * i + 2]) for i in range(256)]

    pages = (sw + 511) // 512
    with open(out, "wb") as f:
        f.write(struct.pack(">4sHHHHHHHHHHH", b"SKY2", sw, srows, gw, grows,
                            fills["fill_blue_argb"], fills["fill_ground_argb"], colours,
                            width, horizon, period, ground.shape[0]))
        f.write(b"\0" * (32 - f.tell()))
        f.write(struct.pack(">256H", *palette))
        for page in range(pages):
            cols = [(page * 512 + c) % sw for c in range(512)]   # the last page wraps to the start
            f.write(np.ascontiguousarray(sky_idx[:, cols]).astype(np.uint8).tobytes())
        f.write(np.ascontiguousarray(ground_idx).astype(np.uint8).tobytes())
    print("sky %dx%d -> %dx%d, ground %dx%d -> %dx%d (period), %d colours"
          % (width, horizon, sw, srows, period, ground.shape[0], gw, grows, colours))


if __name__ == "__main__":
    main()
