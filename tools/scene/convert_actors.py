#!/usr/bin/env python3
"""Everything the arcade draws besides the scenery cells (cars, wheels,
props, logos), with each object's transform for every frame of a camera path.

    convert_actors.py OBJECTS_DIR OBJECTS_TRACE CELLS_DIR VIDEO_DIR CAMERA_PATH OUT.act OUT.afr
        [--max-texels 4096]

OBJECTS_TRACE, OBJECTS_DIR: `m2segment ROM N --trace-objects FILE FIRST LAST
--trace-objects-models DIR` (patches/upstream/0003-trace-objects.patch): every
object the geometry board draws in those frames (source address, the
object-to-view matrix it is drawn with) and the mesh of each address. Objects
of the scenery cells (CELLS_DIR's instances, and objects most of whose
vertices are cell vertices) are left out: the scene file
(tools/scene/convert_cells.py) has those. VIDEO_DIR: the video tables, as for
convert_cells.py. CAMERA_PATH: tools/scene/camera_path.py's output; objects
traced at frame F + 1 are drawn with the view of the path's frame F (checked:
equal matrices for the cells), and the arcade shows them at frame F + 1
(checked against camera cuts and model switches).

Colours as convert_cells.py stores them (ramps and nibble lumas per material).
The objects move, so the N64 lights every face every frame
(include/lighting.h upstream: the race light, the side test, specular). A
solid face's colour is exact; a textured batch gets the palette of its
brightest face and every face a shade (its light over that one), multiplied
in: exact for that face, close for the others (a batch is one material of one
mesh, mostly faces turned the same way).

OUT.act, big-endian: "ACT3", counts of materials, meshes, batches, faces,
the size of the file; material records (as convert_cells.py), mesh records
(first batch, batches, first face, faces, vertex offset, vertices, scale
shift), batch records (material, top bit set for decals: faces on an earlier
face, drawn after the rest in decal depth mode; bit 14 for one-sided faces, culled from behind; first vertex, vertices, triangles,
triangle offset, first face, faces; material flag 64: glass, the arcade's screen-checker faces, drawn last in
the mesh at half alpha without writing depth), face records (16 bytes: the normal in
1/127, the centre in the mesh's units, diffuse, ambient, specular control and
scale, first vertex, vertices); padding to 16; blob. The game loads it whole (packed:
Makefile). OUT.vtx, beside it: the vertices, read from the ROM a mesh at a time when first drawn (each draw has its own
copies): pairs (each batch starts on one) of 20 bytes, both positions in 1/2^shift units, then both texture
coordinates, which the game spreads into tiny3d's packed pairs of 32; padding to 8; the mesh's vertex offset is into it.

    convert_actors.py --catalog EXPORT_DIR VIDEO_DIR OUT.act OUT.cat

The second form converts a model catalogue (m2segment --export-native-race-
cars: the 40 cars' bodies, wheels, windows and shadows in the order upstream's
tables number them) and writes OUT.cat: "CAT2", the instance count, each
instance's model address (words), then its mesh number (halfwords; 0xffff
for an instance without faces), then the count of tunnel twins (word) and the
pairs (mesh, twin; halfwords): with --tunnel VIDEO2, each mesh with the
windows' texture is written twice, the twin with Advanced's tunnel texture
(the race swaps them while the player is in a tunnel).

OUT.anm (beside OUT.act), big-endian: "ANM1", the count of animated meshes (CATALOG's mesh_N.anim:
tools/scene/world_clock.py); per mesh (16 bytes) its mesh number, frames, points, texture coordinate sets (0:
they do not change), batches, flags (1: the batches' materials change), the offset of its data: each vertex's
point (halfwords), with sets each vertex's set, then per frame the points (3 halfwords, output units), the sets
(2 halfwords), with flag 1 each batch's material, padding to 4, each face's normal (3 bytes, times 127), light on
its lit side (a byte: the race light, no specular) and normal . centre (a float); the maps and each frame are
padded to 8.

OUT.afr (read in order, frame after frame), big-endian: "AFR3", frames, first
frame, the most objects of any frame; per frame its object count (halfword) and
per object the mesh (halfword; top bit: a delta from the same slot of the frame
before, which held the same mesh and exponent), the exponent e (a byte, then a
byte: 1 for a car's window glass, its reflection moved by the player), the object-to-view matrix's rotation x 2^e (9 int16; e is 12 but for
objects scaled large) and translation in 1/64 units (3 int32), column-major as
the camera path's. The Makefile compresses it (mkasset, LZ4) for asset_fopen.

Every output is ROM-derived: build/ only.
"""
import argparse
import glob
import json
import os
import struct
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import convert_cells as cc  # noqa: E402

