#!/usr/bin/env python3
"""The frame-counter animations of Advanced and Expert (upstream include/clock_actors.h), for game/race.c to draw.

    world_clock.py UPSTREAM_TOOLS CATALOG_DIR WORLD_DIR... --tables OUT_PREFIX

UPSTREAM_TOOLS: upstream's tools/ (prepare_world_objects.py: each group's frames as its handler draws them, the
placement operations baked). CATALOG_DIR: the race cars' catalogue, extended in place (after world_actors.py).
WORLD_DIR: a course's world export, in course order 0, 1, 2 (sources/clock.json: the groups).

Each group's first frame is appended to CATALOG_DIR as a mesh (address 0xd0000000 | course << 20 | group), with
its frames beside it (mesh_N.anim: JSON, per frame per face the header words and the corners), which
convert_actors.py turns into the frames the renderer streams. Groups drawn by an actor's tick (cond ACTOR: Expert's
birds, horses, statue, the windows by bearing) take their frame, and the PLACED ones their placement, from upstream's
expert_actors.c.

OUT_PREFIXN.clk, big-endian: "CLK3", the group count; per group cond, near, shift, cell count (bytes), cells (4
bytes), window (2 halfwords), frames, the catalogue index of its mesh (halfwords), a PLACED group's radius about its
model's origin (float; 0: the group stands in the world) (20 bytes). Then, with actors, what nm_props_world_actors
reads: a DNA1 header (clock_actors.h) without its groups' tables, and the actors.
Every output is ROM-derived: build/ only.
"""
import argparse
import json
import os
import struct
import sys
from pathlib import Path

ACTOR = 9


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("upstream")
    ap.add_argument("catalog")
    ap.add_argument("worlds", nargs="+")
    ap.add_argument("--tables", required=True)
    args = ap.parse_args()
    sys.path.insert(0, args.upstream)
    import prepare_world_objects as pwo   # noqa: E402 (upstream's, from its directory)

    inst_path = os.path.join(args.catalog, "instances.txt")
    index = sum(1 for line in open(inst_path) if line.strip() and not line.startswith("#"))
    next_mesh = 1 + max(int(n[5:-4]) for n in os.listdir(args.catalog) if n.startswith("mesh_") and n.endswith(".txt"))
    for course, world in enumerate(args.worlds):
        table, actors = [], []
        clock = os.path.join(world, "sources", "clock.json")
        groups = json.load(open(clock))["groups"] if os.path.exists(clock) else []
        lists, list_faces = pwo.export_lists(Path(world) / "objects")
        shared = {}    # the same frames (and placements): one mesh
        meshes = faces = 0
        with open(inst_path, "a") as inst:
            for number, g in enumerate(groups):
                key = json.dumps([g["frames"], g.get("ops")])
                if key not in shared:
                    mode, frames = pwo.clock_frames(lists, list_faces, g)
                    text, _ = pwo.mesh_text(mode, frames[0])
                    with open(os.path.join(args.catalog, "mesh_%d.txt" % next_mesh), "w") as out:
                        out.write(text)
                    anim = [[[[int(h) for h in f["head"][2:6]], [float(c) for c in f["normal"]],
                              [[float(c) for c in p] + [int(u), int(v)] for p, u, v in f["v"]]] for f in fr]
                            for fr in frames]
                    with open(os.path.join(args.catalog, "mesh_%d.anim" % next_mesh), "w") as out:
                        json.dump(anim, out, separators=(",", ":"))
                    inst.write("%d %d\n" % (next_mesh, 0xd0000000 | course << 20 | number))
                    radius = max(sum(float(c) ** 2 for c in p) ** 0.5 for fr in frames for f in fr for p, _, _ in f["v"])
                    shared[key] = index, radius if g.get("placed") else 0.0
                    next_mesh += 1
                    index += 1
                    meshes += 1
                    faces += len(frames[0])
                cells = (list(g["cells"]) + [0, 0, 0, 0])[:4]
                table.append(struct.pack(">BBBB4BHHHHf", g["cond"], g["near"], g["shift"], len(g["cells"]), *cells,
                                         g["window"][0], g["window"][1], len(g["frames"]), *shared[key]))
                if g["cond"] == ACTOR and not g["variant"]:   # its other groups follow
                    a = g["actor"]
                    count = pwo.XA_GROUPS[a["kind"]]
                    assert all(h["record"] == g["record"] for h in groups[number:number + count])
                    actors.append(struct.pack(">I3fhHBBH6f", g["handler"], *a["position"], a["heading"], a["cell"],
                                              a["kind"], count, number, *a["params"]))
        assert index < 0xffff
        with open("%s%d.clk" % (args.tables, course), "wb") as out:
            out.write(struct.pack(">4sI", b"CLK3", len(table)) + b"".join(table))
            if actors:
                out.write(struct.pack(">8I", 0x31414e44, 32 + 48 * len(actors), len(table), 1, len(actors), 32, 0, 0) +
                          b"".join(actors))
        print("clock groups, course %d: %d groups, %d meshes, %d faces a frame" % (course, len(table), meshes, faces))


if __name__ == "__main__":
    main()
