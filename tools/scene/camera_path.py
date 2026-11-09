#!/usr/bin/env python3
"""The arcade's camera path through a scene, from an attract trace.

    camera_path.py TRACE OUT.cam --phase 3 --course 0 [--tiles DIR]

TRACE: `m2segment ROM FRAMES --trace-race FILE --trace-attract` (upstream).
For each frame of the given phase and course: the view matrix (world to view,
column-major 3x4, the trace's last `view=` field) and the draw bitmap of the
scenery cells (the first 8 words of `cells=`, 501520: cell = word * 32 + bit).
With --tiles (`m2segment ROM FRAMES --dump-2d DIR FIRST LAST 1`, the tile RAM of
each frame): the sky layer's scroll as the screen showing the view has it. The
horizontal register holds heading >> 5 modulo 512 (upstream
tools/export_sky.hpp); the view's yaw gives the rest. The vertical register's
low 10 bits are the rows' scroll (upstream include/render/scene/sky.h).

Output, big-endian: "CAM3", frame count, first frame; then per frame 12 floats,
8 words, the sky's heading >> 5 (0..2047) and vertical scroll (0..1023) as
halfwords (0xffff without --tiles), and the projection's focus as drawn (a
float). The shots of a cinematic change the camera's focus word 501734 (the
trace's `focus=`); the drawn focus is that moved an eighth of the way toward
the reset record's (`rfocus=`), in single precision (upstream
code/render/scene/practice.c). The fields need
patches/upstream/0002-trace-camera-focus.patch. The display shows a frame's view two
frames later; the viewer plays the views in order. ROM-derived: keep under
build/."""
import argparse
import math
import os
import re
import struct

import numpy as np

LAG = 2  # the screen shows a frame's view this many frames later

ap = argparse.ArgumentParser()
ap.add_argument("trace")
ap.add_argument("output")
ap.add_argument("--phase", default="3")
ap.add_argument("--course", default="0")
ap.add_argument("--tiles")
args = ap.parse_args()
frames = []
for line in open(args.trace):
    if not line.startswith("T "):
        continue
    if re.search(r" phase=(\d+)", line).group(1) != args.phase or re.search(r" course=(\d+)", line).group(1) != args.course:
        continue
    frame = int(re.search(r" frame=(\d+)", line).group(1))
    view = re.findall(r"view=([0-9a-f.]+)", line)[-1].split(".")
    cells = re.search(r"cells=([0-9a-f.]+)", line).group(1).split(".")[:8]
    focus = re.search(r" focus=([0-9a-f]{8}) rfocus=([0-9a-f]{8})", line)
    if not focus:
        raise SystemExit("trace has no focus= fields: m2segment needs patches/upstream/0002-trace-camera-focus.patch")
    key, reset = (np.frombuffer(bytes.fromhex(f), ">f4")[0] for f in focus.groups())
    drawn = np.float32(key + np.float32(np.float32(reset - key) * np.float32(0.125)))
    frames.append((frame, [bytes.fromhex(v) for v in view], [int(c, 16) for c in cells], struct.pack(">f", drawn)))


def sky(frame, view):
    if not args.tiles:
        return 0xffff, 0xffff
    tiles = open(os.path.join(args.tiles, "tiles_%05d.bin" % (frame + LAG)), "rb").read()
    low, vertical = struct.unpack_from("<H", tiles, 0xa004)[0] & 511, struct.unpack_from("<H", tiles, 0xa00c)[0] & 1023
    m = [struct.unpack(">f", v)[0] for v in view]
    heading = (-math.atan2(m[2], m[8]) * 32768 / math.pi) % 65536
    estimate = heading / 32
    best = min((low + 512 * k for k in range(4)), key=lambda h: abs((h - estimate + 1024) % 2048 - 1024))
    return best, vertical


with open(args.output, "wb") as out:
    out.write(struct.pack(">4sII", b"CAM3", len(frames), frames[0][0]))
    for frame, view, cells, focus in frames:
        out.write(b"".join(view))
        out.write(struct.pack(">8I", *cells))
        out.write(struct.pack(">2H", *sky(frame, view)))
        out.write(focus)
print("frames %d..%d (%d)" % (frames[0][0], frames[-1][0], len(frames)))
