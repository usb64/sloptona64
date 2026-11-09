#!/usr/bin/env python3
"""Course scenery for the N64 renderer, from upstream's cell export.

    convert_cells.py CELLS_DIR OUT.bin [--max-texels 4096]

CELLS_DIR: `m2segment ROM N --export-native-cells DIR --race-scenery-lights`
(upstream tools). Its scenery cell meshes share one world-to-view matrix, so
their coordinates are world coordinates; that matrix and the focus are the
camera of frame N, written into OUT.bin as the viewer's camera.

Materials. A Model 2 texture is 4-bit texels coloured by the polygon's colour
through per-channel translation tables, at the face's light level ("luma").
The export holds each texture's raw texels (.m2t: 64-byte header, 2x2 texel
blocks of 4 bits) and decoded images at each light level used (.tga). Here
each texture becomes a CI4 texture (the arcade's own texel indices) and up to
16 palettes of 16 colours: the decoded colours at the light levels its faces
use (palette entry i is the colour found wherever index i is), so every face
draws with the arcade's colours for its light. Textures above --max-texels
texels (the N64's texture memory holds 4096 CI4 texels with their palettes)
are reduced by halving their longer side, sampling indices (not averaging:
they are palette indices). Untextured faces take the exported solid colour.

Light: luma = |n.L| * diffuse + ambient when the face's lit side is the one
the camera sees, else ambient (include/lighting.h upstream; the race light in
world coordinates). Front side only for now.

Output, big-endian (src/scene/scene_format.h): header, camera, textures
(texels, palettes), batches (texture or solid colour, palette, vertex range,
triangles in local vertex indices: at most 64 vertices a batch, tiny3d's
packed vertex layout). Every output is ROM-derived: keep it under build/.
"""
import argparse
import glob
import os
import struct
import sys

import numpy as np
from PIL import Image

RACE_LIGHT = np.array([-0.45, -0.89, -0.45])
MAX_BATCH_VERTICES = 64


def rows(path):
    for line in open(path):
        if line.startswith("#") or not line.strip():
            continue
        yield line.split()


def load_faces(cells):
    faces = []
    for path in sorted(glob.glob(os.path.join(cells, "mesh_*.txt")), key=lambda p: int(p.split("_")[-1][:-4])):
        cur = None
        for p in rows(path):
            if p[0] == "face":
                cur = {"h": tuple(map(int, p[3:7])), "n": np.array(list(map(float, p[7:10]))),
                       "diffuse": int(p[10]), "ambient": int(p[11]), "v": []}
                faces.append(cur)
            elif p[0] == "v":
                cur["v"].append((float(p[1]), float(p[2]), float(p[3]), int(p[4]), int(p[5])))
    return faces


def clip_axis(poly, axis, lo, hi):
    """Sutherland-Hodgman on vertex attribute `axis` (3: u, 4: v): the part of
    the polygon with lo <= value <= hi, attributes interpolated linearly."""
    def clip(points, keep, edge):
        out = []
        for i, cur in enumerate(points):
            prev = points[i - 1]
            ci, pi = keep(cur[axis]), keep(prev[axis])
            if ci != pi:
                t = (edge - prev[axis]) / (cur[axis] - prev[axis])
                out.append(tuple(prev[k] + (cur[k] - prev[k]) * t for k in range(5)))
            if ci:
                out.append(cur)
        return out
    poly = clip(poly, lambda x: x >= lo, lo)
    if len(poly) >= 3:
        poly = clip(poly, lambda x: x <= hi, hi)
    return poly if len(poly) >= 3 else []


def split_long(fc, limit=512 * 8):
    """A face whose texture coordinates span more than `limit` (arcade units,
    8 a texel) split into slabs, so each piece fits tiny3d's s10.5 range."""
    pieces = [list(fc["v"])]
    for axis in (3, 4):
        out = []
        for poly in pieces:
            lo, hi = min(v[axis] for v in poly), max(v[axis] for v in poly)
            if hi - lo <= limit:
                out.append(poly)
                continue
            a = lo
            while a < hi:
                part = clip_axis(poly, axis, a, min(hi, a + limit))
                if part:
                    out.append(part)
                a += limit
        pieces = out
    return [dict(fc, v=piece) for piece in pieces]


