#!/usr/bin/env python3
"""The attract's pictures beside the arcade's own: scenery that went missing shows as sky where the arcade has none.

    attract_check.py SHOTS FRAMES OUT.png

SHOTS: a folder of pictures of the whole attract in ares (docs/testing.md: --shots "GAME attract tick"). FRAMES: the
arcade's, upstream's m2segment --dump-frames (about every 20th). Each picture is put beside the frame most like it; OUT.png
holds the pairs, the least alike first, and the list says how much more sky ours has (of the picture, in percent)."""
import glob
import os
import sys

import numpy as np
from PIL import Image, ImageDraw

SMALL = 80, 60


def ours(path):
    """The game's picture out of the emulator's window: under the menu bar (white), over the status line."""
    im = np.asarray(Image.open(path).convert("RGB")).astype(int)
    bar = np.nonzero((im.min(axis=2) > 235).mean(axis=1) > 0.6)[0]
    lit = np.nonzero(im[bar[0]].min(axis=1) > 235)[0]
    left, right, top = lit[0], lit[-1] + 1, bar[-1] + 1
    height = round((right - left) * 0.75)
    return Image.fromarray(im[top:top + height, left:right].astype(np.uint8))


def sky(a):
    """Where a small picture is the clear blue of the sky: no road, rock, tree or car has it."""
    r, g, b = a[..., 0], a[..., 1], a[..., 2]
    return (b > 130) & (b > r * 1.5) & (b > g * 1.25)


def main():
    shots, frames, out = sys.argv[1:4]
    arcade = {}
    for path in sorted(glob.glob(os.path.join(frames, "frame_*.rgb"))):
        im = Image.frombuffer("RGB", (496, 384), open(path, "rb").read(), "raw", "BGRX", 0, 1)
        arcade[int(path[-9:-4])] = np.asarray(im.resize(SMALL, Image.BOX)).astype(int)
    numbers = list(arcade)
    stack = np.stack([arcade[n] for n in numbers])
    pairs = []
    for path in sorted(glob.glob(os.path.join(shots, "*.png"))):
        try:
            im = ours(path).resize(SMALL, Image.BOX)
        except IndexError:      # no window yet
            continue
        a = np.asarray(im).astype(int)
        far = np.abs(stack - a).mean(axis=(1, 2, 3))
        k = int(far.argmin())
        pairs.append((float(far[k]), 100.0 * float(sky(a).mean() - sky(stack[k]).mean()), numbers[k], path))
    pairs.sort(key=lambda p: -p[0])
    across = 4
    sheet = Image.new("RGB", (across * 400, (len(pairs) + across - 1) // across * 172))
    draw = ImageDraw.Draw(sheet)
    for i, (far, more, n, path) in enumerate(pairs):
        x, y = i % across * 400, i // across * 172
        sheet.paste(ours(path).resize((198, 150)), (x, y))
        sheet.paste(Image.frombuffer("RGB", (496, 384), open(os.path.join(frames, "frame_%05d.rgb" % n), "rb").read(), "raw", "BGRX", 0, 1)
                    .resize((198, 150)), (x + 199, y))
        draw.text((x + 2, y + 152), "%s  frame %d  far %.0f  sky %+.0f%%" % (os.path.basename(path), n, far, more), fill=(255, 255, 0))
        print("%-24s frame %5d  far %5.1f  sky %+5.1f%%" % (os.path.basename(path), n, far, more))
    sheet.save(out)


main()
