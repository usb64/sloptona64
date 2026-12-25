#!/usr/bin/env python3
"""The scripts and texts the steps use, as {path in the repository: bytes}: what the page carries and run_native.py runs.

None holds anything of the arcade's (the inputs are recorded button presses). convert_packs.py takes the structs' layouts
from pack_layouts.json, made here with the N64's compiler, where the repository's asks the compiler each time.
"""
import json
import pathlib
import runpy

import recipe

REPO = pathlib.Path(__file__).resolve().parent.parent
USED = {"nm_drive_params_t", "nm_contact_quad_t", "nm_road_profile_t", "nm_road_map_t", "nm_road_awards_t", "nm_road_grid_t",
        "nm_road_start_t", "nm_path_row_t", "nm_scenery_probe_t", "nm_scenery_cell_t", "nm_scenery_range_t"}


INDEX = '''"""builder_index.py OUT BASE PART...: the lines of the PARTs, by piece, after BASE's music (BASE none: them alone)."""
import sys
out, base, *parts = sys.argv[1:]
lines = [] if base == "none" else open(base).read().splitlines()
added = [line for p in parts for line in open(p).read().splitlines()]
music = sorted((line for line in added if line[0] == "M"), key=lambda line: line.split("\\t")[1])
last = max([i for i, line in enumerate(lines) if line[0] == "M"], default=-1)
open(out, "w").write("\\n".join(lines[:last + 1] + music + [line for line in added if line[0] != "M"] + lines[last + 1:]) + "\\n")
'''


