#!/usr/bin/env python3
"""Course scenery for the N64 renderer, from upstream's cell export.

    convert_cells.py CELLS_DIR VIDEO_DIR CAMERA_PATH OUT.scn [--max-texels 4096] [--world SOURCES OBJECTS] [--race TRACE] [--order TOOL VIEWS]

CELLS_DIR: `m2segment ROM N --export-native-cells DIR --race-scenery-lights`;
VIDEO_DIR: `m2segment ROM N --dump-video DIR` (palram, lumaram, colorxlat).
--world SOURCES OBJECTS: upstream's `prepare_world_objects.py sources` and its
`m2segment --export-native-objects`: the course's static world objects (world_objects).
The scenery cell meshes share one world-to-view matrix: their coordinates are
world coordinates, and that matrix and the focus are the camera of frame N.

Colours, exactly as the arcade computes them (raster.cpp upstream): a texel
nibble n of a face at light level L has, per channel,
    gamma(colorxlat[channel(colour) << 8 + min(63, lumaram[(lumabase + 8n) * 4] * L / 256)])
with colour = palram[(h3 >> 6) + 0x1000], lumabase = (h1 & 0xff) << 7 and
gamma(v) = max(0, (v - 64) * 255 / 191); an untextured face has
gamma(colorxlat[channel << 8 + L / 4]). (Checked against every decoded image
of the export: 38,070 palette entries, all exact.) So each material is stored
as its colour ramps (64 levels per channel) and, if textured, the 16 lumaram
values of its nibbles; the N64 computes any palette at any light level.

Light (include/lighting.h upstream, the race light in world coordinates):
|n.L| * diffuse + ambient when n.L and n.p have the same sign (p: from the
camera to the face), else ambient. Model 2 normals often point away from the
side seen (the road's point down), so the side matters: for a static face it
is the side the cameras of CAMERA_PATH (tools/scene/camera_path.py) see it
from, nearer cameras counting more (a one-sided face's: the one side it has). Faces with a specular term (mode bit 0,
nonzero control), which depends on the view, get that term averaged over the
camera path's views and are drawn as static scenery (baked_specular): lighting
them every frame cost the N64 more time than the race.

Textures: CI4, the arcade's own 4-bit texels; above --max-texels (TMEM holds
4096 CI4 texels with a palette) reduced by halving the longer side, sampling.
Cutouts (header word 0 bits 13-14 both set): nibble 15 transparent. Faces
whose texture coordinates exceed tiny3d's s10.5 range are clipped into slabs.

Static faces of one material in one chunk form one batch: a solid face's
colour is in its vertices, exactly; a textured batch has the palette of its
brightest face's light, and each face's vertices carry its light over that
one, multiplied in by the RDP (exact for that face, close for the others,
mostly turned the same way): the N64 pays about 45 us of RSP time per batch.

Each cell is one chunk (CHUNKS: a grid of them per cell is possible), with
the bounding box of its faces: the N64 leaves out the chunks outside the
view. A chunk's textured faces go in texture sets (up to 7 textures sharing
TMEM's 2 KiB of texels, loaded together, each face's vertices naming its
tile in their alpha's top 3 bits: tiny3d's alpha-to-tile).

Output, big-endian (read by src/render/render.c): header ("SCNE", counts of
materials, batches and chunks, 1/scale), camera, the count of texture sets,
materials, batches, a 256-entry cell table (first chunk, chunks), the chunks
(first batch, batches, box min and max), the texture sets (32 bytes each:
count, then 7 x (material, top luma, its texture's size far away: small_axes)), each chunk's origin (3 int32, in the file's
units: its vertices are stored relative to it). A batch's kind: 0 static (1, once
the specular faces lit per frame, is no longer made), 2 static decal, 3 static texture set, 4 decal texture set (material field:
the set), 5 glass (the arcade's half-coverage faces: drawn last in their chunk, half blended, depth not written). A chunk's
batches drawn without the depth buffer come first, their flags' bit 1 set (--order: tools/scene/draw_order.c). After the
origins a byte a quad (padded to 16), in the vertices' order: a bit for each distance step it is drawn at in a race
(draw_order.c choose_steps), FAR_BIT, NEAR_BIT; a batch record's last but one halfword has those of all its quads. After those bytes (padded to 4) the length of what follows, and
the squares of the course where the camera is that have quads of their own left out or drawn without depth (zones: Beginner). A batch record's triangle field counts its quads: its vertices are
four per quad (tiny3d's unindexed quads, one command per vertex load); its last halfword is 1 for one-sided faces
(the arcade's attribute bit 17 clear: culled from behind, wound so that their normal faces the viewer).
Every output is ROM-derived: build/ only.
"""
import argparse
import re
import sys
import glob
import hashlib
import json
import itertools
import os
import shutil
import struct
import subprocess

import numpy as np

RACE_LIGHT = np.array([-0.45, -0.89, -0.45])
MAX_BATCH_VERTICES = 64
# Far detail where the cameras are not a race's (the attract, the pit stop, the free camera: a race's steps are draw_order.c's):
# a face smaller than FAR_SIZE (its longest edge, world units) is under about 2 N64 pixels beyond FAR_DISTANCE (the arcade's
# focus of about 280 at the N64's scale); a chunk whose nearest point is farther is drawn without them.
FAR_DISTANCE = 200.0
RACE_STEPS, FAR_BIT, NEAR_BIT = 15, 16, 32   # a quad's byte: render.c record_cell
SMALL_FROM = 80.0, 150.0   # draw_order.c's last two steps, where a texture may be loaded at half its size (smaller)
SMALL_LEAST = 1.5   # texels a pixel, at the step's nearest, from which it is halved along an axis
MAX_SCALE = 2   # the vertices' units at most: half an arcade unit (see unit_origin in main)
NEAR_GAP = 0.6   # scenery_decals: units between a face and the parallel one it lies on, at most
LEAST_GAP = 1e-4   # and at least: nearer, a corner is the other's own and rounding alone put it in front
TUNNEL_HALF, TUNNEL_REACH, TUNNEL_LIT = 14.0, 34.0, 13.0   # tunnel_light: its half width, a lamp's stretch, how far it lights
BOTH_SIDES_NEAR = 60.0   # a camera this near a two-sided face on its other side: a light for each side
PIXELS = 280.0 * 320.0 / 496.0   # of the N64's, that a unit is across at a distance of 1
FAR_SIZE = FAR_DISTANCE * 2.0 / PIXELS
CHUNKS = 1   # chunks per cell along x and z (1: per-batch RDP cost outweighs finer culling)
GAMMA = [int(max((i - 64) * 255 / 191, 0)) for i in range(256)]


def rows(path):
    for line in open(path):
        if line.startswith("#") or not line.strip():
            continue
        yield line.split()


def mesh_cells(cells):
    instance_mesh = [int(p[0]) for p in rows(os.path.join(cells, "instances.txt"))]
    out = {}
    for p in rows(os.path.join(cells, "cells.txt")):
        cell, first, count = map(int, p)
        for i in range(first, first + count):
            out[instance_mesh[i]] = cell
    return out


def mesh_faces(path, cell, mesh):
    faces, mode, cur = [], 0, None
    for p in rows(path):
        if p[0] == "mode":
            mode = int(p[1])
        elif p[0] == "face":
            cur = {"cell": cell, "mesh": mesh, "mode": mode, "attr": int(p[2]), "h": tuple(map(int, p[3:7])),
                   "n": np.array(list(map(float, p[7:10]))), "diffuse": int(p[10]), "ambient": int(p[11]),
                   "spec_control": int(p[12]), "spec_scale": int(p[13]), "v": []}
            faces.append(cur)
        elif p[0] == "v":
            cur["v"].append((float(p[1]), float(p[2]), float(p[3]), int(p[4]), int(p[5])))
    return faces


def load_faces(cells):
    cell_of = mesh_cells(cells)
    paths = sorted(glob.glob(os.path.join(cells, "mesh_*.txt")), key=lambda p: int(p.split("_")[-1][:-4]))
    meshes = [int(path.split("_")[-1][:-4]) for path in paths]
    return [fc for path, mesh in zip(paths, meshes) for fc in mesh_faces(path, cell_of[mesh], mesh)]