def m2t_indices(path, w, h):
    data = open(path, "rb").read()[64:]
    idx = np.zeros((h, w), np.uint8)
    quads = np.frombuffer(data[: (w * h // 4) * 2], dtype="<u2")
    for i, q in enumerate(quads):
        x, y = (i % (w // 2)) * 2, (i // (w // 2)) * 2
        for n in range(4):
            idx[y + n // 2, x + n % 2] = (q >> (n * 4)) & 15
    return idx


def tga_rgba(path):
    return np.asarray(Image.open(path).convert("RGBA"))


def to5551(rgba):
    r, g, b, a = (int(c) for c in rgba)
    return ((r >> 3) << 11) | ((g >> 3) << 6) | ((b >> 3) << 1) | (1 if a >= 128 else 0)


def palette_from(idx, rgba):
    pal = [0] * 16
    for i in range(16):
        ys, xs = np.nonzero(idx == i)
        if len(ys):
            pal[i] = to5551(rgba[ys[0], xs[0]])
    return pal


def reduce(idx, max_texels):
    sx = sy = 1
    while idx.shape[0] * idx.shape[1] > max_texels:
        if idx.shape[1] >= idx.shape[0]:
            idx = idx[:, ::2]; sx *= 2
        else:
            idx = idx[::2, :]; sy *= 2
    return idx, sx, sy


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("cells")
    ap.add_argument("output")
    ap.add_argument("--max-texels", type=int, default=4096)
    args = ap.parse_args()
    cells = args.cells

    inst = next(rows(os.path.join(cells, "instances.txt")))
    f = list(map(float, inst[4:]))
    matrix, focus, center = f[0:12], f[12:14], (f[21], f[22])

    variants = {}  # texture key -> {luma: (tga, format, w, h)}
    for p in rows(os.path.join(cells, "materials", "materials.txt")):
        name, fmt, w, h = p[0], p[1], int(p[2]), int(p[3])
        key, luma = tuple(map(int, p[4:8])), int(p[8])
        variants.setdefault(key, {})[luma] = (name, fmt, w, h)
    solids = {}
    for p in rows(os.path.join(cells, "solid_materials.txt")):
        v = list(map(int, p))
        solids.setdefault(tuple(v[:4]), {})[v[4]] = v[5]

    faces = [piece for fc in load_faces(cells) for piece in split_long(fc)]
    # Light per face (front side), and the variant luma nearest to it.
    for fc in faces:
        dotl = float(fc["n"] @ RACE_LIGHT)
        luma = max(0, min(255, int((-dotl if dotl < 0 else 0) * fc["diffuse"] + fc["ambient"])))
        fc["luma"] = luma

    textures = []      # (key, w, h, sx, sy, texels bytes, palettes list, cutout, wrap flags)
    tex_index = {}
    batches = {}       # (kind, index, palette) -> list of faces
    skipped = 0
    for fc in faces:
        h = fc["h"]
        if h[0] & 0x8000:      # screen-space checker panels: later
            skipped += 1
            continue
        if h[0] & 0x4000:
            lumas = variants.get(h)
            if not lumas:
                skipped += 1
                continue
            vl = min(lumas, key=lambda l: abs(l - fc["luma"]))
            if h not in tex_index:
                name, fmt, w, hh = lumas[vl]
                idx = m2t_indices(os.path.join(cells, "materials", name[:-4] + ".m2t"), w, hh)
                tex_index[h] = len(textures)
                small, sx, sy = reduce(idx, args.max_texels)
                textures.append({"key": h, "w": small.shape[1], "h": small.shape[0], "sx": sx, "sy": sy,
                                 "full": idx, "small": small, "fmt": fmt, "pal_lumas": [], "w0": w, "h0": hh})
            t = textures[tex_index[h]]
            if vl not in t["pal_lumas"]:
                if len(t["pal_lumas"]) >= 16:
                    vl = min(t["pal_lumas"], key=lambda l: abs(l - vl))
                else:
                    t["pal_lumas"].append(vl)
            batches.setdefault(("T", tex_index[h], t["pal_lumas"].index(vl)), []).append(fc)
        else:
            lumas = solids.get(h)
            if not lumas:
                skipped += 1
                continue
            vl = min(lumas, key=lambda l: abs(l - fc["luma"]))
            batches.setdefault(("S", lumas[vl], 0), []).append(fc)

    # Palettes from the decoded images.
    for t in textures:
        t["palettes"] = []
        for l in t["pal_lumas"]:
            name = variants[t["key"]][l][0]
            t["palettes"].append(palette_from(t["full"], tga_rgba(os.path.join(cells, "materials", name))))
        t["cutout"] = t["fmt"] == "ARGB1555"

    # Vertex scale: positions as int16 times 1/SCALE.
    allv = np.array([v[:3] for fc in faces for v in fc["v"]])
    extent = float(np.abs(allv).max())
    scale = 1
    while extent * scale * 2 < 30000 and scale < 64:
        scale *= 2

    out_batches = []
    for (kind, index, pal), flist in sorted(batches.items(), key=lambda kv: (kv[0][0], kv[0][1], kv[0][2])):
        t = textures[index] if kind == "T" else None
        chunk_v, chunk_t = [], []
        def flush():
            if chunk_t:
                out_batches.append((kind, index, pal, list(chunk_v), list(chunk_t)))
            chunk_v.clear(); chunk_t.clear()
        for fc in flist:
            n = len(fc["v"])
            if len(chunk_v) + n > MAX_BATCH_VERTICES:
                flush()
            base = len(chunk_v)
            us = [v[3] / 8.0 for v in fc["v"]]; vs = [v[4] / 8.0 for v in fc["v"]]
            if t:
                # Texel units of the reduced texture; shift whole repeats so
                # tiny3d's s10.5 range holds them.
                us = [u / t["sx"] for u in us]; vs = [v / t["sy"] for v in vs]
                du = np.floor(min(us) / t["w"]) * t["w"]; dv = np.floor(min(vs) / t["h"]) * t["h"]
                us = [u - du for u in us]; vs = [v - dv for v in vs]
            for (x, y, z, _, _), u, v in zip(fc["v"], us, vs):
                chunk_v.append((int(round(x * scale)), int(round(y * scale)), int(round(z * scale)),
                                int(round(u * 32)), int(round(v * 32))))
            for k in range(1, n - 1):
                chunk_t.append((base, base + k, base + k + 1))
        flush()

    # Write.
    blob = bytearray()
    def align(n=8):
        while len(blob) % n:
            blob.append(0)
    tex_records, batch_records = [], []
    for t in textures:
        align(8)
        texel_off = len(blob)
        small = t["small"]
        for y in range(small.shape[0]):
            row = small[y]
            for x in range(0, small.shape[1], 2):
                blob.append((int(row[x]) << 4) | int(row[x + 1]))
        align(8)
        pal_off = len(blob)
        for pal in t["palettes"]:
            for c in pal:
                blob += struct.pack(">H", c)
        h0 = t["key"][0]
        flags = (1 if t["cutout"] else 0) | (2 if h0 & 0x40 else 0) | (4 if h0 & 0x80 else 0) \
            | (8 if h0 & 0x100 else 0) | (16 if h0 & 0x200 else 0)
        tex_records.append(struct.pack(">HHHHII", t["w"], t["h"], len(t["palettes"]), flags, texel_off, pal_off))
    for kind, index, pal, verts, tris in out_batches:
        align(16)
        vert_off = len(blob)
        if len(verts) % 2:
            verts = verts + [verts[-1]]
        for a, b in zip(verts[0::2], verts[1::2]):
            rgba = 0xFFFFFFFF if kind == "T" else ((index & 0xFFFFFF) << 8) | 0xFF
            blob += struct.pack(">hhhH", a[0], a[1], a[2], 0)
            blob += struct.pack(">hhhH", b[0], b[1], b[2], 0)
            blob += struct.pack(">II", rgba, rgba)
            blob += struct.pack(">hhhh", a[3], a[4], b[3], b[4])
        tri_off = len(blob)
        for tri in tris:
            blob += bytes(tri)
        solid = 0 if kind == "T" else ((index & 0xFFFFFF) << 8) | 0xFF
        batch_records.append(struct.pack(">BBHHHIII", 0 if kind == "T" else 1, pal, index if kind == "T" else 0,
                                         len(verts), len(tris), solid, vert_off, tri_off))
    header = struct.pack(">4sIIIf", b"SCN1", len(textures), len(out_batches), 0, 1.0 / scale)
    camera = struct.pack(">12f2f2f", *matrix, *focus, *center)
    table = header + camera + b"".join(tex_records) + b"".join(batch_records)
    pad = (-len(table)) % 16
    base = len(table) + pad
    # Offsets in records are relative to the blob: the loader adds `base`.
    with open(args.output, "wb") as out:
        out.write(table + bytes(pad) + blob)
    print("faces %d (skipped %d), textures %d (%d palettes), batches %d, vertices %d, triangles %d, scale %d, %d KiB"
          % (len(faces), skipped, len(textures), sum(len(t["palettes"]) for t in textures), len(out_batches),
             sum(len(b[3]) for b in out_batches), sum(len(b[4]) for b in out_batches), scale,
             (base + len(blob)) // 1024))


if __name__ == "__main__":
    main()