MAX_BATCH_VERTICES = 64

# The windows' texture header, and the one 6fe0 -> 19dc8 writes over it while the player is in a tunnel of
# Advanced (word 0 |= 0x3c0: wrap and mirror; word 2 = a 64x64 texture of that course's texture RAM): upstream's
# tools/tunnel_windows.py.
WINDOW = (0x4409, 0, 0x1b98, 0x4680)
TUNNEL = (0x47c9, 0, 0x0c0c, 0x4680)
# The player's car's window frame with its three bars, on the front and the rear window alike; the front's faces get
# a copy without the bars (the author, 21 December), told apart by a bit the arcade's header does not use here.
BARS = (0x6411, 0, 0x1810, 0xb00)
NO_BARS = (0x6411, 0x10000, 0x1810, 0xb00)
# The opponents' shadow, solid black on the arcade; here under the player's car, whose own (a screen checker) the export
# has not: drawn as a checker's half coverage.
SHADOW = 0x8d9e42


def tunnel_indices(video, h):
    """The 4-bit texels of header h from a video dump's texture RAM (upstream prepare_palette_probe.texels)."""
    sheet = np.fromfile(os.path.join(video, "tex1.bin" if h[2] & 0x1000 else "tex0.bin"), "<u4")
    w, hh = 32 << (h[0] & 7), 32 << ((h[0] >> 3) & 7)
    bx, by = (h[2] & 63) * 32, ((h[2] >> 6) & 31) * 32
    out = np.zeros((hh, w), np.uint8)
    for v in range(hh):
        for u in range(w):
            x, y = bx + u, by + v
            fold = 512 if x >= 1024 else 0
            if fold:
                x -= 1024
            off = (((y >> 1) ^ fold) << 9) + (x >> 1)
            bit = ((off & 1) << 4) | ((1 ^ (v & 1)) << 3) | ((1 ^ (u & 1)) << 2)
            out[v, u] = (int(sheet[(off >> 1) & 0x7ffff]) >> bit) & 15
    return out


def load_mesh(path):
    faces, mode, cur = [], 0, None
    for p in cc.rows(path):
        if p[0] == "mode":
            mode = int(p[1])
        elif p[0] == "face":
            h = tuple(map(int, p[3:7]))
            if h == BARS and float(p[9]) < 0:   # the front window
                h = NO_BARS
            cur = {"mode": mode, "attr": int(p[2]), "h": h, "n": np.array(list(map(float, p[7:10]))),
                   "diffuse": int(p[10]), "ambient": int(p[11]), "spec_control": int(p[12]),
                   "spec_scale": int(p[13]), "v": []}
            faces.append(cur)
        elif p[0] == "v":
            cur["v"].append((float(p[1]), float(p[2]), float(p[3]), int(p[4]), int(p[5])))
    return faces


def clip_convex(subject, clip):
    """Sutherland-Hodgman: the part of convex polygon `subject` inside convex
    polygon `clip` (2D, counter-clockwise)."""
    out = subject
    for k in range(len(clip)):
        a, b = clip[k - 1], clip[k]
        inp, out = out, []
        if not inp:
            break
        side = lambda p: (b[0] - a[0]) * (p[1] - a[1]) - (b[1] - a[1]) * (p[0] - a[0])
        for m in range(len(inp)):
            p, q = inp[m - 1], inp[m]
            sp, sq = side(p), side(q)
            if sq >= 0:
                if sp < 0:
                    t = sp / (sp - sq); out.append((p[0] + (q[0] - p[0]) * t, p[1] + (q[1] - p[1]) * t))
                out.append(q)
            elif sp >= 0:
                t = sp / (sp - sq); out.append((p[0] + (q[0] - p[0]) * t, p[1] + (q[1] - p[1]) * t))
    return out


