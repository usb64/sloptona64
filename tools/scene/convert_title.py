#!/usr/bin/env python3
"""The title screen, for the N64.

    convert_title.py TITLE_DIR PROGRAM_BIN OUT.t2d

TITLE_DIR: `m2segment ROM 3120 --export-native-2d DIR` (upstream): the
screen's 2D layers (layer_N_alpha/opaque.tga, 512x512) and its rectangles.
PROGRAM_BIN: the daytona93 program image (2 MiB), whose table at 0x3ad8c is
the logo's slide-in (upstream's tools/prepare_scene.py, title_motion).

As upstream's title (code/render/ui/title_render.c, include/title.h), four
parts: the background (layer 2), the logo (layer 0's upper 304 rows, moved
by the motion curve), the INSERT COIN prompt (blinking) and the footer. Each
is reduced to the N64's scale (320/496, the middle 240 of the 384 rows
kept, as the scenery is) by area, to RGBA5551, and drawn 1:1.

Output, big-endian: "T2D1", part count, motion count, 2 bytes padding; per
part: role, 1 byte padding, x, y (int16, N64 pixels), width, height, offset
of its pixels; the motion (int16, arcade pixels); the pixels (RGBA5551).
ROM-derived: keep under build/.
"""
import os
import struct
import sys

import numpy as np
from PIL import Image

K = 320.0 / 496.0
CROP = (384 * K - 240) / 2

# (role, layer, opaque, source x, y, width, height); upstream's title roles
PARTS = [(0, 2, 1, 0, 0, 496, 384),
         (1, 0, 0, 0, 0, 512, 304),
         (2, 0, 0, 96, 304, 304, 24),
         (3, 0, 0, 0, 328, 512, 56)]


def title_motion(program):
    """upstream's tools/prepare_scene.py title_motion: the integrated curve."""
    if len(program) != 2 * 1024 * 1024:
        sys.exit("expected the daytona93 2 MiB program image")
    motion = [-512, -512] + list(range(-448, 0, 64))
    for step in struct.unpack_from("<128h", program, 0x3ad8c):
        if step == 100:
            if len(motion) != 44 or motion[-1] != 0:
                sys.exit("unexpected title curve")
            return motion
        motion.append(motion[-1] + step)
    sys.exit("unterminated title curve")


def reduce(rgba, opaque, size=None):
    """Area reduction by K (or to size, (w, h)); alpha-weighted colour, opaque where at least half covered."""
    h, w = rgba.shape[:2]
    nw, nh = size or (max(1, round(w * K)), max(1, round(h * K)))
    a = rgba[..., 3:4].astype(np.float32) / 255.0 if not opaque else np.ones((h, w, 1), np.float32)
    pre = np.concatenate([rgba[..., :3].astype(np.float32) * a, a * 255.0], axis=2)
    small = np.asarray(Image.fromarray(pre[..., 0].astype(np.float32), "F").resize((nw, nh), Image.BOX))[..., None]
    for c in range(1, 4):
        ch = np.asarray(Image.fromarray(pre[..., c].astype(np.float32), "F").resize((nw, nh), Image.BOX))[..., None]
        small = np.concatenate([small, ch], axis=2)
    alpha = small[..., 3] / 255.0
    rgb = np.where(alpha[..., None] > 1e-6, small[..., :3] / np.maximum(alpha[..., None], 1e-6), 0)
    out = np.zeros((nh, nw), np.uint16)
    r, g, b = (np.clip(rgb[..., i], 0, 255).astype(np.uint16) >> 3 for i in range(3))
    keep = alpha >= 0.5
    out[keep] = (r[keep] << 11) | (g[keep] << 6) | (b[keep] << 1) | 1
    return out


def write_t2d(out, records, data, pixels):
    """records: (role, x, y, w, h, offset into pixels); data: int16 values; pixels: bytes."""
    head = struct.pack(">4sHHH", b"T2D1", len(records), len(data), 0)
    table = b"".join(struct.pack(">BBhhHHI", r, 0, x, y, w, h, o) for r, x, y, w, h, o in records)
    body = head + table + struct.pack(">%dh" % len(data), *data)
    body += b"\0" * ((-len(body)) % 8)
    with open(out, "wb") as f:
        f.write(body)
        f.write(pixels)
    return len(body) + len(pixels)


def main():
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    src, program_path, out = sys.argv[1:]
    motion = title_motion(open(program_path, "rb").read())
    layers = {}
    records, pixels = [], b""
    for role, layer, opaque, sx, sy, w, h in PARTS:
        key = (layer, opaque)
        if key not in layers:
            name = "layer_%d_%s.tga" % (layer, "opaque" if opaque else "alpha")
            layers[key] = np.asarray(Image.open(os.path.join(src, name)).convert("RGBA"))
        part = layers[key][sy:sy + h, sx:sx + w]
        small = reduce(part, opaque)
        x, y = int(round(sx * K)), int(round(sy * K - CROP))
        records.append((role, x, y, small.shape[1], small.shape[0], len(pixels)))
        pixels += small.astype(">u2").tobytes()
    size = write_t2d(out, records, motion, pixels)
    print("title: %d parts, %d motion samples, %d KiB" % (len(records), len(motion), size // 1024))


if __name__ == "__main__":
    main()
