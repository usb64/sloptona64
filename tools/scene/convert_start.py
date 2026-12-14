#!/usr/bin/env python3
"""The standing start's signal on Advanced and Expert (docs/performance-plan.md row 18).

The arcade draws it in view space, like a 3D part of the HUD: a bar of lamps turned to show blue, cyan or
green, and under it a number panel (3, 2, 1, GO), the same five ROM models on both courses. This takes them
from an arcade trace of the countdown (m2segment ROM N --inputs RACE --trace-objects TRACE FIRST LAST
--trace-objects-models MODELS).

    convert_start.py merge RACECARS MODELS TRACE OUT_DIR
        RACECARS (m2segment --export-native-race-cars) copied to OUT_DIR with the five models' meshes and
        textures appended, an instance each: convert_actors.py --catalog OUT_DIR puts them in cars.act and
        cars.cat, where the race finds them by address.
    convert_start.py table TRACE RACE_TRACE OUT.sig
        Every frame's draws of the five models, by race tick (the frame minus the frame of the race trace's
        tick 0: the N64's race ticks are the arcade's). Big-endian: "SIG1", first tick (u16), frames (u16),
        the five addresses (u32); per frame the count (u8), per draw the model (u8) and its object-to-view
        matrix (12 float32, column-major), at the arcade's focus SIGNAL_FOCUS.

Every output is ROM-derived: build/ only.
"""
import os
import re
import shutil
import struct
import sys

SIGNAL = (0x924b5f, 0x924a8c, 0x9249b9, 0x9248e6, 0x924813)   # bar, panels 3, 2, 1, GO
SIGNAL_FOCUS = 280.0


def rows(path):
    for line in open(path):
        if line.strip() and not line.startswith("#"):
            yield line.split()


def draws(trace):
    """(frame, model, matrix, mesh) of every draw of the signal's models."""
    for p in rows(trace):
        if p[0] == "O" and int(p[2], 16) in SIGNAL:
            if float(p[16]) != SIGNAL_FOCUS:
                sys.exit("signal model %s drawn at focus %s" % (p[2], p[16]))
            yield int(p[1]), SIGNAL.index(int(p[2], 16)), [float(v) for v in p[4:16]], int(p[-1])


def merge(racecars, models, trace, out):
    mesh_of = {}
    for _, model, _, mesh in draws(trace):
        mesh_of.setdefault(model, mesh)
    if sorted(mesh_of) != list(range(len(SIGNAL))):
        sys.exit("the trace lacks signal models: %s" % sorted(mesh_of))
    shutil.rmtree(out, ignore_errors=True)
    shutil.copytree(racecars, out)
    first_mesh = 1 + max(int(n[5:-4]) for n in os.listdir(out) if re.fullmatch(r"mesh_\d+\.txt", n))
    material_rows = list(rows(os.path.join(models, "materials", "materials.txt")))
    with open(os.path.join(out, "materials", "materials.txt"), "a") as mats:
        for p in material_rows:   # every texture under a new name: the export's own names clash
            name = "signal_" + p[0]
            for ext in (".tga", ".m2t"):
                src = os.path.join(models, "materials", p[0][:-4] + ext)
                if os.path.exists(src):
                    shutil.copy(src, os.path.join(out, "materials", name[:-4] + ext))
            mats.write(" ".join([name] + p[1:]) + "\n")
    with open(os.path.join(out, "instances.txt"), "a") as inst:
        for model in range(len(SIGNAL)):
            shutil.copy(os.path.join(models, "mesh_%d.txt" % mesh_of[model]),
                        os.path.join(out, "mesh_%d.txt" % (first_mesh + model)))
            inst.write("%d %d\n" % (first_mesh + model, SIGNAL[model]))
    print("signal: %d meshes after the %d of %s" % (len(SIGNAL), first_mesh, racecars))
    manual_crash_bodies(out, first_mesh + len(SIGNAL))


# The manual car's damaged bodies crash_model[1][d] (player_parts.h), absent from the race-car export: the
# automatic ones crash_model[0][d] with the manual body's texture words, face by face (the same 325 faces in the
# same order: render/scene/practice.c draws car-damage.dnb's automatic variants in the manual body's face order).
CRASH_BODIES = [(0x8e9f30, 0x8f8040), (0x8df664, 0x8ed774), (0x8de853, 0x8ec963), (0x8e1286, 0x8ef396),
                (0x8dda42, 0x8ebb52), (0x8e2ea8, 0x8f0fb8), (0x8e4aca, 0x8f2bda), (0x8e830e, 0x8f641e),
                (0x8dcc31, 0x8ead41), (0x8e3cb9, 0x8f1dc9), (0x8e2097, 0x8f01a7), (0x8e74fd, 0x8f560d),
                (0x8e0475, 0x8ee585), (0x8e66ec, 0x8f47fc), (0x8e58db, 0x8f39eb), (0x8e911f, 0x8f722f)]
AUTO_BODY, MANUAL_BODY = 0x95ff9d, 0x960dae


def manual_crash_bodies(out, first_mesh):
    mesh = {int(p[1]): int(p[0]) for p in rows(os.path.join(out, "instances.txt"))}
    def lines(address):
        with open(os.path.join(out, "mesh_%d.txt" % mesh[address])) as f:
            return f.read().splitlines()
    def faces(text):
        return [l.split() for l in text if l.startswith("face ")]
    auto, manual = faces(lines(AUTO_BODY)), faces(lines(MANUAL_BODY))
    assert len(auto) == len(manual)
    with open(os.path.join(out, "instances.txt"), "a") as inst:
        for i, (crash, manual_crash) in enumerate(CRASH_BODIES):
            text, k = lines(crash), 0
            for j, l in enumerate(text):
                if l.startswith("face "):
                    p = l.split()
                    assert p[3:7] == auto[k][3:7], "crash body %x face %d: not the clean body's texture" % (crash, k)
                    text[j] = " ".join(p[:3] + manual[k][3:7] + p[7:])
                    k += 1
            assert k == len(manual)
            with open(os.path.join(out, "mesh_%d.txt" % (first_mesh + i)), "w") as f:
                f.write("\n".join(text) + "\n")
            inst.write("%d %d\n" % (first_mesh + i, manual_crash))
    print("manual crash bodies: %d meshes after the %d" % (len(CRASH_BODIES), first_mesh))


def table(trace, race_trace, out):
    tick0 = next(int(re.search(r" frame=(\d+)", " ".join(p)).group(1)) for p in rows(race_trace)
                 if p[0] == "T" and p[1] == "n=0")
    by_tick = {}
    for frame, model, matrix, _ in draws(trace):
        by_tick.setdefault(frame - tick0, []).append((model, matrix))
    first, last = min(by_tick), max(by_tick)
    assert first >= 0 and all(len(d) < 256 for d in by_tick.values())
    body = bytearray(struct.pack(">4sHH5I", b"SIG1", first, last - first + 1, *SIGNAL))
    for tick in range(first, last + 1):
        objs = by_tick.get(tick, [])
        body += struct.pack(">B", len(objs))
        for model, m in objs:
            body += struct.pack(">B12f", model, *m)
    with open(out, "wb") as f:
        f.write(body)
    print("signal: ticks %d..%d (race tick 0 = frame %d), %d draws, %d bytes"
          % (first, last, tick0, sum(len(d) for d in by_tick.values()), len(body)))


if __name__ == "__main__":
    if len(sys.argv) == 6 and sys.argv[1] == "merge":
        merge(*sys.argv[2:])
    elif len(sys.argv) == 5 and sys.argv[1] == "table":
        table(*sys.argv[2:])
    else:
        sys.exit(__doc__)