def area2(poly):
    return sum(poly[k - 1][0] * poly[k][1] - poly[k][0] * poly[k - 1][1] for k in range(len(poly))) / 2


def decals(faces):
    """Faces lying on part of an earlier face of the mesh (liveries,
    numbers): the arcade sorts polygons, the N64 has a depth buffer, so these
    are drawn after the rest of the mesh in the RDP's decal depth mode."""
    planes = []
    for fc in faces:
        v = np.array([p[:3] for p in fc["v"]])
        n = np.zeros(3)
        for i in range(1, len(v) - 1):
            n += np.cross(v[i] - v[0], v[i + 1] - v[0])
        length = np.linalg.norm(n)
        n = n / length if length > 1e-9 else n
        planes.append((n, float(n @ v[0]), v))
    out = []
    for j, (nj, dj, vj) in enumerate(planes):
        hit = False
        for i in range(j):
            ni, di, vi = planes[i]
            dot = float(ni @ nj)
            if abs(dot) < 0.995 or abs(di - dj * (1 if dot > 0 else -1)) > 0.01 or cc.back_to_back(faces[i], faces[j]):
                continue
            # Both in the plane's 2D coordinates, counter-clockwise.
            e1 = vj[1] - vj[0]; e1 = e1 / (np.linalg.norm(e1) or 1); e2 = np.cross(nj, e1)
            pj = [(float(p @ e1), float(p @ e2)) for p in vj]
            pi = [(float(p @ e1), float(p @ e2)) for p in vi]
            if area2(pj) < 0: pj = pj[::-1]
            if area2(pi) < 0: pi = pi[::-1]
            small = min(abs(area2(pj)), abs(area2(pi)))
            inter = clip_convex(pj, pi)
            if small > 1e-6 and len(inter) >= 3 and area2(inter) > 0.05 * small:
                hit = True
                break
        out.append(hit)
    return out


def traced_objects(args):
    """Per path frame its objects (mesh, object-to-view matrix), the meshes
    used, the addresses left out as cell duplicates, the frame count and the
    first frame."""
    cell_addresses = {int(p[1]) for p in cc.rows(os.path.join(args.cells, "instances.txt"))}
    cam = open(args.camera_path, "rb").read()
    assert cam[:4] == b"CAM4", "camera path: not CAM4"
    count, first = struct.unpack_from(">II", cam, 4)

    # The cells' vertices, to recognise objects the scene file already has.
    cell_points = set()
    for path in glob.glob(os.path.join(args.cells, "mesh_*.txt")):
        for p in cc.rows(path):
            if p[0] == "v":
                cell_points.add(tuple(round(float(x), 1) for x in p[1:4]))

    def duplicates_cells(mesh, matrix, index):
        """Most of the mesh's vertices, placed in the world, on cell vertices."""
        m = struct.unpack_from(">12f", cam, 12 + index * 92)
        r = np.array([[m[c * 3 + a] for c in range(3)] for a in range(3)])
        rm = np.array([[matrix[c * 3 + a] for c in range(3)] for a in range(3)])
        points = [np.array(list(map(float, p[1:4]))) for p in cc.rows(os.path.join(args.objects, "mesh_%d.txt" % mesh))
                  if p[0] == "v"]
        world = [r.T @ (rm @ v + np.array(matrix[9:12]) - np.array(m[9:12])) for v in points]
        hits = sum(1 for w in world if tuple(np.round(w, 1)) in cell_points)
        return points and hits > len(points) // 2

    # Objects per path frame: those traced one frame later (the geometry
    # board draws a frame with the view of the frame before). An object is
    # its address and its mesh (the window glass is a RAM model whose
    # reflection moves: one mesh per decoding).
    per_frame = [[] for _ in range(count)]
    used, checked, first_mesh = {}, {}, {}
    for line in open(args.trace):
        p = line.split()
        if p[0] != "O":
            continue
        index = int(p[1]) - 1 - first
        address, mesh = int(p[2], 16), int(p[-1])
        if not 0 <= index < count or address in cell_addresses or mesh < 0:
            continue
        matrix = [float(x) for x in p[4:16]]
        if address < 0x10000:
            # A RAM model (the window glass): its reflection's texture
            # coordinates move every frame; for now, its first decoding.
            mesh = first_mesh.setdefault(address, mesh)
        if address not in checked:
            checked[address] = duplicates_cells(mesh, matrix, index)
        if checked[address]:
            continue
        used.setdefault(mesh, len(used))
        per_frame[index].append((mesh, matrix, address < 0x10000))
    duplicates = sorted(a for a, d in checked.items() if d)
    return per_frame, used, duplicates, count, first