# The kinds of upstream's objects.txt (prepare_world_objects.py) baked into the scene: ALWAYS, BEARING.
# The rest (BOARD, TURN, CREW, SCREEN, RANK, SLOT, CLOCK, CONE; a SPIN-flagged ALWAYS) need the race's state.
BAKED_KINDS = (0, 2)   # the race chooses the others (tools/scene/world_actors.py); the props fall (upstream's props)
OBJECT_PLACED, OBJECT_SPIN = 0x200, 0x400


def world_objects(sources, scenery):
    """The faces of the course's world objects outside the scenery table (the actor table: upstream's
    prepare_world_objects.py sources), each in the cell its actor stands in.
    The glazing (BEARING: one of 64 models by the camera's bearing) is its variant 0: the others differ only in the
    panes' v, a texel more each, which the renderer adds (their faces marked "glaze"; render_frame_t.glazing)."""
    meshes = [int(p[0]) for p in rows(os.path.join(sources, "instances.txt"))]
    out = []
    for line in open(os.path.join(sources, "objects.txt")):
        if line.startswith("#"):
            continue
        fields = line.split(";")
        instance, cell, _, kind, variant, flags = map(int, fields[0].split())
        if kind not in BAKED_KINDS or flags & OBJECT_SPIN or (kind == 2 and variant > 1):
            continue
        mesh = meshes[instance]
        faces = mesh_faces(os.path.join(sources, "mesh_%d.txt" % mesh), cell, mesh)
        if kind == 2 and variant:
            for fc, moved in zip(out[-len(faces):], faces):
                fc["glaze"] = fc["v"] != moved["v"]
            continue
        if flags & OBJECT_PLACED:   # column-major 3x4: model to world
            m = np.array(list(map(float, fields[3].split())))
            rot, t = m[:9].reshape(3, 3).T, m[9:12]
            for fc in faces:
                # (rounded: the last digits are the machine's, and decide which side of a tie a face falls)
                fc["n"] = np.round(rot @ fc["n"], 9)
                fc["v"] = [tuple(np.round(rot @ np.array(q[:3]) + t, 6)) + q[3:] for q in fc["v"]]
        out += faces
    return out


def race_objects(sources):
    """Where the objects the race places itself stand (world_objects leaves them out): cell (-1: wherever one is) and polygon."""
    meshes = [int(p[0]) for p in rows(os.path.join(sources, "instances.txt"))]
    for line in open(os.path.join(sources, "objects.txt")):
        if line.startswith("#"):
            continue
        fields = line.split(";")
        instance, cell, _, kind, _, flags = map(int, fields[0].split())
        if kind in BAKED_KINDS and not flags & OBJECT_SPIN:
            continue
        m = np.array(list(map(float, fields[3].split()))) if flags & OBJECT_PLACED else np.array([1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0.0])
        for fc in mesh_faces(os.path.join(sources, "mesh_%d.txt" % meshes[instance]), cell, meshes[instance]):
            yield cell, [tuple(m[:9].reshape(3, 3).T @ np.array(q[:3]) + m[9:12]) for q in fc["v"]]
    clock = os.path.join(sources, "clock.json")   # the moving scenery (world_clock.py): its first frame, a placed one unturned
    for g in json.load(open(clock))["groups"] if os.path.exists(clock) else []:
        for fc in mesh_faces(os.path.join(sources, "mesh_%d.txt" % g["mesh"]), 0, g["mesh"]):
            yield -1, [tuple(np.array(q[:3]) + (g["position"] if g.get("placed") else 0)) for q in fc["v"]]


def clip_axis(poly, axis, lo, hi):
    """Sutherland-Hodgman on vertex attribute `axis` (3: u, 4: v)."""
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
    """Split a face whose texture coordinates span more than `limit` arcade
    units (8 a texel) into slabs that fit tiny3d's s10.5 range."""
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


def reduce(idx, max_texels):
    sx = sy = 1
    while idx.shape[0] * idx.shape[1] > max_texels:
        if idx.shape[1] >= idx.shape[0]:
            idx = idx[:, ::2]; sx *= 2
        else:
            idx = idx[::2, :]; sy *= 2
    return idx, sx, sy


class Tables:
    def __init__(self, video):
        self.palram = open(os.path.join(video, "palram.bin"), "rb").read()
        self.lumaram = open(os.path.join(video, "lumaram.bin"), "rb").read()
        self.cx = open(os.path.join(video, "colorxlat.bin"), "rb").read()

    def le16(self, b, i):
        return b[2 * i] | b[2 * i + 1] << 8

    def ramps(self, h):
        """64 levels of R, G, B for the face colour of header h."""
        color = self.le16(self.palram, ((h[3] >> 6) & 0x3ff) + 0x1000) & 0x7fff
        bases = ((color & 0x1f) << 8, 0x2000 + (((color >> 5) & 0x1f) << 8), 0x4000 + (((color >> 10) & 0x1f) << 8))
        return bytes(GAMMA[self.le16(self.cx, base + l) & 0xff] for base in bases for l in range(64))

    def nibble_lumas(self, h):
        lb = (h[1] & 0xff) << 7
        return bytes(self.lumaram[(lb + n * 8) * 4] for n in range(16))


def back_to_back(a, b):
    """A panel's two sides, each a one-sided face: only one is ever drawn, so neither is a decal on the other."""
    return not (a["attr"] | b["attr"]) & 0x20000 and float(np.dot(a["n"], b["n"])) < 0


