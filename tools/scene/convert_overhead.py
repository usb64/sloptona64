#!/usr/bin/env python3
"""What stands over a course, for the weather: where rain, snow and leaves cannot fall, and where leaves come from.

    convert_overhead.py CELLS_DIR VIDEO_DIR RACE_TRACE PACK OUT.ovr

CELLS_DIR, VIDEO_DIR, RACE_TRACE: as convert_cells.py's. PACK: the course's gameplay packs, less .dnr and -route0.dnp.
World units in tiles of TILE. Two tables, each a tile's height: roofs, where the arcade itself marks the road as a tunnel
(bit TUNNEL of its mapping: one stretch of Expert, one of Advanced, none of Beginner), the ground or roof over it: what is
under that height is sheltered; trees, the top of those within TREE_REACH tiles, near the road too.
Output, big-endian (read by src/render/render.c overhead_load): "OVR1", the counts of both; per table its tiles' keys,
sorted (x + 32768 << 16 | z + 32768), then their heights (int16, quarter units; a word's padding). ROM-derived: build/ only.
"""
import os
import struct
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import convert_cells as cc

TILE = 4.0             # render.c's
ROAD_REACH = 28.0      # how far from the cars' way a roof matters: the box what falls is drawn in
TUNNEL, TUNNEL_WIDE = 256, 14.0   # within it of a tunnel's middle there is a roof, seen by the tile's centre or not
ROOF = 7.0             # its height then
ROOF_OVER = 3.5
TREE_REACH = 2


def key(x, z):
    return (x + 32768) << 16 | (z + 32768)


def tunnels(pack):
    """The course's first driving line, a row about 8 units: positions, and whether the road there is a tunnel's."""
    road, line = (open(pack + e, "rb").read() for e in (".dnr", "-route0.dnp"))
    head = struct.unpack("<8I", road[:32])
    flags = [struct.unpack_from("<2H", road, 32 + 164 * head[3] + 4 * i)[1] for i in range(head[4])]
    rows = [struct.unpack_from("<4f5hH", line, 32 + 28 * i) for i in range(struct.unpack("<8I", line[:32])[4])]
    return np.array([r[:3] for r in rows]), np.array([r[9] < len(flags) and bool(flags[r[9]] & TUNNEL) for r in rows])


def levels(faces):
    """Each tile's highest level surface at its centre."""
    top = {}
    for fc in faces:
        v = np.array([p[:3] for p in fc["v"]])
        for i in range(1, len(v) - 1):
            a, b, c = v[0], v[i], v[i + 1]
            n = np.cross(b - a, c - a)
            size = np.linalg.norm(n)
            if size < 1e-6 or abs(n[1]) < 0.35 * size:
                continue
            tri = np.array([a, b, c])
            lo, hi = np.ceil(tri.min(0) / TILE - 0.5).astype(int), np.floor(tri.max(0) / TILE - 0.5).astype(int)
            if hi[0] < lo[0] or hi[2] < lo[2]:
                continue
            x, z = np.meshgrid(np.arange(lo[0], hi[0] + 1), np.arange(lo[2], hi[2] + 1), indexing="ij")
            px, pz = (x + 0.5) * TILE, (z + 0.5) * TILE
            inside = np.ones(x.shape, bool)
            for p, q in ((a, b), (b, c), (c, a)):
                side = (q[0] - p[0]) * (pz - p[2]) - (q[2] - p[2]) * (px - p[0])
                inside &= side * -n[1] >= -1e-6 * size
            y = a[1] - (n[0] * (px - a[0]) + n[2] * (pz - a[2])) / n[1]
            for tx, tz, ty in zip(x[inside], z[inside], y[inside]):
                k = (int(tx), int(tz))
                top[k] = max(top.get(k, -1e9), float(ty))
    return top


def main():
    cells, video, trace, pack, output = sys.argv[1:6]
    tables = cc.Tables(video)

    def cutout(fc):
        return bool(fc["h"][0] & 0x4000) and (fc["h"][0] >> 13) & 3 == 3

    def green(fc):   # render.c's leafy()
        r, g, b = tables.ramps(fc["h"])[63::64]
        return g > r and g > b

    faces = cc.load_faces(cells)
    ways = cc.race_eyes(trace, grid=8.0, height=0.0)
    top = levels([fc for fc in faces if not cutout(fc)])
    roofs, near = {}, set()
    reach = int(ROAD_REACH / TILE)
    for x, y, z in ways:
        cx, cz = int(x // TILE), int(z // TILE)
        near.update((tx, tz) for tx in range(cx - reach, cx + reach + 1) for tz in range(cz - reach, cz + reach + 1))
    line, tunnel = tunnels(pack)
    for tx, tz in near if tunnel.any() else ():
        far = np.hypot(line[:, 0] - (tx + 0.5) * TILE, line[:, 2] - (tz + 0.5) * TILE)
        at = int(far.argmin())
        if tunnel[at] and far[at] <= ROAD_REACH:
            h = top.get((tx, tz), -1e9)
            if h > line[at, 1] + ROOF_OVER:
                roofs[tx, tz] = h
            elif far[at] < TUNNEL_WIDE:
                roofs[tx, tz] = line[at, 1] + ROOF
    trees = {}
    for fc in faces:
        if not cutout(fc) or not green(fc):
            continue
        v = np.array([p[:3] for p in fc["v"]])
        steps = max(2, int(np.ptp(v, 0).max() / TILE) + 2)
        for a, b in zip(v, np.roll(v, -1, 0)):   # its sides' way over the ground
            for x, z in np.linspace(a, b, steps)[:, [0, 2]]:
                for dx in range(-TREE_REACH, TREE_REACH + 1):
                    for dz in range(-TREE_REACH, TREE_REACH + 1):
                        k = (int(x // TILE) + dx, int(z // TILE) + dz)
                        if k in near:
                            trees[k] = max(trees.get(k, -1e9), v[:, 1].max())
    with open(output, "wb") as f:
        f.write(struct.pack(">4sII", b"OVR1", len(roofs), len(trees)))
        for table in (roofs, trees):
            order = sorted(table, key=lambda k: key(*k))
            f.write(struct.pack(">%dI" % len(order), *[key(*k) for k in order]))
            f.write(struct.pack(">%dh" % len(order), *[int(np.floor(table[k] * 4 + 0.501)) for k in order]) + bytes(len(order) % 2 * 2))
    driven = {(int(x // TILE), int(z // TILE)): y for x, y, z in ways}
    under = sum(1 for k, y in driven.items() if roofs.get(k, -1e9) > y + ROOF_OVER)
    print("%s: %d roof tiles (%d of the %d the cars drove over), %d tree tiles"
          % (output, len(roofs), under, len(driven), len(trees)))


if __name__ == "__main__":
    main()