def main():
    ap = argparse.ArgumentParser()
    if len(sys.argv) > 1 and sys.argv[1] == "--catalog":
        # A model catalogue: every instance of an export, in order.
        for name in ("objects", "video", "output", "index_output"):
            ap.add_argument(name)
        ap.add_argument("--max-texels", type=int, default=4096)
        ap.add_argument("--tunnel", metavar="VIDEO2", help="an Advanced race's video dump: the windows' tunnel twins")
        args = ap.parse_args(sys.argv[2:])
        args.trace = None
    else:
        for name in ("objects", "trace", "cells", "video", "camera_path", "output", "frames_output"):
            ap.add_argument(name)
        ap.add_argument("--max-texels", type=int, default=4096)
        args = ap.parse_args()
        args.tunnel = None
    tables = cc.Tables(args.video)
    texture_files = {}
    for p in cc.rows(os.path.join(args.objects, "materials", "materials.txt")):
        texture_files.setdefault(tuple(map(int, p[4:8])), (p[0], int(p[2]), int(p[3])))
    if BARS in texture_files:
        texture_files[NO_BARS] = texture_files[BARS]
    shadow = None
    if args.trace:
        per_frame, used, duplicates, count, first = traced_objects(args)
    else:
        catalog = [int(p[0]) for p in cc.rows(os.path.join(args.objects, "instances.txt"))]
        shadow = next((int(p[0]) for p in cc.rows(os.path.join(args.objects, "instances.txt")) if int(p[1]) == SHADOW), None)
        used = {}
        for mesh in catalog:
            used.setdefault(mesh, len(used))
        per_frame, duplicates = [], []

    materials, material_index = [], {}

    def material(h):
        key = h if h[0] & 0x4000 else (h[0] & 0x8000,) + h[1:]   # untextured: the colour, and glass or not
        if key in material_index:
            return material_index[key]
        m = {"h": h, "textured": bool(h[0] & 0x4000), "ramps": tables.ramps(h), "glass": bool(h[0] & 0x8000)}
        if m["textured"]:
            if h == TUNNEL:
                idx = tunnel_indices(args.tunnel, h)
            else:
                name, w, hh = texture_files[h]
                idx = cc.m2t_indices(os.path.join(args.objects, "materials", name[:-4] + ".m2t"), w, hh)
                if h == NO_BARS:
                    for y in (32, 61, 90):      # each bar six rows: clear between the frame's sides, plain on them
                        idx[y:y + 6] = 3
                        idx[y:y + 6, 5:59] = 15
            small, sx, sy = cc.reduce(idx, args.max_texels)
            m.update(small=small, sx=sx, sy=sy, lumas=tables.nibble_lumas(h), cutout=((h[0] >> 13) & 3) == 3)
        material_index[key] = len(materials)
        materials.append(m)
        return material_index[key]

    missing_frames = set()

    def frame_material(h, base):
        """The material of an animated face's header in a frame (its first frame's when that texture is missing)."""
        h = tuple(h)
        if h[0] & 0x4000 and h not in texture_files:
            missing_frames.add(h)
            h = base
        return material(h)

    def corners(m, vs, scale):
        """A face's corners in output units: positions, and texture coordinates in the material's reduced texels
        (moved by whole textures to start near 0)."""
        us = [v[3] / 8.0 for v in vs]; ws = [v[4] / 8.0 for v in vs]
        if m["textured"]:
            w, hh = m["small"].shape[1], m["small"].shape[0]
            us = [u / m["sx"] for u in us]; ws = [v / m["sy"] for v in ws]
            du = np.floor(min(us) / w) * w; dv = np.floor(min(ws) / hh) * hh
            us = [u - du for u in us]; ws = [v - dv for v in ws]
        return [(int(round(v[0] * scale)), int(round(v[1] * scale)), int(round(v[2] * scale)),
                 int(round(u * 32)), int(round(t * 32))) for v, u, t in zip(vs, us, ws)]

    def anim_faces(fc, anim):
        """Per frame a face's record: its normal (times 127), its light on the lit side (the race light, no specular)
        and normal . centre: the renderer's side test then needs no lighting."""
        out = []
        for fr in anim:
            _, normal, corners_k = fr[fc["track"]]
            n = [int(round(max(-1.0, min(1.0, c)) * 127)) for c in normal]
            unit = np.array(n, float) / 127.0
            lit = abs(float(unit @ cc.RACE_LIGHT)) * fc["diffuse"] + fc["ambient"]
            centre = np.mean([c[:3] for c in corners_k], axis=0)
            out.append(struct.pack(">3bBf", *n, int(max(0, min(255, lit + cc.TIE))), round(float(unit @ centre), 4) + 0.0))
        return out

    def anim_record(vsrc, tracks, frames, faces):
        """An animated mesh's frames: its points (vertices that move alike) and texture coordinates (likewise),
        each vertex's point and coordinate set, per frame their values and each batch's material."""
        points, uvs = {}, {}
        vmap = [points.setdefault(tuple(c[:3] for c in v), len(points)) for v in vsrc]
        umap = [uvs.setdefault(tuple(c[3:] for c in v), len(uvs)) for v in vsrc]
        moving_uv = any(len(set(t)) > 1 for t in uvs)
        changing = any(len(set(t)) > 1 for t in tracks)
        assert len(points) < 0x10000 and len(uvs) < 0x10000
        data = struct.pack(">%dH" % len(vmap), *vmap)
        if moving_uv:
            data += struct.pack(">%dH" % len(umap), *umap)
        data += bytes((-len(data)) % 8)
        for k in range(frames):
            for p in points:
                data += struct.pack(">3h", *p[k])
            if moving_uv:
                for t in uvs:
                    data += struct.pack(">2h", *t[k])
            if changing:
                data += struct.pack(">%dH" % len(tracks), *(t[k] for t in tracks))
            if len(data) % 4:
                data += bytes(4 - len(data) % 4)
            data += b"".join(f[k] for f in faces)
            data += bytes((-len(data)) % 8)   # a frame on 8 bytes: the renderer DMAs it into an aligned buffer
        return dict(frames=frames, points=len(points), uvs=len(uvs) if moving_uv else 0, batches=len(tracks),
                    flags=1 if changing else 0, data=data)

    blob = bytearray()
    vertex_blob = bytearray()   # a file of its own: the N64 reads it from the ROM as it needs it
    vertex_places = {}          # equal meshes' (the tunnel's twins) once

    def align(n=8):
        while len(blob) % n:
            blob.append(0)

    meshes, batches, face_records = [], [], []
    mesh_number = {}
    twins = []      # (mesh, its twin with the windows' tunnel texture)
    skipped = 0
    anims = []      # the animated meshes' frames (world_clock.py): (mesh number, frames record)
    for source_mesh in sorted(used, key=used.get):
        faces = []
        anim_path = os.path.join(args.objects, "mesh_%d.anim" % source_mesh)
        anim = json.load(open(anim_path)) if not args.trace and os.path.exists(anim_path) else None
        for fi, fc in enumerate(load_mesh(os.path.join(args.objects, "mesh_%d.txt" % source_mesh))):
            if source_mesh == shadow:
                fc["h"] = (fc["h"][0] | 0x8000,) + fc["h"][1:]
            h = fc["h"]
            if h[0] & 0x4000 and h not in texture_files:
                skipped += 1
                continue
            pieces = cc.split_long(fc)
            if anim is not None:
                assert len(pieces) == 1, "an animated face split by its texture coordinates"
                pieces = [dict(fc, track=fi)]
            faces.extend(pieces)
        if not faces:
            continue
        variants = [faces]
        if args.tunnel and any(fc["h"] == WINDOW for fc in faces):
            variants.append([dict(fc, h=TUNNEL) if fc["h"] == WINDOW else fc for fc in faces])
        for variant, faces in enumerate(variants):
            extent = max(abs(c) for fc in faces for v in fc["v"] for c in v[:3])
            if anim is not None:   # every frame within the 16 bits
                extent = max(extent, max(abs(c) for fr in anim for f in fr for v in f[2] for c in v[:3]))
            shift = 0
            while extent * (1 << (shift + 1)) < 30000 and shift < 6:  # tiny3d matrices are 16.16
                shift += 1
            scale = 1 << shift
            decal = decals(faces)
            by_material = {}
            for fc, is_decal in zip(faces, decal):
                # each frame's material of an animated face (a texture or its lumas change): a batch keeps one a frame
                track = None if anim is None else tuple(frame_material(fr[fc["track"]][0], fc["h"]) for fr in anim)
                # one-sided (attribute bit 17 clear): culled from behind, as the arcade does (upstream geo.cpp check_culling)
                by_material.setdefault((is_decal, material(fc["h"]), 0 if fc["attr"] & 0x20000 else 1, track), []).append(fc)
            verts = []      # (x, y, z, u, v) in output units
            vsrc = []       # an animated mesh's: each vertex's (face, corner) and its frames' (x, y, z, u, v)
            fsrc = []       # an animated mesh's: each face record's source face
            mesh_batches, mesh_faces = [], []
                # glass last: drawn over what the mesh has drawn behind it
            for (is_decal, mi, one, track), flist in sorted(by_material.items(), key=lambda kv: (materials[kv[0][1]]["glass"], kv[0])):
                m = materials[mi]
                chunk = []

                def flush():
                    if not chunk:
                        return
                    if len(verts) % 2:
                        verts.append(verts[-1])
                        if anim is not None:
                            vsrc.append(vsrc[-1])
                    start, tris, face_first = len(verts), [], len(face_records) + len(mesh_faces)
                    for fc in chunk:
                        base = len(verts) - start
                        for c, (x, y, z, u, v) in enumerate(corners(m, fc["v"], scale)):
                            verts.append((x, y, z, u, v))
                            if anim is not None:
                                vsrc.append(tuple(corners(materials[track[k]], fr[fc["track"]][2], scale)[c]
                                                  for k, fr in enumerate(anim)))
                        n = len(fc["v"])
                        for k in range(1, n - 1):
                            tris.append((base, base + k, base + k + 1))
                        centre = np.mean([v[:3] for v in fc["v"]], axis=0)
                        if anim is not None:
                            fsrc.append(fc)
                        mesh_faces.append(struct.pack(">3b3hBBBBHB",
                                                      *(int(round(max(-1.0, min(1.0, c)) * 127)) for c in fc["n"]),
                                                      *(int(round(c * scale)) for c in centre), fc["diffuse"], fc["ambient"],
                                                      fc["spec_control"] if fc["mode"] & 1 else 0, fc["spec_scale"],
                                                      start + base, n))
                    mesh_batches.append((is_decal, mi, one, start, len(verts) - start, tris, face_first,
                                         len(face_records) + len(mesh_faces) - face_first, track))
                    chunk.clear()
                used_verts = 0
                for fc in flist:
                    if used_verts + len(fc["v"]) > MAX_BATCH_VERTICES:
                        flush(); used_verts = 0
                    chunk.append(fc); used_verts += len(fc["v"])
                flush()
            if len(verts) % 2:
                verts.append(verts[-1])
                if anim is not None:
                    vsrc.append(vsrc[-1])
            packed = b"".join(struct.pack(">6h4h", *a[:3], *b[:3], a[3], a[4], b[3], b[4]) for a, b in zip(verts[0::2], verts[1::2]))
            if packed not in vertex_places:
                vertex_places[packed] = len(vertex_blob)
                vertex_blob += packed + bytes(-len(packed) % 8)
            vert_off = vertex_places[packed]
            first_batch = len(batches)
            for is_decal, mi, one, start, nverts, tris, face_first, nfaces, _ in mesh_batches:
                tri_off = len(blob)
                for t in tris:
                    blob += bytes(t)
                assert mi < 0x4000
                batches.append(struct.pack(">HHHHIHH", mi | (0x8000 if is_decal else 0) | (0x4000 if one else 0), start, nverts, len(tris),
                                           tri_off, face_first, nfaces))
            if variant:
                twins.append((mesh_number[source_mesh], len(meshes)))
            else:
                mesh_number[source_mesh] = len(meshes)
            if anim is not None:
                anims.append((len(meshes), anim_record(vsrc, [b[8] for b in mesh_batches], len(anim),
                                                       [anim_faces(fc, anim) for fc in fsrc])))
            meshes.append(struct.pack(">HHHHIHH", first_batch, len(mesh_batches), len(face_records), len(mesh_faces),
                                      vert_off, len(verts), shift))
            face_records.extend(mesh_faces)

    mat_records = []
    texel_cache = {}
    colour_cache = {}   # equal colours (ramps and lumas) once: the animations' frames repeat them
    for m in materials:
        colours = m["ramps"] + (m["lumas"] if m["textured"] else b"")
        if colours not in colour_cache:
            align(8)
            colour_cache[colours] = len(blob)
            blob += colours
        ramp_off = colour_cache[colours]
        texel_off, w, hh, flags, shifts = 0, 0, 0, 0, 0
        if m["textured"]:
            # the reduction (log2 sx, sy): the renderer turns arcade texture offsets (the windows' reflection) into these
            shifts = (int(m["sx"]).bit_length() - 1) << 8 | (int(m["sy"]).bit_length() - 1)
            small = m["small"]
            w, hh = small.shape[1], small.shape[0]
            texels = bytes((int(small[y, x]) << 4) | int(small[y, x + 1]) for y in range(hh) for x in range(0, w, 2))
            if texels not in texel_cache:  # materials often share a texture, with other colours
                align(8)
                texel_cache[texels] = len(blob)
                blob += texels
            texel_off = texel_cache[texels]
            h0 = m["h"][0]
            flags = 1 | (2 if m["cutout"] else 0) | (4 if h0 & 0x40 else 0) | (8 if h0 & 0x80 else 0) \
                | (16 if h0 & 0x100 else 0) | (32 if h0 & 0x200 else 0)
        flags |= 64 if m["glass"] else 0
        mat_records.append(struct.pack(">HHHHII", w, hh, flags, shifts, ramp_off, texel_off))

    header_size = 24
    table_size = header_size + 16 * (len(materials) + len(meshes) + len(batches) + len(face_records))
    pad = (-table_size) % 16
    align(16)
    vertex_base = table_size + pad + len(blob)
    header = struct.pack(">4sIIIII", b"ACT3", len(materials), len(meshes), len(batches), len(face_records), vertex_base)
    table = header + b"".join(mat_records) + b"".join(meshes) + b"".join(batches) + b"".join(face_records)
    with open(args.output, "wb") as out:
        out.write(table + bytes(pad) + blob)
    with open(os.path.splitext(args.output)[0] + ".vtx", "wb") as out:
        out.write(vertex_blob)

    if not args.trace:
        # The catalogue's index: each instance's mesh number (0xffff: no faces).
        addresses = [int(p[1]) for p in cc.rows(os.path.join(args.objects, "instances.txt"))]
        with open(args.index_output, "wb") as out:
            out.write(struct.pack(">4sI", b"CAT2", len(catalog)))
            out.write(struct.pack(">%dI" % len(catalog), *addresses))
            out.write(struct.pack(">%dH" % len(catalog), *(mesh_number.get(m, 0xFFFF) for m in catalog)))
            out.write(struct.pack(">I", len(twins)) + b"".join(struct.pack(">HH", *t) for t in twins))
        # The animated meshes' frames, read from the ROM a frame at a time (OUT.anm, beside OUT.act).
        with open(os.path.splitext(args.output)[0] + ".anm", "wb") as out:
            at = 8 + 16 * len(anims)
            records, body = b"", b""
            for mesh, a in anims:
                body += bytes((-(at + len(body))) % 8)
                records += struct.pack(">6HI", mesh, a["frames"], a["points"], a["uvs"], a["batches"], a["flags"],
                                       at + len(body))
                body += a["data"]
            out.write(struct.pack(">4sI", b"ANM1", len(anims)) + records + body)
        if missing_frames:
            print("animated faces: %d frame headers without a texture (drawn with their first frame's)" % len(missing_frames))
        print("catalogue: %d instances, %d meshes, %d materials, %d batches, %d faces (skipped %d without a texture), %d KiB"
              % (len(catalog), len(meshes), len(materials), len(batches), len(face_records), skipped,
                 (len(table) + pad + len(blob)) // 1024))
        return
    # The frames.
    frames = [[(mesh_number[a], m, g) for a, m, g in objs if a in mesh_number] for objs in per_frame]
    # AFR3: the frames in order (read sequentially, from an LZ4-compressed asset: Makefile, mkasset), each
    # object's matrix quantised (rotation x 2^e as int16, translation in 1/64 units as int32), as a delta from
    # the same slot of the frame before when it holds the same mesh (the top bit of the mesh number says so).
    body = bytearray()
    previous = []
    max_objects = 0
    for objs in frames:
        max_objects = max(max_objects, len(objs))
        body += struct.pack(">H", len(objs))
        current = []
        for slot, (mesh, m, glass) in enumerate(objs):
            # The rotation's scale: 2^12 a unit, less for an object scaled large (Expert's backdrops).
            exp = 12
            while exp and max(abs(v) for v in m[:9]) * (1 << exp) > 32767:
                exp -= 1
            rot = [int(round(v * (1 << exp))) for v in m[:9]]
            if max(abs(v) for v in rot) > 32767:
                sys.exit("an object's matrix is out of AFR3's range: %r" % (m,))
            pos = [int(round(v * 64)) for v in m[9:12]]
            values = rot + pos
            if slot < len(previous) and previous[slot][0] == (mesh, exp):
                delta = [a - b for a, b in zip(values, previous[slot][1])]
                if max(abs(v) for v in delta[:9]) <= 32767:
                    body += struct.pack(">HBB9h3i", mesh | 0x8000, exp, glass, *delta)
                    current.append(((mesh, exp), values))
                    continue
            body += struct.pack(">HBB9h3i", mesh, exp, glass, *values)
            current.append(((mesh, exp), values))
        previous = current
    with open(args.frames_output, "wb") as out:
        out.write(struct.pack(">4sIII", b"AFR3", count, first, max_objects))
        out.write(body)
    per = [len(o) for o in per_frame]
    print("left out, as the cells have them: %s" % " ".join("%x" % a for a in duplicates))
    print("actors: %d meshes, %d materials, %d batches, %d faces (skipped %d without a texture), %d KiB; "
          "frames %d, objects per frame up to %d, %d KiB"
          % (len(meshes), len(materials), len(batches), len(face_records), skipped,
             (len(table) + pad + len(blob)) // 1024, count, max(per), (16 + len(body)) // 1024))


if __name__ == "__main__":
    main()
