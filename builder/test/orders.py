#!/usr/bin/env python3
"""orders.py DIR: the drawing order of each scene steps.mjs left in DIR/order (CHAIN), worked out with build/draw_order,
into builder/data (its name: the course and the scene's hash). Minutes each, on every core."""
import hashlib
import pathlib
import subprocess
import sys

REPO = pathlib.Path(__file__).resolve().parent.parent.parent
work = pathlib.Path(sys.argv[1]) / "order"
for scene in sorted(work.glob("course?.scn")):
    course, key = scene.stem, hashlib.sha256(scene.read_bytes()).hexdigest()[:16]
    out = REPO / f"builder/data/{course}-{key}.order"
    if not out.exists():
        others = next(p for p in work.iterdir() if p.name.startswith(course) and p.suffix not in (".scn", ".vtx", ".order"))
        subprocess.run([REPO / "build/draw_order", scene, REPO / f"build/romdata/export/{course}.view", others, f"{out}.new", *(["strict"] if course == "course0" else [])], check=True)
        pathlib.Path(f"{out}.new").rename(out)
    print(out.name)