def scenery_decals(faces, eyes=None):
    """Which faces lie on part of an earlier face of the same mesh, in its
    plane (painted lines, the start line's checks, signs' panels): the arcade
    sorts polygons, the N64 tests depth, so these flicker against the face
    (or the same size: the stands' cutout overlays and window frames)
    under them unless drawn after it in the RDP's decal depth mode
    (convert_actors.py does the same for the cars' liveries). Only faces in
    the same plane are compared, bucketed by rounded normal and distance."""
    import sys
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    from convert_actors import area2, clip_convex  # here: convert_actors imports this module
    planes, buckets = [], {}
    for idx, fc in enumerate(faces):
        v = np.array([p[:3] for p in fc["v"]])
        n = np.zeros(3)
        for i in range(1, len(v) - 1):
            n += np.cross(v[i] - v[0], v[i + 1] - v[0])
        length = np.linalg.norm(n)
        if length < 1e-9:
            planes.append(None)
            continue
        n = np.round(n / length, 9)      # (rounded, and d: planes at one distance keep the faces' order below)
        if n[np.argmax(np.abs(n))] < 0:
            n = -n                       # one orientation per plane
        d = round(float(n @ v[0]), 6)
        planes.append((n, d, v))
        key = (fc["mesh"],) + tuple(int(round(x * 50)) for x in n) + (int(round(d * 20)),)
        buckets.setdefault(key, []).append(idx)
    out = [False] * len(faces)
    bases = set()   # faces with an exact decal on them: not moved below
    for members in buckets.values():
        for jj, j in enumerate(members):
            nj, dj, vj = planes[j]
            e1 = vj[1] - vj[0]
            e1 = e1 / (np.linalg.norm(e1) or 1)
            e2 = np.cross(nj, e1)
            pj = [(float(p @ e1), float(p @ e2)) for p in vj]
            if area2(pj) < 0:
                pj = pj[::-1]
            for i in members[:jj]:
                if out[i] or back_to_back(faces[i], faces[j]):
                    continue             # a decal on a decal: both after the base
                ni, di, vi = planes[i]
                if abs(float(ni @ nj)) < 0.995 or abs(di - dj) > 0.05:
                    continue
                pi = [(float(p @ e1), float(p @ e2)) for p in vi]
                if area2(pi) < 0:
                    pi = pi[::-1]
                # A decal lies (almost) wholly on its base: terrain faces that
                # merely touch or overlap a little are not decals, and drawn in
                # decal mode they would vanish wherever nothing is under them.
                own = abs(area2(pj))
                inter = clip_convex(pj, pi)
                if own > 1e-6 and len(inter) >= 3 and area2(inter) > 0.9 * own and own <= abs(area2(pi)) * (1 + 1e-6):
                    out[j] = True
                    bases.add(i)
                    break
    # Nearly coplanar (with the camera path's EYES): a face up to NEAR_GAP in front of a parallel one, as the
    # cameras see them, and wholly on it (signs, panels): the arcade's sort keeps it on top, the N64's depth
    # buffer cannot at a distance (they flicker). It is moved onto the face behind, which nobody can see at that
    # size, and drawn as its decal. Not on the ground: seen at a grazing angle, decal depth loses the far end
    # of a road marking that its offset kept (Expert's skid marks).
    near = {}
    for idx, pl in enumerate(planes if eyes is not None else []):
        if pl is not None and not out[idx] and abs(pl[0][1]) < 0.7:
            near.setdefault((faces[idx]["mesh"],) + tuple(int(round(x * 20)) for x in pl[0]), []).append(idx)
    for members in near.values():
        members.sort(key=lambda k: planes[k][1])
        for jj, j in enumerate(members):
            for ii, i in enumerate(members[jj + 1:], jj + 1):
                if planes[i][1] - planes[j][1] > NEAR_GAP:
                    break
                if out[i] or out[j] or abs(float(planes[i][0] @ planes[j][0])) < 0.999 or back_to_back(faces[i], faces[j]):
                    continue
                nb, db, vb = planes[j]
                e1 = vb[1] - vb[0]
                e1 = e1 / (np.linalg.norm(e1) or 1)
                e2 = np.cross(nb, e1)
                pa = [[(float(p @ e1), float(p @ e2)) for p in planes[k][2]] for k in (j, i)]
                pa = [q if area2(q) > 0 else q[::-1] for q in pa]
                toward_eye = -seen_side(faces[j], eyes) * np.asarray(faces[j]["n"])
                small, big = (1, 0) if float(toward_eye @ nb) > 0 else (0, 1)   # i (larger d) or j in front
                inter = clip_convex(pa[small], pa[big])
                own = abs(area2(pa[small]))
                # wholly on it: decal depth draws nothing where its own base is not under it
                if own > 1e-6 and len(inter) >= 3 and area2(inter) > 0.999 * own:
                    k, base = (j, i)[small], (j, i)[big]
                    # only onto the next layer: with a face between them both would be decals on one plane,
                    # in no set order
                    between = [[(float(p @ e1), float(p @ e2)) for p in planes[m][2]] for m in members[jj + 1:ii]]
                    if any(len(clip_convex(pa[small], q if area2(q) > 0 else q[::-1])) >= 3 for q in between):
                        continue
                    if k in bases:   # its own decals stay on it: a chain keeps its middle face's gap
                        continue
                    n, d = planes[base][0], planes[base][1]
                    # every corner in front of the base, as the cameras see it, and near: faces that cross it
                    # or tilt away from it are not overlays
                    gaps = [(float(n @ np.array(p[:3])) - d) * np.sign(float(toward_eye @ n)) for p in faces[k]["v"]]
                    if min(gaps) < LEAST_GAP or max(gaps) > NEAR_GAP:
                        continue
                    bases.add(base)
                    faces[k]["v"] = [tuple(np.round(np.array(p[:3]) - (float(n @ np.array(p[:3])) - d) * n, 6)) + tuple(p[3:])
                                     for p in faces[k]["v"]]
                    out[k] = True
    return out


def camera_eyes(path, every=8):
    """Eye positions of a camera path, eye = -R^T t of each world-to-view
    matrix (column-major 3x4), and each view's depth axis in the world."""
    data = open(path, "rb").read()
    count = struct.unpack_from(">I", data, 4)[0]
    eyes, axes = [], []
    for i in range(0, count, every):
        m = struct.unpack_from(">12f", data, 12 + i * 92)
        r = np.array([[m[0], m[3], m[6]], [m[1], m[4], m[7]], [m[2], m[5], m[8]]])
        eyes.append(-r.T @ np.array(m[9:12]))
        axes.append(r[2])
    return np.array(eyes), np.array(axes)


def race_eyes(path, grid=4.0, height=3.0):
    """The cars' positions in a race (m2segment --trace-race: C rows, x y z as float32 hex), one per GRID-unit
    cell, raised to a chase camera's HEIGHT: the views a race has, all round the course, where the attract's
    camera path (camera_eyes) leaves parts out and its nearest views can lie below a raised road."""
    seen = set()
    pattern = re.compile(r" x=([0-9a-f]{8}) y=([0-9a-f]{8}) z=([0-9a-f]{8})")
    for line in open(path):
        if line.startswith("C "):
            m = pattern.search(line)
            if m:
                x, y, z = (struct.unpack(">f", bytes.fromhex(g))[0] for g in m.groups())
                seen.add((round(x / grid), round(y / grid), round(z / grid)))
    return np.array([(x * grid, y * grid + height, z * grid) for x, y, z in sorted(seen)]).reshape(-1, 3)


def baked_specular(fc, dotl, eyes, axes):
    """A face's specular term (lighting.h upstream: 2 (n.L)(n.Z) - L.Z, raised
    to the power its control gives, times its scale) averaged over the views
    of the camera path, nearer ones counting more: the N64 then draws the face
    as static scenery instead of lighting it every frame."""
    centre = np.mean([v[:3] for v in fc["v"]], axis=0)
    w = 1.0 / (np.sum((centre - eyes) ** 2, axis=1) + 1.0)
    s = np.maximum(0.0, 2.0 * dotl * (axes @ fc["n"]) - axes @ RACE_LIGHT)
    c = fc["spec_control"]
    if c >> 1:
        s = s * s
    if c >> 2:
        s = s * s
    if (c + 1) >> 3:
        s = s * s
    return float(np.sum(s * w) / np.sum(w)) * fc["spec_scale"]


def seen_side(fc, eyes):
    """+1 when the cameras see the face with n.p > 0, else -1. A one-sided face (attribute bit 17 clear) is only ever
    seen so: the cameras on its other side, behind what it is part of (a rail's far face), have no vote."""
    if not fc["attr"] & 0x20000:
        return 1
    centre = np.mean([v[:3] for v in fc["v"]], axis=0)
    d = centre - eyes
    dist = np.linalg.norm(d, axis=1) + 1.0
    votes = np.sum(np.sign(d @ fc["n"]) / dist ** 2)
    return 1 if votes > 0 else -1


def tunnel_light(faces, program, course):
    """The light inside the course's tunnel. The arcade lights the whole picture by where the player's car is: from the
    lamp of its stretch, or not at all between lamps (upstream include/tunnel_light.h; tables 232352, 232356, 23235a).
    Baked here: each face as the arcade shows it when the car is beside it."""
    data = open(program, "rb").read()
    u32 = lambda at: struct.unpack_from("<I", data, at - 0x200000)[0]
    count = data[0x232352 - 0x200000 + course]
    mask_at, lights_at = (u32(0x23235a + course * u32(0x232356) + 4 * i) for i in (3, 4))
    lamps = [np.array(struct.unpack_from("<3f", data, lights_at - 0x200000 + 12 * i)) for i in range(count) if u32(mask_at) >> i & 1]
    centres = np.array([np.mean([v[:3] for v in fc["v"]], axis=0) for fc in faces])
    best = np.full(len(faces), np.inf)
    for k, lamp in enumerate(lamps):
        a, b = lamps[max(k - 1, 0)], lamps[min(k + 1, len(lamps) - 1)]
        way = (b - a) * (1, 0, 1); way /= np.linalg.norm(way)
        off = centres - lamp
        along = off @ way
        across = np.abs(off[:, 0] * way[2] - off[:, 2] * way[0])
        inside = (across < TUNNEL_HALF) & (off[:, 1] < 2.0) & (off[:, 1] > -20.0) & (np.abs(along) < TUNNEL_REACH)
        height = -off[inside & (np.abs(along) < 8.0), 1].min()
        for i in np.nonzero(inside & (np.abs(along) < best))[0]:
            best[i] = abs(along[i])
            on = min(1.0, max(0.0, 0.5 + (TUNNEL_LIT - best[i]) / 10.0))   # on or off within about 10 units: its glide
            faces[i]["light"] = (way * along[i] - np.array([0, height, 0])) / np.hypot(along[i], height) * on
    print("tunnel: %d lamps, %d faces" % (len(lamps), np.isfinite(best).sum()))


