#!/usr/bin/env python3
"""The arcade's camera path through a scene, from an attract trace.

    camera_path.py TRACE OUT.cam --phase 3 --course 0

TRACE: `m2segment ROM FRAMES --trace-race FILE --trace-attract` (upstream).
For each frame of the given phase and course: the view matrix (world to view,
column-major 3x4, the trace's last `view=` field) and the draw bitmap of the
scenery cells (the first 8 words of `cells=`, 501520: cell = word * 32 + bit).
Output, big-endian: "CAM1", frame count, first frame; then per frame 12 floats
and 8 words. The display shows a frame's view two frames later; the viewer
plays the views in order. ROM-derived: keep under build/."""
import argparse
import re
import struct

ap = argparse.ArgumentParser()
ap.add_argument("trace")
ap.add_argument("output")
ap.add_argument("--phase", default="3")
ap.add_argument("--course", default="0")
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
    frames.append((frame, [bytes.fromhex(v) for v in view], [int(c, 16) for c in cells]))
with open(args.output, "wb") as out:
    out.write(struct.pack(">4sII", b"CAM1", len(frames), frames[0][0]))
    for _, view, cells in frames:
        out.write(b"".join(view))
        out.write(struct.pack(">8I", *cells))
print("frames %d..%d (%d)" % (frames[0][0], frames[-1][0], len(frames)))
