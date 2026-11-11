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

Output, big-endian: "CAM4", frame count, first frame; then per frame 12 floats,
8 words, the sky's heading >> 5 (0..2047) and vertical scroll (0..1023) as
halfwords (0xffff without --tiles), the projection's focus (a float), and the
frame's phase (a byte, 3 pad bytes). The
shots of a cinematic change the camera's focus word 501734 (the trace's
`focus=`, from patches/upstream/0002-trace-camera-focus.patch); the geometry
board draws a frame's view with the word of the frame before (checked against
`m2segment --trace-objects`, which records the focus of every draw). ROM-derived:
keep under build/."""
import argparse
import math
import os
import re
import struct

LAG = 1  # the screen shows a frame's view this many frames later

ap = argparse.ArgumentParser()
ap.add_argument("trace")
ap.add_argument("output")
ap.add_argument("--phase", default="3", help="the phases to keep, comma-separated (3: the cinematic; 3,4,5,6,7 the "
                                                  "attract's cinematic, ranking and V.R. demo)")
ap.add_argument("--course", default="0")
ap.add_argument("--tiles")
args = ap.parse_args()
phases = set(args.phase.split(","))
frames = []
focus_of = {}
phase_of = {}
for line in open(args.trace):
    if not line.startswith("T "):
        continue
    phase = re.search(r" phase=(\d+)", line).group(1)
    if phase not in phases or re.search(r" course=(\d+)", line).group(1) != args.course:
        continue
    frame = int(re.search(r" frame=(\d+)", line).group(1))
    view = re.findall(r"view=([0-9a-f.]+)", line)[-1].split(".")
    cells = re.search(r"cells=([0-9a-f.]+)", line).group(1).split(".")[:8]
    focus = re.search(r" focus=([0-9a-f]{8})", line)
    if not focus:
        raise SystemExit("trace has no focus= fields: m2segment needs patches/upstream/0002-trace-camera-focus.patch")
    focus_of[frame] = bytes.fromhex(focus.group(1))
    phase_of[frame] = int(phase)
    frames.append((frame, [bytes.fromhex(v) for v in view], [int(c, 16) for c in cells]))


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
    out.write(struct.pack(">4sII", b"CAM4", len(frames), frames[0][0]))
    for frame, view, cells in frames:
        out.write(b"".join(view))
        out.write(struct.pack(">8I", *cells))
        out.write(struct.pack(">2H", *sky(frame, view)))
        out.write(focus_of.get(frame - 1, focus_of[frame]))
        out.write(struct.pack(">B3x", phase_of[frame]))
print("frames %d..%d (%d)" % (frames[0][0], frames[-1][0], len(frames)))