def _key(v):
    return (round(v[0], 3), round(v[1], 3), round(v[2], 3))


def _area2(poly):
    p = np.array([v[:3] for v in poly])
    return float(np.linalg.norm(sum(np.cross(p[k] - p[0], p[k + 1] - p[0]) for k in range(1, len(p) - 1))))


# Limits a sum often lands on exactly stand a little beside it: the last digit of a sum differs between machines (and in
# the browser's Python), and every build is to make the same ROM.
UNIT, TIE = 1.001, 1e-6


def _uv_affine(poly, others, textured):
    """Whether `others`' texture coordinates lie on the affine map poly's first non-collinear triple defines
    (within an eighth of a texel: the arcade's unit)."""
    if not textured:
        return True
    p = np.array([v[:3] for v in poly]); uv = np.array([v[3:5] for v in poly], float)
    for k in range(2, len(p)):
        e1, e2 = p[1] - p[0], p[k] - p[0]
        if np.linalg.norm(np.cross(e1, e2)) > 1e-6:
            break
    else:
        return False
    basis = np.array([e1, e2]).T                      # 3x2
    duv = np.array([uv[1] - uv[0], uv[k] - uv[0]])    # 2x2 (rows: e1, e2)
    for v in others:
        coef, *_ = np.linalg.lstsq(basis, np.array(v[:3]) - p[0], rcond=None)
        want = uv[0] + coef @ duv
        if abs(want[0] - v[3]) > UNIT or abs(want[1] - v[4]) > UNIT:
            return False
    return True


def _convex_planar(poly, normal):
    """Convex and turning one way in the plane of `normal`; collinear points already dropped."""
    p = np.array([v[:3] for v in poly]); sign = 0
    for k in range(len(p)):
        c = float(np.cross(p[(k + 1) % len(p)] - p[k], p[(k + 2) % len(p)] - p[(k + 1) % len(p)]) @ normal)
        if abs(c) < 1e-9:
            return False
        if sign and (c > 0) != (sign > 0):
            return False
        sign = c
    return True


def _drop_collinear(poly):
    out = list(poly)
    changed = True
    while changed and len(out) > 3:
        changed = False
        for k in range(len(out)):
            a, b, c = (np.array(out[(k + j) % len(out)][:3]) for j in range(3))
            if np.linalg.norm(np.cross(b - a, c - b)) < 1e-6 * max(1.0, np.linalg.norm(c - a) ** 2):
                del out[(k + 1) % len(out)]
                changed = True
                break
    return out


def merge_faces(flist, textured, limit=512 * 8):
    """Lossless simplification of one batch's faces (one material, one light): zero-area and duplicate faces
    out, then neighbours merged while the result is one convex planar polygon of at most 4 vertices whose
    texture coordinates follow one affine map (so it draws exactly the same) and fit tiny3d's range."""
    seen, faces = set(), []
    for fc in flist:
        if _area2(fc["v"]) < 1e-6:
            continue
        # One-sided: back to back they are two faces, each culled from behind (the roadside trees' planes).
        facing = () if fc["attr"] & 0x20000 else tuple(np.round(fc["n"], 3) + 0.0)
        sig = (frozenset(_key(v) for v in fc["v"]), fc["luma"], facing)
        if sig in seen:
            continue
        seen.add(sig)
        faces.append(dict(fc))
    merged = True
    while merged:
        merged = False
        edges = {}
        for i, fc in enumerate(faces):
            n = len(fc["v"])
            for k in range(n):
                edges.setdefault((_key(fc["v"][k]), _key(fc["v"][(k + 1) % n])), []).append((i, k))
        gone = set()
        for i, fc in enumerate(faces):
            if i in gone:
                continue
            a = fc["v"]
            for k in range(len(a)):
                hits = [(j, m) for j, m in edges.get((_key(a[(k + 1) % len(a)]), _key(a[k])), []) if j != i and j not in gone]
                if len(hits) != 1:
                    continue
                j, m = hits[0]
                other = faces[j]
                if other["luma"] != fc["luma"] or float(np.dot(other["n"], fc["n"])) < 0.99999:
                    continue
                b = other["v"]
                if max(abs(float(np.dot(np.array(v[:3]) - np.array(a[0][:3]), fc["n"]))) for v in b) > 1e-3:
                    continue
                # A's vertices up to the shared edge's start, B's from after its end round to before its start.
                poly = [a[(k + 1 + t) % len(a)] for t in range(len(a))]           # starts at the edge's end
                poly += [b[(m + 2 + t) % len(b)] for t in range(len(b) - 2)]      # B's other vertices
                poly = _drop_collinear(poly)
                if len(poly) > 4 or not _convex_planar(poly, fc["n"]) or not _uv_affine(a, b, textured):
                    continue
                if textured and max(max(v[ax] for v in poly) - min(v[ax] for v in poly) for ax in (3, 4)) > limit:
                    continue
                faces[i] = dict(fc, v=poly)
                gone.add(j)
                merged = True
                break
        faces = [fc for i, fc in enumerate(faces) if i not in gone]
    return faces


CROP_LEAST = 0.08   # crop_cutout, of a face's area: less is not worth the change, or the second quad
CROP_STEPS = 32


def crop_cutout(fc, m, done={}):
    """A cutout face without the clear edges of its texture (the RDP takes as long over a clear pixel as over any other: a
    tree is 58% of its face): one quad, or two on top of each other with a shared edge. Of a parallelogram p + a e + b f,
    a and b from 0 to 1, new corners are put only where they are whole units of the file (MAX_SCALE), so that its plane
    and its texture stay as they were. Returns the faces."""
    v = [np.array(c, float) for c in fc["v"]]
    skew = np.abs(v[0] + v[2] - v[1] - v[3]) if len(v) == 4 else None
    if skew is None or skew[:3].max() > 1e-3 or skew[3:].max() > 1:
        return [fc]
    best = None
    for p, e, f in ((v[0], v[1] - v[0], v[3] - v[0]), (v[0], v[3] - v[0], v[1] - v[0])):   # the cut along e
        steps = []
        for d in (e, f):
            whole = np.round(d[:3] * MAX_SCALE).astype(int)
            n = int(np.gcd.reduce(np.abs(whole))) if np.abs(whole - d[:3] * MAX_SCALE).max() < 1e-3 else 1
            steps.append(next((k for k in range(min(n, CROP_STEPS), 0, -1) if n % k == 0), 1))
        key = (id(m), *(round(float(x), 1) for x in (*p[3:], *e[3:], *f[3:])), *steps)
        if key not in done:
            done[key] = crop_plan(m, p[3:], e[3:], f[3:], *steps)
        plan = done[key]
        if plan is None:
            return []
        if plan[0] > CROP_LEAST and (best is None or plan[0] > best[0]):
            best = plan + (p, e, f, *steps)
    if best is None:
        return [fc]
    _, cuts, ends, p, e, f, na, nb = best
    at = lambda k, b: tuple(p + k / na * e + b / nb * f)
    o = np.array([c[:3] for c in v])
    out = []
    for (b0, b1), (l0, r0), (l1, r1) in zip(zip(cuts, cuts[1:]), ends, ends[1:]):
        poly = _drop_collinear([at(l0, b0), at(na - r0, b0), at(na - r1, b1), at(l1, b1)])
        q = np.array([c[:3] for c in poly])
        same = np.cross(q[1] - q[0], q[2] - q[0]) @ np.cross(o[1] - o[0], o[2] - o[0]) > 0
        out.append(dict(fc, v=poly if same else poly[::-1]))
    return out