def files():
    up = REPO / "build/builder/up"
    dn = "platform/dreamcast-native"
    out = {}
    for pattern in ("tools/*.py", "tools/scene/*.py", "tools/native/*.py", "game/art/cat.png"):
        for p in REPO.glob(pattern):
            out[str(p.relative_to(REPO))] = p.read_bytes()
    for pattern in (f"{dn}/tools/*.py", f"{dn}/recipes/*.txt", f"{dn}/recipes/inputs/*.txt", f"{dn}/recipes/*.py",
                    f"{dn}/include/audio/music_map.h", "scripts/inputs/*.txt"):
        for p in up.glob(pattern):
            out[f"{recipe.UP}/{p.relative_to(up)}"] = p.read_bytes()
    name = "tools/native/convert_packs.py"
    text = out[name].decode()
    layouts = runpy.run_path(str(REPO / name))["struct_layouts"]()
    out["tools/native/pack_layouts.json"] = json.dumps({k: v for k, v in layouts.items() if k in USED}).encode()
    def edit(name, *pairs):
        text = out[name].decode()
        for old, new in pairs:
            assert text.count(old) == 1, (name, old)
            text = text.replace(old, new)
        out[name] = text.encode()

    edit(name, ("from elftools.elf.elffile import ELFFile\n", "import json\n"),
         ("layouts = struct_layouts()", 'layouts = json.load(open(os.path.join(HERE, "pack_layouts.json")))'))
    # The tile memory's dumps hold a000 to a00f alone (patch_up.py).
    edit("tools/scene/camera_path.py", ("tiles, 0xa004)", "tiles, 0x4)"), ("tiles, 0xa00c)", "tiles, 0xc)"))
    # The sound in parts, several at a time: PART (tracks, or "effects") and the file for its lines of index.txt.
    head = 'HERE = os.path.dirname(os.path.abspath(__file__))\n'
    parts = 'PART, LINES = sys.argv.pop(-2), sys.argv.pop()\nos.makedirs(os.path.dirname(LINES), exist_ok=True)\n'
    edit("tools/soundtest_assets.py", (head, head + ("if __name__ == '__main__':\n    " + parts.strip().replace("\n", "\n    ") + "\n")),
         ('    rows = list(csv.DictReader(open(os.path.join(music_in, "music.tsv")), delimiter="\\t"))\n    rows.sort(key=lambda r: int(r["track"]))\n',
          '    rows = [] if PART == "effects" else [{"track": t, "loops": "01"[t in ("3", "4", "5", "6")]} for t in PART.split(",")]\n'),
         ("in used_effects():", 'in used_effects() if PART == "effects" else []:'),
         ('    for d in ("music", "sfx"):   # what an older', '    for d in ():   # what an older'),
         ('open(os.path.join(out, "index.txt"), "w")', 'open(LINES, "w")'))
    edit("tools/saturn_assets.py", ("import numpy as np\n", "import numpy as np\n\n" + parts),
         ("in sorted(TRACKS.items(), key=lambda x: x[1]):", 'in sorted(TRACKS.items(), key=lambda x: x[1]):\n        if str(track) not in PART.split(","):\n            continue'),
         ('    last = max(i for', '    with open(LINES, "w") as f:\n        f.write("".join(line + "\\n" for line in added))\n    return\n    last = max(i for'))
    # The same numbers from stretches of a track: whole ones as floating point take a gigabyte.
    edit("tools/saturn_assets.py", ("def level(", """def read_mono(path):
    with wave.open(path) as w:
        return np.frombuffer(w.readframes(w.getnframes()), "<i2").reshape(-1, 2).mean(1), w.getframerate()


def level("""),
         ("    e = (x ** 2).mean(1)\n", "    e = np.concatenate([(x[i:i + 32] ** 2).mean(1) for i in range(0, len(x), 32)])\n"),
         ('data, rate = read_wav(os.path.join(disc, "s%02d.wav" % source))\n        mono = data.mean(1)', 'mono, rate = read_mono(os.path.join(disc, "s%02d.wav" % source))'),
         ("theirs, their_rate = read_wav(", "theirs, their_rate = read_mono("), ("level(theirs.mean(1), their_rate)", "level(theirs, their_rate)"),
         ("np.max(np.abs(mono))", "max(mono.max(), -mono.min())"),
         ('            w.writeframes(np.round(mono * gain).astype("<i2").tobytes())\n', """            for at in range(0, len(mono), 1 << 20):
                w.writeframesraw(np.round(mono[at:at + (1 << 20)] * gain).astype("<i2").tobytes())
"""))
    # A quarter of the memory, the same numbers: a browser gives a program four gigabytes at most.
    edit("tools/music_loops.py", ('dtype="<i2").reshape(-1, 2).astype(np.float64)\n    return data / 32768.0, rate', 'dtype="<i2").reshape(-1, 2)\n    return data, rate'),
         ("    mono = data.mean(1)\n", "    mono = data.mean(1) / 32768.0\n"),
         ("write(args.output, data * gain, rate)", "write(args.output, data / 32768.0 * gain, rate)"),
         ("    out = data[:start + lag].copy()\n", ""),
         ("    out[start + lag - c:start + lag] = out[start + lag - c:start + lag] * fade_out + data[start - c:start] * fade_in\n    write(args.output, out * gain, rate)\n",
          """    seam = data[start + lag - c:start + lag] / 32768.0 * fade_out + data[start - c:start] / 32768.0 * fade_in
    with wave.open(args.output, "wb") as w:         # write(), a stretch at a time
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(rate)
        for at in list(range(0, start + lag - c, 1 << 19)) + [None]:
            part = seam if at is None else data[at:min(at + (1 << 19), start + lag - c)] / 32768.0
            w.writeframesraw(np.clip(np.round(soft_limit(part * gain, 1.0) * 32767.0), -32768, 32767).astype("<i2").tobytes())
"""),
         ("% (start, len(out), lag / rate", "% (start, start + lag, lag / rate"),
         ("    frames = np.lib.stride_tricks.sliding_window_view(mono, fft)[::hop] * win\n    mag = np.abs(np.fft.rfft(frames, axis=1))\n", ""),
         ("    b = np.log1p(np.stack([mag[:, a:z].sum(1) for a, z in zip(edges[:-1], edges[1:])], 1))\n",
          """    b = []
    for at in range(0, (len(mono) - fft) // hop + 1, 256):
        n = min(256, (len(mono) - fft) // hop + 1 - at)
        part = mono[(at + np.arange(n))[:, None] * hop + np.arange(fft)] * win
        mag = np.abs(np.fft.rfft(part, axis=1))
        b.append(np.log1p(np.stack([mag[:, a:z].sum(1) for a, z in zip(edges[:-1], edges[1:])], 1)))
    b = np.concatenate(b)
"""))
    # The race songs' loops and repeats, found beforehand (loops.py): only what is kept of a song is played and read.
    known = 'KNOWN = json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "loops.json")))\n'
    out["tools/loops.json"] = (REPO / "builder/data/loops.json").read_bytes()
    edit("tools/music_loops.py", ("import argparse\nimport sys\n", "import argparse\nimport json\nimport os\nimport sys\n"),
         ("import numpy as np\n", "import numpy as np\n\n" + known),
         ("    found = find_loop(data, rate)\n", """    k = KNOWN[os.path.basename(args.input)[:3]]
    found = (k["start"], k["lag"], 1.0)
    if rate != k["rate"]:
        sys.exit("another rate")
"""))
    edit("tools/music_repeats.py", ("import re\n", "import json\nimport re\n"), ("RATE, UNIT = 32000, 32", known + "RATE, UNIT = 32000, 32"),
         ('    render = raw(os.path.join(romdata, "music", name + ".wav"), work)\n', ""),
         ("removed = repeats(x, render, loop_len, first)", 'removed = [tuple(r) for r in KNOWN[name]["removed"]]'),
         ("""    n = min(len(x), len(again))
    s = smooth(np.einsum("ij,ij->i", spectra(x[:n]), spectra(again[:n])), SECOND)
    print("  as played against the whole song: %.3f, its worst second %.3f at %.1f s; %d samples longer"
          % (s.mean(), s.min(), np.argmin(s) / FPS, len(again) - len(x)))
""", ""),
         ('    write(os.path.join(work, name + "-played.wav"), again)\n    write(os.path.join(work, name + "-whole.wav"), x)\n', ""))
    out["tools/fill_program.py"] = (REPO / "builder/web/fill_program.py").read_bytes()
    out["tools/native/arcade_tables.py"] = (REPO / "tools/native/arcade_tables.py").read_bytes()
    for a, b in (("program.elf", "sloptona64.elf"), ("program.sym", "sloptona64.elf.sym"), ("program.fns", "sloptona64.elf.fns"), ("tables.json", "tables.json")):
        out[f"{recipe.PROGRAM}/{b}"] = (REPO / "build/builder/program" / a).read_bytes()
    for v in pathlib.Path("/opt/libdragon/mips64-elf/include").glob("*.version"):
        out[f"{recipe.PROGRAM}/{v.name}"] = v.read_bytes()
    out["tools/builder_index.py"] = INDEX.encode()
    out["tools/show.py"] = (REPO / "builder/web/show.py").read_bytes()
    return out
