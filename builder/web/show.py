#!/usr/bin/env python3
"""The show's car, road and trees out of the visitor's own ROMs, for app.js to draw while the build runs.

    show.py RACECARS CELLS VIDEO OUT

RACECARS, CELLS, VIDEO: the build's own exports (recipe.py steps racecars, cells0, video0). OUT: a length (4 bytes, little-endian),
that much JSON, then the bytes it points into: textures as RGBA, vertices as floats (x y z, u v in textures, red green blue, and the
face's place in its mesh, which decides between faces in one plane). Nothing of it goes into the ROM.
"""
import json
import os
import struct
import sys

import numpy as np

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "scene"))
import convert_cells as cc

# The automatic car's (upstream's player_parts.h). Its windows are a model of their own: the opponents', as in the game (player_parts, race.c).
BODY, GLASS, SHELL, WHEELS = 0x95ff9d, 0x1c8, 0x961bbf, (0x8d7b13, 0x8d7c9a)
SKY = (0x4409, 0, 0x1b98, 0x4680)                                # what the windows wear: clouds, gliding by as the car drives
BARS, NO_BARS = (0x6411, 0, 0x1810, 0xb00), (0x6411, 0x10000, 0x1810, 0xb00)   # the windows' frame; the front one without its bars, as in the game (convert_actors.py)
LIGHT = np.array([-0.45, -0.89, -0.45])


def main():
    cars, cells, video, out = sys.argv[1:5]
    tables = cc.Tables(video)
    blob, textures, made = bytearray(), [], {}

    def put(data):
        blob.extend(bytes(-len(blob) % 4))
        at = len(blob)
        blob.extend(data)
        return at

    def files(folder):
        found = {}
        for p in cc.rows(os.path.join(folder, "materials", "materials.txt")):
            found.setdefault(tuple(map(int, p[4:8])), (os.path.join(folder, "materials", p[0][:-4]), int(p[2]), int(p[3])))
        if BARS in found:
            found[NO_BARS] = found[BARS]
        return found

    def texture(h, where):
        if h not in made:
            name, w, hh = where[h]
            idx = cc.m2t_indices(name + ".m2t", w, hh)
            if h == NO_BARS:
                for y in (32, 61, 90):
                    idx[y:y + 6] = 3
                    idx[y:y + 6, 5:59] = 15
            ramp = np.frombuffer(tables.ramps(h), np.uint8).reshape(3, 64)
            level = np.minimum(np.frombuffer(tables.nibble_lumas(h), np.uint8)[idx], 63)
            clear = (h[0] >> 13) & 3 == 3
            rgba = np.dstack([ramp[k][level] for k in range(3)] + [np.where(clear & (idx == 15), 0, 255)]).astype(np.uint8)
            made[h] = len(textures)
            textures.append(dict(w=w, h=hh, at=put(rgba.tobytes()), mirror=[bool(h[0] & 0x100), bool(h[0] & 0x200)], clear=clear))
        return made[h]

    def lit(fc, light):
        return max(0.0, min(255.0, abs(float(fc["n"] @ light)) * fc["diffuse"] + fc["ambient"]))

    def mesh(faces, where):
        """The faces' triangles, a list a texture (-1: none)."""
        lists = {}
        for order, fc in enumerate(faces):
            h, luma = fc["h"], lit(fc, LIGHT)
            textured = bool(h[0] & 0x4000)
            if textured and h not in where:
                continue
            if textured:
                t = texture(h, where)
                w, hh = textures[t]["w"] * 8, textures[t]["h"] * 8
                rgb = (luma / 255,) * 3
            else:
                t, w, hh = -1, 1, 1
                r, l = tables.ramps(h), int(luma) >> 2
                rgb = (r[l] / 255, r[64 + l] / 255, r[128 + l] / 255)
            corners = [(*v[:3], v[3] / w, v[4] / hh, *rgb, order) for v in fc["v"]]
            for k in range(1, len(corners) - 1):
                lists.setdefault(t, []).extend((corners[0], corners[k], corners[k + 1]))
        return [dict(texture=t, at=put(np.array(v, "<f4").tobytes()), count=len(v)) for t, v in lists.items()]

    # The car.
    where = files(cars)
    number = {int(p[1]): int(p[0]) for p in cc.rows(os.path.join(cars, "instances.txt"))}

    def model(address):
        faces = cc.mesh_faces(os.path.join(cars, "mesh_%d.txt" % number[address]), 0, 0)
        return [dict(fc, h=NO_BARS) if fc["h"] == BARS and fc["n"][2] < 0 else fc for fc in faces]
    show = dict(body=mesh(model(BODY) + model(GLASS) + model(SHELL), where), wheels=[mesh(model(w), where) for w in WHEELS], sky=made[SKY])

    # Beginner's road and trees: the largest textures the road and what stands beside it wear.
    where = files(cells)
    faces = cc.load_faces(cells)
    area, trees = {}, {}
    for fc in faces:
        h = fc["h"]
        if not h[0] & 0x4000 or h not in where:
            continue
        v = np.array([p[:3] for p in fc["v"]])
        if (h[0] >> 13) & 3 == 3:
            size = np.ptp(v, axis=0)
            r, g, b = tables.ramps(h)[63::64]
            if size[1] >= 20 and len(v) == 4 and g >= b and where[h][1:] == (256, 128):
                trees.setdefault(where[h][0], (h, fc, size))
        elif abs(fc["n"][1]) > 0.9 and where[h][1:] == (256, 256):
            area[h] = area.get(h, 0) + cc._area2(fc["v"])
    show["road"] = texture(max(area, key=area.get), where)
    show["trees"] = []
    seen = set()
    for name, (h, fc, size) in sorted(trees.items()):
        pixels = open(name + ".m2t", "rb").read()
        if pixels in seen:
            continue
        seen.add(pixels)
        w, hh = where[h][1] * 8, where[h][2] * 8
        low = min(v[1] for v in fc["v"])
        # Flat, facing the viewer; one that the course builds of two halves whole again. Its picture lies on its side.
        across, tall = float(np.hypot(size[0], size[2])), float(size[1])
        if max(v[4] for v in fc["v"]) - min(v[4] for v in fc["v"]) <= hh / 2:
            across *= 2
        foot, tip = (float(np.mean([v[3] for v in fc["v"] if (v[1] - low < tall / 2) == at_foot])) / w for at_foot in (True, False))
        show["trees"].append(dict(texture=texture(h, where), quad=[(-across / 2, 0, foot, 0), (across / 2, 0, foot, 1), (across / 2, tall, tip, 1), (-across / 2, tall, tip, 0)]))
    show["textures"] = textures
    head = json.dumps(show).encode()
    head += b" " * (-len(head) % 4)
    os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
    with open(out, "wb") as f:
        f.write(struct.pack("<I", len(head)) + head + blob)
    print("show: %d textures, %d trees, %d KiB" % (len(textures), len(show["trees"]), (len(head) + len(blob)) // 1024))


if __name__ == "__main__":
    main()
