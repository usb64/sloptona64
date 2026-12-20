#!/usr/bin/env python3
"""The courses' world objects whose mesh changes as the race runs, for game/race.c to draw.

    world_actors.py CATALOG_DIR WORLD_DIR... --tables OUT_PREFIX

CATALOG_DIR: the race cars' catalogue (tools/scene/convert_start.py merge), extended in place.
WORLD_DIR: a course's world export (the Makefile's $(EXPORT)/worldN: upstream's prepare_world_objects.py
sources/ and the object export objects/), in course order 0, 1, 2.

Rows of upstream's sources/objects.txt (`instance cell bitmap kind variant flags ; ...; placement`) of the
kinds the race chooses (meshpack.h): BOARD 1, TURN 3, CREW 4, SCREEN 5, RANK 6..10, SLOT 11..13, and the
spinning ALWAYS rows (flag SPIN); each reel mesh (SLOT) gets back its glass, the screen-checker face upstream draws
apart (slot_glass). convert_cells.py bakes the rest (ALWAYS, BEARING, CONE); CLOCK 15 is
not drawn yet. A MESHES row (flag 0x800) holds variant + 1 meshes (sources' instance mesh onward), one of
which is drawn; any other row is drawn when its variant is the kind's value.

Each row's meshes are appended to CATALOG_DIR as instances (address 0xc0000000 | course << 20 | mesh: no
model has it), its materials under new names. OUT_PREFIXN.obj, big-endian: "WOB1", the row count; per row
kind, cell (bytes), flags, variant, the catalogue index of its first mesh (halfwords), 4 pad bytes; and for a PLACED
row (flag 0x200) its model-to-world matrix (12 floats, column-major).
Every output is ROM-derived: build/ only.
"""
import argparse
import math
import os
import shutil
import struct

CHOSEN_KINDS = {1, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14}   # 14: the props (CONE), posed by upstream's props
SLOT_KINDS = {11, 12, 13}
PLACED, SPIN, MESHES = 0x200, 0x400, 0x800


def mesh_faces(path):
    """A mesh file's face lines, each with its vertex lines (text, as written)."""
    faces = []
    for line in open(path):
        p = line.split()
        if p and p[0] == "face":
            faces.append([p, []])
        elif p and p[0] == "v":
            faces[-1][1].append(p)
    return faces


def slot_glass(source, listed):
    """The slot machine's glass for a reel mesh: the screen-checker face of its reel list (`listed`, the object
    export's mesh) that upstream's sources leave out (it draws it apart: render/scene/slot_glass.c), turned as the
    sources turned the rest (Ry, fitted from the other faces: the reels' angle 220630+28). Its face lines."""
    faces = mesh_faces(listed)
    glass = [f for f in faces if int(f[0][3]) & 0x8000]
    rest = [f for f in faces if not int(f[0][3]) & 0x8000]
    src = mesh_faces(source)
    assert len(glass) == 1 and [f[0][3:7] for f in rest] == [f[0][3:7] for f in src], source
    pairs = [(list(map(float, a[1:4])), list(map(float, b[1:4]))) for fa, fb in zip(rest, src) for a, b in zip(fa[1], fb[1])]
    angle = math.atan2(sum(p[0] * q[2] - p[2] * q[0] for p, q in pairs), sum(p[0] * q[0] + p[2] * q[2] for p, q in pairs))
    c, s = math.cos(angle), math.sin(angle)
    turn = lambda x, y, z: (c * x - s * z, y, s * x + c * z)
    assert max(max(abs(t - u) for t, u in zip(turn(*p), q)) for p, q in pairs) < 1e-3, source
    head, verts = glass[0]
    lines = [" ".join(head[:7] + ["%.9g" % v for v in turn(*map(float, head[7:10]))] + head[10:])]
    lines += [" ".join(["v"] + ["%.9g" % v for v in turn(*map(float, v[1:4]))] + v[4:]) for v in verts]
    return "".join(l + "\n" for l in lines)


def rows(path):
    for line in open(path):
        if line.strip() and not line.startswith("#"):
            yield line.split()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("catalog")
    ap.add_argument("worlds", nargs="+")
    ap.add_argument("--tables", required=True)
    args = ap.parse_args()
    inst_path = os.path.join(args.catalog, "instances.txt")
    index = sum(1 for _ in rows(inst_path))
    next_mesh = 1 + max(int(n[5:-4]) for n in os.listdir(args.catalog) if n.startswith("mesh_") and n.endswith(".txt"))
    for course, world in enumerate(args.worlds):
        sources, objects = os.path.join(world, "sources"), os.path.join(world, "objects")
        prefix = "w%d_" % course
        with open(os.path.join(args.catalog, "materials", "materials.txt"), "a") as mats:
            for p in rows(os.path.join(objects, "materials", "materials.txt")):
                for ext in (".tga", ".m2t"):
                    src = os.path.join(objects, "materials", p[0][:-4] + ext)
                    if os.path.exists(src):
                        shutil.copy(src, os.path.join(args.catalog, "materials", prefix + p[0][:-4] + ext))
                mats.write(" ".join([prefix + p[0]] + p[1:]) + "\n")
        base_mesh = [int(p[0]) for p in rows(os.path.join(sources, "instances.txt"))]
        by_model = {int(p[1]): int(p[0]) for p in rows(os.path.join(objects, "instances.txt"))}
        table, meshes = [], 0
        with open(inst_path, "a") as inst:
            for line in open(os.path.join(sources, "objects.txt")):
                if line.startswith("#"):
                    continue
                fields = line.split(";")
                head = fields[0].split()
                if len(head) != 6:
                    continue
                instance, cell, _, kind, variant, flags = map(int, head)
                if kind not in CHOSEN_KINDS and not (kind == 0 and flags & SPIN):
                    continue
                record = struct.pack(">BBHHH4x", kind, cell, flags, variant, index)
                if flags & PLACED:
                    record += struct.pack(">12f", *map(float, fields[3].split()))
                table.append(record)
                for k in range(variant + 1 if flags & MESHES else 1):
                    mesh = base_mesh[instance] + k
                    copy = os.path.join(args.catalog, "mesh_%d.txt" % next_mesh)
                    shutil.copy(os.path.join(sources, "mesh_%d.txt" % mesh), copy)
                    if kind in SLOT_KINDS:
                        listed = os.path.join(objects, "mesh_%d.txt" % by_model[int(fields[1].split()[k], 16)])
                        with open(copy, "a") as out:
                            out.write(slot_glass(os.path.join(sources, "mesh_%d.txt" % mesh), listed))
                    inst.write("%d %d\n" % (next_mesh, 0xc0000000 | course << 20 | mesh))
                    next_mesh += 1
                    index += 1
                    meshes += 1
        assert index < 0xffff
        with open("%s%d.obj" % (args.tables, course), "wb") as out:
            out.write(struct.pack(">4sI", b"WOB1", len(table)) + b"".join(table))
        print("world actors, course %d: %d rows, %d meshes" % (course, len(table), meshes))


if __name__ == "__main__":
    main()