def crop_plan(m, uv, e, f, na, nb):
    """crop_cutout's cuts of a face with texture coordinates uv + a e + b f, corners at steps of 1 / na and 1 / nb:
    (the share of its area gone, the cuts' b, at each cut the steps taken off either end); None: nothing in it."""
    hh, w = m["small"].shape
    # The texels at 256 x 256 places, a clear one beside an opaque one taken for opaque (the filter reaches it).
    t = (np.arange(256) + 0.5) / 256
    uv = uv + t[:, None, None] * f + t[None, :, None] * e   # [b][a]
    opaque = np.zeros((256, 256), bool)
    for ds in (-1, 0, 1):
        for dt in (-1, 0, 1):
            at = []
            for k, (size, reduced, mirror, d) in enumerate(((w, m["sx"], 0x100, ds), (hh, m["sy"], 0x200, dt))):
                x = np.floor(uv[..., k] / 8 / reduced + d).astype(int) % (2 * size)
                at.append(np.where(x < size, x, 2 * size - 1 - x if m["h"][0] & mirror else x - size))
            opaque |= m["small"][at[1], at[0]] != 15
    used = np.flatnonzero(opaque.any(axis=1))
    if not len(used):
        return None
    b0, b1 = int(used[0]) * nb // 256, -(-(int(used[-1]) + 1) * nb // 256)
    clear = [np.where(opaque.any(axis=1), np.argmax(o, axis=1) / 256, 2.0) for o in (opaque, opaque[:, ::-1])]   # from either end
    a = np.arange(na + 1) / na

    def side(edge, lo, hi):
        """[steps off at lo][at hi]: the area that takes off, -inf where it cuts into the picture."""
        y = np.arange(lo * 256 // nb, -(-hi * 256 // nb))
        k = (np.clip([y * nb / 256, (y + 1) * nb / 256], lo, hi) - lo) / (hi - lo)   # a row's two edges
        line = a[:, None, None, None] * (1 - k) + a[None, :, None, None] * k
        fits = (line.max(axis=2) <= edge[y] + 1e-9).all(axis=2)
        return np.where(fits, (a[:, None] + a[None, :]) / 2 * (hi - lo) / nb, -np.inf)
    rest = 1 - (b1 - b0) / nb
    one = [np.unravel_index(np.argmax(c), c.shape) for c in (side(edge, b0, b1) for edge in clear)]
    best = (rest + sum(side(edge, b0, b1)[i] for edge, i in zip(clear, one)), (b0, b1),
            [tuple(int(i[k]) for i in one) for k in (0, 1)])
    for cut in range(b0 + 1, b1):
        got, nodes = rest - CROP_LEAST, []   # a second quad has to be worth it
        for edge in clear:
            upper, lower = side(edge, b0, cut), side(edge, cut, b1)
            mid = upper.max(axis=0) + lower.max(axis=1)
            k = int(np.argmax(mid))
            got += mid[k]
            nodes.append((int(np.argmax(upper[:, k])), k, int(np.argmax(lower[k]))))
        if got > best[0]:
            best = (got, (b0, cut, b1), list(zip(*nodes)))
    return best


def texel_density(fc, m):
    """A textured face's texels a unit of the world, along s and t."""
    v = np.array(fc["v"], float)
    v -= v[0]
    across = np.linalg.lstsq(v[:, :3], v[:, 3:] / 8 / (m["sx"], m["sy"]), rcond=None)[0]   # the least one: in the face's plane
    return np.linalg.norm(across, axis=0)


def smaller(m, axes):
    """A material's texels halved along s (axes 1), t (2) or both (3): each the index whose light is nearest the mean of the
    opaque ones it stands for; clear where most are."""
    small, step = m["small"], (2 if axes & 2 else 1, 2 if axes & 1 else 1)
    lumas = np.frombuffer(m["lumas"], np.uint8).astype(float)
    block = small.reshape(small.shape[0] // step[0], step[0], small.shape[1] // step[1], step[1]).swapaxes(1, 2)
    block = block.reshape(*block.shape[:2], -1)
    clear = block == 15 if m["cutout"] else np.zeros(block.shape, bool)
    mean = np.where(clear, 0, lumas[block]).sum(axis=2) / np.maximum(1, (~clear).sum(axis=2))
    index = np.abs(lumas[:15 if m["cutout"] else 16] - mean[..., None]).argmin(axis=2)
    return np.where(clear.sum(axis=2) * 2 > block.shape[2], 15, index).astype(np.uint8)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("cells")
    ap.add_argument("video")
    ap.add_argument("camera_path")
    ap.add_argument("output")
    ap.add_argument("--max-texels", type=int, default=4096)
    ap.add_argument("--race", help="m2segment --trace-race of a race on this course: its cars' positions as more "
                                    "views for the side a face is seen from (race_eyes)")
    ap.add_argument("--tunnel", nargs=2, metavar=("PROGRAM", "COURSE"), help="the program ROM and the course slot whose "
                    "tunnel lamps it holds (tunnel_light)")
    ap.add_argument("--world", nargs=2, metavar=("SOURCES", "OBJECTS"),
                    help="prepare_world_objects.py sources and m2segment --export-native-objects: add the world "
                         "objects outside the scenery table (world_objects)")
    ap.add_argument("--order", nargs=2, metavar=("TOOL", "VIEWS"), help="tools/scene/draw_order.c built, and the cameras of "
                    "races on this course: find the faces drawn without the depth buffer")
    ap.add_argument("--strict-order", action="store_true", help="draw_order.c's strict weights (Beginner)")
    args = ap.parse_args()
    cells = args.cells
    tables = Tables(args.video)

    inst = next(rows(os.path.join(cells, "instances.txt")))
    f = list(map(float, inst[4:]))
    matrix, focus, center = f[0:12], f[12:14], (f[21], f[22])

    texture_files = {}   # header -> (path without extension, width, height)
    for d in [cells] + ([args.world[1]] if args.world else []):
        for p in rows(os.path.join(d, "materials", "materials.txt")):
            texture_files.setdefault(tuple(map(int, p[4:8])), (os.path.join(d, "materials", p[0][:-4]), int(p[2]), int(p[3])))

    faces = load_faces(cells)
    if args.world:
        faces += world_objects(args.world[0], faces)
    faces = [piece for fc in faces for piece in split_long(fc)]
    if args.tunnel:
        tunnel_light(faces, args.tunnel[0], int(args.tunnel[1]))
    eyes, axes = camera_eyes(args.camera_path)
    side_eyes = np.vstack([eyes, race_eyes(args.race)]) if args.race else eyes   # for seen_side

    materials, material_index = [], {}

    def material(h, glaze=False):
        key = (h, glaze) if h[0] & 0x4000 else (0,) + h[1:]
        if key in material_index:
            return material_index[key]
        m = {"h": h, "glaze": glaze, "textured": bool(h[0] & 0x4000), "ramps": tables.ramps(h)}
        if m["textured"]:
            name, w, hh = texture_files[h]
            idx = m2t_indices(name + ".m2t", w, hh)
            small, sx, sy = reduce(idx, args.max_texels)
            m.update(small=small, sx=sx, sy=sy, lumas=tables.nibble_lumas(h), cutout=((h[0] >> 13) & 3) == 3)
        material_index[key] = len(materials)
        materials.append(m)
        return material_index[key]

    # Chunks: each cell's faces in a CHUNKS x CHUNKS grid over its extent in x
    # and z (by face centre), each chunk with its bounding box, so the renderer
    # can leave out what is outside the view.
    cell_box = {}
    for fc in faces:
        v = np.array([p[:3] for p in fc["v"]])
        lo, hi = cell_box.get(fc["cell"], (v.min(axis=0), v.max(axis=0)))
        cell_box[fc["cell"]] = (np.minimum(lo, v.min(axis=0)), np.maximum(hi, v.max(axis=0)))
    for fc in faces:
        lo, hi = cell_box[fc["cell"]]
        centre = np.mean([p[:3] for p in fc["v"]], axis=0)
        ix, iz = (int(min(CHUNKS - 1, max(0, (centre[a] - lo[a]) * CHUNKS / max(hi[a] - lo[a], 1e-6) + TIE))) for a in (0, 2))
        fc["unit"] = fc["cell"] * CHUNKS * CHUNKS + iz * CHUNKS + ix

    for fc, is_decal in zip(faces, scenery_decals(faces, side_eyes)):
        fc["decal"] = is_decal

    # A face drawn from both sides has one light here, its side's (seen_side). Where the attract's camera passes close on
    # the other (Beginner's rail, from behind it) and the light there is another, two one-sided faces take its place.
    both = 0
    for fc in list(faces):
        lit = min(abs(float(fc["n"] @ RACE_LIGHT)) * fc["diffuse"], 255 - fc["ambient"])   # full bright: both sides alike
        if not fc["attr"] & 0x20000 or fc["h"][0] & 0x8000 or lit < 8:
            continue
        d = np.mean([p[:3] for p in fc["v"]], axis=0) - eyes
        if np.any((np.sign(d @ fc["n"]) == -seen_side(fc, side_eyes)) & (np.linalg.norm(d, axis=1) < BOTH_SIDES_NEAR)):
            fc["attr"] &= ~0x20000
            faces.append(dict(fc, n=-np.asarray(fc["n"])))
            both += 1
    print("both sides lit: %d faces" % both)

    batches = {}
    skipped = 0
    for fc in faces:
        h = fc["h"]
        if (h[0] & 0xC000) == 0xC000 or (h[0] & 0x4000 and h not in texture_files):
            skipped += 1      # textured half-coverage panels (none in the three courses): later
            continue
        glass = bool(h[0] & 0x8000)   # the arcade's screen-door half coverage: the stands' windows
        mi = material(h, fc.get("glaze", False))
        dotl = float(fc["n"] @ fc.get("light", RACE_LIGHT))
        side = seen_side(fc, side_eyes)
        base = (abs(dotl) if dotl * side >= 0 else 0.0) * fc["diffuse"] + fc["ambient"]
        if (fc["mode"] & 1) and fc["spec_control"] and fc["spec_scale"]:
            base += baked_specular(fc, dotl, eyes, axes)
        fc["luma"] = int(max(0, min(255, base + TIE)))
        # One-sided (attribute bit 17 clear): the arcade culls it from behind (upstream geo.cpp check_culling), by
        # its normal; wound here so that the N64's winding test agrees (src/render/render.c BATCH_ONE_SIDED).
        one = 0 if fc["attr"] & 0x20000 else 1
        if one:
            q = np.array([v[:3] for v in fc["v"]])
            if np.cross(q - q[0], np.roll(q, -1, axis=0) - q[0]).sum(axis=0) @ fc["n"] < 0:
                fc["v"] = fc["v"][::-1]
        batches.setdefault((fc["unit"], 5 if glass else 2 if fc["decal"] else 0, mi, one), []).append(fc)

    # Lossless simplification per batch (merge_faces): same material, kind and light.
    before = sum(len(fl) for fl in batches.values())
    tris_before = sum(len(fc["v"]) - 2 for fl in batches.values() for fc in fl)
    for key in list(batches):
        batches[key] = merge_faces(batches[key], materials[key[2]]["textured"])
    print("merged: faces %d -> %d, triangles %d -> %d" % (before, sum(len(fl) for fl in batches.values()), tris_before,
          sum(len(fc["v"]) - 2 for fl in batches.values() for fc in fl)))
    # Not the decals: their depth is their base's, to the pixel.
    whole = sum(len(fl) for fl in batches.values())
    for key, flist in batches.items():
        if key[1] == 0 and materials[key[2]]["textured"] and materials[key[2]]["cutout"]:
            batches[key] = [piece for fc in flist for piece in crop_cutout(fc, materials[key[2]])]
    print("cutouts cropped: faces %d -> %d" % (whole, sum(len(fl) for fl in batches.values())))
    faces = [fc for fl in batches.values() for fc in fl]
    for fc in faces:
        p = np.array([v[:3] for v in fc["v"]])
        fc["size"] = max(float(np.linalg.norm(p[(k + 1) % len(p)] - p[k])) for k in range(len(p)))

    # Each chunk's vertices are stored relative to its own origin (the centre of its box, in the file's
    # units): the N64's RSP transforms 16-bit positions through 16.16 fixed-point matrices, whose rounding
    # grows with the positions' size and moved with the camera (polygons wobbling); small positions and a
    # camera-relative matrix per chunk (src/render/render.c) keep it under a pixel. The vertices' scale is that
    # rounding's other factor: each chunk's matrix error is multiplied by its positions in scaled units, and differs
    # from chunk to chunk, so at 64 a vertex two chunks share landed apart in each (cracks along chunk borders: the
    # road's seams, checked in ares at Beginner's first turn). MAX_SCALE 2 (half a unit) closes them; 1 coarsens
    # the shapes visibly.
    unit_extent = {}
    for fc in faces:
        v = np.array([p[:3] for p in fc["v"]])
        lo, hi = unit_extent.get(fc["unit"], (v.min(axis=0), v.max(axis=0)))
        unit_extent[fc["unit"]] = (np.minimum(lo, v.min(axis=0)), np.maximum(hi, v.max(axis=0)))
    extent = max(float(np.abs(hi - lo).max()) / 2 + 1.0 for lo, hi in unit_extent.values())
    scale = 1
    while extent * scale * 2 < 30000 and scale < MAX_SCALE:
        scale *= 2
    unit_origin = {u: tuple(int(round(float(c) * scale)) for c in (lo + hi) / 2)
                   for u, (lo, hi) in unit_extent.items()}

    if not args.order:
        write(args, materials, batches, faces, texture_files, unit_origin, scale, matrix, focus, center, skipped)
        split(args.output)
        return
    # Which faces need the depth buffer, and the others' order (draw_order.c, on the file made without: --order).
    tool, views = args.order
    others = args.output + ".others"
    with open(others, "wb") as out:
        for cell, p in race_objects(args.world[0]) if args.world else []:
            for k in range(0, len(p) - 2, 2):   # as emit's quads: v0 v1 v3 v2
                q = [p[0], p[k + 1], p[min(k + 3, len(p) - 1)], p[k + 2]]
                out.write(struct.pack("=13f", cell, *(x for v in q for x in v[:3])))
    quads = write(args, materials, batches, faces, texture_files, unit_origin, scale, matrix, focus, center, skipped)
    find_order(tool, args.output, views, others, args.output + ".order", ["strict"] * args.strict_order)
    chunks = len(unit_extent)
    with open(args.output + ".order", "rb") as f:
        ahead = np.fromfile(f, np.float32, chunks)
        places, steps = np.fromfile(f, np.uint16, len(quads)), np.fromfile(f, np.uint8, len(quads))
        squares = np.fromfile(f, np.dtype([("by", np.int32), ("where", np.float32, 10), ("quads", np.uint8, len(quads))]))
        for n, (fc, quad) in enumerate(quads):
            fc.setdefault("squares", {})[quad] = n
        for square in squares:      # its box is kept from a quad's first corner on
            fc, quad = quads[square["by"]]
            square["where"][:6] += np.array([fc["v"][quad[0]][:3]] * 2, np.float32).reshape(6)
        for (fc, quad), place, step in zip(quads, places, steps, strict=True):
            fc.setdefault("place", {})[quad] = int(place)
            fc.setdefault("steps", {})[quad] = int(step)
    write(args, materials, batches, faces, texture_files, unit_origin, scale, matrix, focus, center, skipped, ahead, squares)
    for name in (others, args.output + ".order"):
        os.remove(name)
    split(args.output)


def find_order(tool, scene, views, others, out, more):
    """draw_order.c's answer: minutes on every core, so it is kept (orders/ beside the tool, by what it was asked: the scene's hash,
    then the rest's) and found there while the scenery stays as it was. The page of builder/ carries these files."""
    kept = None
    if os.path.isfile(tool):
        name = lambda files, n: hashlib.sha256(b"".join(open(f, "rb").read() for f in files)).hexdigest()[:n]
        kept = os.path.join(os.path.dirname(tool), "orders", "%s-%s-%s.order" % (
            os.path.splitext(os.path.basename(scene))[0], name([scene], 16), name([tool, views, others], 8)))
        if os.path.exists(kept):
            shutil.copyfile(kept, out)
            os.utime(kept)       # (the newest of a course is the one in use)
            return
    subprocess.run([tool, scene, views, others, out, *more], check=True)
    if kept:
        os.makedirs(os.path.dirname(kept), exist_ok=True)
        shutil.copyfile(out, kept + ".new")
        os.replace(kept + ".new", kept)


WITH_DEPTH = 32768   # a quad's "place" (draw_order.c), from here on: drawn with the depth buffer; under it, without, in that order in its chunk
GROUP = 8            # quads: render.c's


def quads_of(fc):
    """A face as quads of four consecutive vertices, drawn by tiny3d in one command per vertex load
    (t3d_quad_draw_unindexed: triangles 0,1,2 and 3,2,1): a quad face as v0 v1 v3 v2, a triangle as v0 v1 v2 v2, a larger
    polygon (clipped) as its fan from v0 two triangles a quad: vk vk+1 v0 vk+2 is (vk, vk+1, v0) and (vk+2, v0, vk+1),
    both turning as the polygon does; a last odd one alone."""
    n = len(fc["v"])
    if n == 4:
        return [(0, 1, 3, 2)]
    return [(k, k + 1, 0, k + 2) for k in range(1, n - 2, 2)] + ([(0, n - 2, n - 1, n - 1)] if n % 2 else [])


def split(path):
    """The finished file in two: what the game loads whole (packed: Makefile), and in PATH's .vtx the vertices, which it
    reads from the ROM a cell at a time: a quad's 64 bytes as 44, its four corners' points, their texels, and once the
    colour they share (render.c, quads_spread)."""
    with open(path, "rb") as f:
        data = f.read()
    materials, batches, units = struct.unpack(">3I", data[4:16])
    sets, = struct.unpack(">I", data[84:88])
    quads = sum(struct.unpack(">H", data[88 + 16 * (materials + b) + 6:][:2])[0] for b in range(batches))
    table = 88 + 16 * (materials + batches) + 4 * 256 + 32 * (units + sets) + 12 * units + quads
    table += -table % 4
    table += 4 + struct.unpack(">I", data[table:table + 4])[0]   # (zones)
    first, = struct.unpack(">I", data[88 + 16 * materials + 8:][:4])
    at = table + -table % 16 + first
    with open(os.path.splitext(path)[0] + ".vtx", "wb") as f:
        quad = np.frombuffer(data[at:], np.uint8).reshape(-1, 64)
        colour = quad[:, [16, 17, 18, 19, 20, 21, 22, 23, 48, 49, 50, 51, 52, 53, 54, 55]].reshape(-1, 4, 4)
        assert (colour == colour[:, :1]).all() and not quad[:, [6, 7, 14, 15, 38, 39, 46, 47]].any()
        f.write(np.concatenate([quad[:, a:b] for a, b in ((0, 6), (8, 14), (32, 38), (40, 46), (24, 32), (56, 64), (16, 20))],
                               axis=1).tobytes())
    with open(path, "wb") as f:
        f.write(data[:at])


def zones(squares, quads, counts):
    """draw_order.c's squares of the course, for render.c (zone_find): the length of it all (a u32), then of each its length (a
    u32), where the camera must be (lo, hi), the way it must look and the least cosine to that (10 floats), and of every group of
    quads that is not drawn as elsewhere three bytes: how many groups on from the last such one, the quads left out, those drawn without
    depth (a bit each). Padded to 4 with groups that change nothing."""
    out = b""
    who = np.array([fc["squares"][quad] for fc, quad in quads]) if len(squares) else None
    for square in squares:
        does, groups, first = square["quads"][who], [], 0
        for n in counts:
            for k in range(first, first + n, GROUP):
                these = does[k:min(k + GROUP, first + n)]
                groups.append([sum((int(d) >> bit & 1) << i for i, d in enumerate(these)) for bit in (0, 1)])
            first += n
        entries, last = b"", 0
        for g, (left, free) in enumerate(groups):
            if left or free:
                while g - last > 255:
                    entries += bytes((255, 0, 0)); last += 255
                entries += bytes((g - last, left, free)); last = g
        while len(entries) % 4:
            entries += bytes(3)
        out += struct.pack(">I10f", len(entries), *square["where"]) + entries
    return struct.pack(">I", len(out)) + out


def write(args, materials, batches, faces, texture_files, unit_origin, scale, matrix, focus, center, skipped, ahead=None, squares=()):
    """The scene file; returns each of its quads: its face, its vertices. ahead: per chunk, squares: of the course (draw_order.c)."""
    quad_faces = []
    out_batches = []
    texture_sets = []     # per set: [(material, top luma)], its tile = the member's index

    def steps_of(fc, quad):
        return NEAR_BIT | (FAR_BIT if fc["size"] >= FAR_SIZE else 0) | fc.get("steps", {}).get(quad, RACE_STEPS)

    def emit(cell, kind, mi, light, faces_of, one):
        """faces_of: (face, material, top, tile, quad) in drawing order; batches of
        up to MAX_BATCH_VERTICES vertices (quads of 4)."""
        chunk_v = []
        steps = []

        def flush():
            if chunk_v:
                out_batches.append((cell, kind, mi, light, list(chunk_v), bytes(steps), one))
            chunk_v.clear()
            steps.clear()
        for fc, fmi, top, tile, quad in faces_of:
            m = materials[fmi]
            if len(chunk_v) + 4 > MAX_BATCH_VERTICES:
                flush()
            us = [v[3] / 8.0 for v in fc["v"]]; vs = [v[4] / 8.0 for v in fc["v"]]
            if m["textured"]:
                w, hh = m["small"].shape[1], m["small"].shape[0]
                us = [u / m["sx"] for u in us]; vs = [v / m["sy"] for v in vs]
                pu, pv = (n * (2 if m["h"][0] & bit else 1) for n, bit in ((w, 0x100), (hh, 0x200)))   # mirrored: two
                du = np.floor(min(us) / pu) * pu; dv = np.floor(min(vs) / pv) * pv
                us = [u - du for u in us]; vs = [v - dv for v in vs]
            # A static face's colour in its vertices: a solid face's own, exactly;
            # a textured face's light over its material's brightest (the
            # palette's), and in alpha's top 3 bits its tile in the set.
            if m["textured"]:
                g = int(round(fc["luma"] * 255 / top))
                rgba = g << 24 | g << 16 | g << 8 | (tile << 5 | 0x1F)
            else:
                l = fc["luma"] >> 2
                r = m["ramps"]
                rgba = r[l] << 24 | r[64 + l] << 16 | r[128 + l] << 8 | (0x80 if kind == 5 else 0xFF)
            ox, oy, oz = unit_origin[cell]
            points = [(int(round(x * scale)) - ox, int(round(y * scale)) - oy, int(round(z * scale)) - oz,
                       int(round(u * 32)), int(round(v * 32)), rgba)
                      for (x, y, z, _, _), u, v in zip(fc["v"], us, vs)]
            quad_faces.append((fc, quad))
            chunk_v.extend(points[i] for i in quad)
            steps.append(steps_of(fc, quad))
        flush()

    def tmem_bytes(m):
        w, hh = m["small"].shape[1], m["small"].shape[0]
        return ((w // 2 + 7) & ~7) * hh

    texels_of = lambda m, small: bytes((int(a) << 4) | int(b) for row in small for a, b in zip(row[0::2], row[1::2]))
    halves = {}   # texels -> the ways they are halved (smaller's axes)

    def small_axes(m, members):
        """Material m's texture at the last two steps, in a set of those members (which share it, if they have the same):
        2 bits each, smaller's axes. Along one axis alone only the trees: the others' would take more memory than they save."""
        hh, w = m["small"].shape
        out, texels = 0, m["small"].tobytes()
        for k, near in enumerate(SMALL_FROM):
            seen = [(fc, materials[mi]) for mi, flist in members if materials[mi]["small"].tobytes() == texels
                    for fc in flist if any(steps_of(fc, q) >> k + 2 & 1 for q in quads_of(fc))]
            if not seen:
                continue
            s, t = np.min([texel_density(*fc_m) for fc_m in seen], axis=0) * near / PIXELS >= SMALL_LEAST
            axes = int(s and w > 16) | int(t and hh > 4) << 1
            if axes == 3 or axes and m["cutout"]:
                halves.setdefault(texels_of(m, m["small"]), set()).add(axes)
                out |= axes << 2 * k
        return out

    # Per chunk and kind (static, decal): solid materials first, each its own
    # batches; then the textured ones in texture sets: up to 7 textures
    # sharing TMEM's 2 KiB of texels, loaded together, each its own tile and
    # palette, drawn as one run of batches whose vertices choose the tile
    # (tiny3d's alpha-to-tile). A chunk then loads TMEM once a set instead of
    # once a material: every load stalls the RDP's pipeline.
    groups = {}
    for key, flist in batches.items():
        groups.setdefault((key[0], key[1], key[3]), []).append((key[2], flist))
    units = []   # of all chunks: emit's arguments
    for (cell, kind, one) in sorted(groups):
        members = groups[(cell, kind, one)]
        solid = sorted((mi, fl) for mi, fl in members if not materials[mi]["textured"])
        textured = sorted(((mi, fl) for mi, fl in members if materials[mi]["textured"]),
                          key=lambda e: (texture_files[materials[e[0]]["h"]][0], e[0]))
        for mi, flist in solid:
            units.append((cell, kind, mi, (1, 0.0, 0.0, 0.0, 0, 0, 0, 0, 0.0, 0.0, 0.0),
                 [(fc, mi, 1, 0, q) for fc in flist for q in quads_of(fc)], one))
        sets, cur, used, texels_in = [], [], 0, {}
        for mi, flist in textured:
            m = materials[mi]
            texels = m["small"].tobytes()
            need = 0 if texels in texels_in else tmem_bytes(m)
            if cur and (len(cur) == 7 or used + need > 2048):
                sets.append(cur); cur, used, texels_in = [], 0, {}
                need = tmem_bytes(m)
            cur.append((mi, flist))
            used += need
            texels_in[texels] = True
        if cur:
            sets.append(cur)
        for st in sets:
            si = len(texture_sets)
            entries, faces_of = [], []
            for tile, (mi, flist) in enumerate(st):
                top = max(1, max(fc["luma"] for fc in flist))
                entries.append((mi, top, small_axes(materials[mi], st)))
                faces_of += [(fc, mi, top, tile, q) for fc in flist for q in quads_of(fc)]
            texture_sets.append(entries)
            units.append((cell, 3 if kind == 0 else 4, si, (0, 0.0, 0.0, 0.0, 0, 0, 0, 0, 0.0, 0.0, 0.0), faces_of, one))
    # Each chunk's faces without the depth buffer in their order, then the others.
    place = lambda e: e[0].get("place", {}).get(e[4], WITH_DEPTH)
    for cell in sorted({u[0] for u in units}):
        mine = [u for u in units if u[0] == cell]
        free = sorted((place(e), k, i) for k, u in enumerate(mine) for i, e in enumerate(u[4]) if place(e) < WITH_DEPTH)
        for k, run in itertools.groupby(free, key=lambda f: f[1]):
            u = mine[k]
            emit(*u[:4], [u[4][i] for _, _, i in run], u[5] | 2)
        for u in mine:
            emit(*u[:4], sorted((e for e in u[4] if place(e) >= WITH_DEPTH), key=place), u[5])   # like by like: fewer vertex loads

    blob = bytearray()

    def align(n=8):
        while len(blob) % n:
            blob.append(0)
    mat_records = []
    texel_cache = {}
    for m in materials:
        align(8)
        ramp_off = len(blob)
        blob += m["ramps"]
        texel_off, w, hh, flags = 0, 0, 0, 0
        if m["textured"]:
            blob += m["lumas"]
            small = m["small"]
            w, hh = small.shape[1], small.shape[0]
            texels = texels_of(m, small)
            if texels not in texel_cache:  # materials often share a texture, with other colours
                align(8)
                texel_cache[texels] = len(blob)
                blob += texels
                for axes in sorted(halves.get(texels, ())):   # render.c mat_smaller finds them
                    blob += texels_of(m, smaller(m, axes))
                    assert len(blob) % 8 == 0
            texel_off = texel_cache[texels]
            h0 = m["h"][0]
            flags = 1 | (2 if m["cutout"] else 0) | (4 if h0 & 0x40 else 0) | (8 if h0 & 0x80 else 0) \
                | (16 if h0 & 0x100 else 0) | (32 if h0 & 0x200 else 0) | (512 if m["glaze"] else 0) \
                | sum(512 << axes for axes in halves.get(texels, ()))
        halved = (m["sx"].bit_length() - 1, m["sy"].bit_length() - 1) if m["textured"] else (0, 0)
        mat_records.append(struct.pack(">HHHBBII", w, hh, flags, *halved, ramp_off, texel_off))
    batch_records = []
    all_steps = b""
    first_vertex = len(blob) + -len(blob) % 16
    for cell, kind, mi, light, verts, steps, one in out_batches:
        align(16)
        vert_off = len(blob)
        assert vert_off == first_vertex + 64 * len(all_steps)   # render.c finds a quad's steps by its vertices' place
        all_steps += steps
        if len(verts) % 2:
            verts = verts + [verts[-1]]
        for a, b in zip(verts[0::2], verts[1::2]):
            blob += struct.pack(">hhhHhhhHII", a[0], a[1], a[2], 0, b[0], b[1], b[2], 0, a[5], b[5])
            blob += struct.pack(">hhhh", a[3], a[4], b[3], b[4])
        batch_records.append(struct.pack(">BBHHHIHH", kind, light[0], mi, len(verts), len(steps), vert_off,
                                         int(np.bitwise_or.reduce(np.frombuffer(steps, np.uint8))), one))
    # Chunks in unit order; per chunk its batches and the box of their faces.
    units = sorted({b[0] for b in out_batches})
    unit_box = {}
    for key, flist in batches.items():
        v = np.array([p[:3] for fc in flist for p in fc["v"]])
        lo, hi = unit_box.get(key[0], (v.min(axis=0), v.max(axis=0)))
        unit_box[key[0]] = (np.minimum(lo, v.min(axis=0)), np.maximum(hi, v.max(axis=0)))
    chunk_table = bytearray()
    cell_table = bytearray()
    for cell in range(256):
        mine = [u for u in units if u // (CHUNKS * CHUNKS) == cell]
        cell_table += struct.pack(">HH", units.index(mine[0]) if mine else 0, len(mine))
    for n, u in enumerate(units):
        idx = [i for i, b in enumerate(out_batches) if b[0] == u]
        assert idx == list(range(idx[0], idx[0] + len(idx)))
        lo, hi = unit_box[u]
        chunk_table += struct.pack(">HH7f", idx[0], len(idx), *lo, *hi, 0 if ahead is None else ahead[n])
    header = struct.pack(">4sIIIf", b"SCNE", len(materials), len(out_batches), len(units), 1.0 / scale)
    origin_table = b"".join(struct.pack(">3i", *unit_origin[u]) for u in units)
    camera = struct.pack(">12f2f2f", *matrix, *focus, *center)
    set_table = bytearray()
    for entries in texture_sets:
        set_table += struct.pack(">BBH", len(entries), 0, 0)
        for mi, top, axes in entries + [(0, 0, 0)] * (7 - len(entries)):
            set_table += struct.pack(">HBB", mi, min(255, top), axes)
    table = header + camera + struct.pack(">I", len(texture_sets)) + b"".join(mat_records) + \
        b"".join(batch_records) + bytes(cell_table) + bytes(chunk_table) + bytes(set_table) + origin_table + all_steps
    table += bytes(-len(table) % 4)
    table += zones(squares, quad_faces, [len(b[5]) for b in out_batches])
    pad = (-len(table)) % 16
    with open(args.output, "wb") as out:
        out.write(table + bytes(pad) + blob)
    print("faces %d (skipped %d), materials %d, batches %d, texture sets %d, vertices %d, triangles %d, "
          "scale %d, %d KiB"
          % (len(faces), skipped, len(materials), len(out_batches), len(texture_sets),
             sum(len(b[4]) for b in out_batches),
             2 * len(all_steps), scale, (len(table) + pad + len(blob)) // 1024))
    return quad_faces


if __name__ == "__main__":
    main()
