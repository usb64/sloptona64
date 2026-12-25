#!/usr/bin/env python3
"""audit.py BUILDER.html: does the page hold anything of the arcade's ROMs or the Saturn's disc, or anything private?

Every run of 24 bytes or more that the page's files share with the ROM set's images (as they are, and with their 16- or 32-bit
words' bytes swapped), with the converted game folders or with the disc is listed, but for runs of few different bytes.
"""
import base64
import glob
import gzip
import json
import pathlib
import re
import sys

import numpy as np

REPO = pathlib.Path(__file__).resolve().parent.parent.parent
html = pathlib.Path(sys.argv[1]).read_text()
kit = gzip.decompress(base64.b64decode(re.search(r'id="kit">([^<]*)<', html)[1]))
index = json.loads((REPO / "build/builder/kit.json").read_text())
assert len(kit) == sum(s for _, s in index.values())
page = html.replace(re.search(r'id="kit">([^<]*)<', html)[1], "").encode()

bad = 0
for word in (rb"[\w.]+@(?:gmail|outlook|yahoo|hotmail)", rb"/home/user", rb"/root/", rb"(?i)api[_-]?key", rb"session_0\w+", rb"https?://[^\s\"'<>\\)]+"):
    hits = sorted({m[0] for data in (kit, page) for m in re.finditer(word, data)})
    print(word.decode(), len(hits), [h.decode("latin1")[:70] for h in hits[:12]] if len(hits) < 40 else "(Python's own, looked over)")

raw = np.frombuffer(kit + b"\0" * 8, np.uint8)
kit8 = [raw[s:s + (len(kit) - s) // 8 * 8].view("<u8") for s in range(8)]


def words(data):
    data = data[:len(data) // 8 * 8]
    yield "", data
    yield " (16-bit words swapped)", data.reshape(-1, 2)[:, ::-1].reshape(-1)
    yield " (32-bit words swapped)", data.reshape(-1, 4)[:, ::-1].reshape(-1)


def dull(b):
    """Few different bytes, printable text (listed elsewhere) or a count: 1, 2, 3, ..."""
    steps = [{(x - y) & (1 << 8 * w) - 1 for y, x in zip(n, n[1:])} for w, e in ((1, "little"), (2, "little"), (2, "big"), (4, "big"), (4, "little"))
             for n in [[int.from_bytes(b[i:i + w], e) for i in range(0, 16, w)]]]
    return len(set(b)) < 9 or any(len(s) == 1 for s in steps) or all(48 <= c < 58 for c in b)


SOURCES = {"ROM set": sorted(glob.glob(str(REPO / "extern/daytona-arcade-recomp/build/rom_cache/daytona93/*.bin"))),
           "converted": [p for p in glob.glob(str(REPO / "build/game/filesystem/**/*"), recursive=True) + glob.glob(str(REPO / "build/saturn/filesystem/**/*"), recursive=True) if pathlib.Path(p).is_file()]}
name_of = sorted((a, a + s, n) for n, (a, s) in index.items())
for title, paths in SOURCES.items():
    data = np.concatenate([np.frombuffer(b"".join(open(p, "rb").read().ljust(-(-pathlib.Path(p).stat().st_size // 8) * 8, b"\0") for p in paths), np.uint8)])
    for how, d in words(data):
        have = d.view("<u8") if d.flags["C_CONTIGUOUS"] else np.ascontiguousarray(d).view("<u8")
        pairs = np.unique(have[:-1] * np.uint64(0x9E3779B97F4A7C15) + np.roll(have, -1)[:-1])      # two words in a row, as one number
        found = {}
        for s, k in enumerate(kit8):
            mix = k[:-1] * np.uint64(0x9E3779B97F4A7C15) + k[1:]
            at = np.searchsorted(pairs, mix)
            for i in np.flatnonzero(pairs[np.minimum(at, len(pairs) - 1)] == mix):
                p = int(i) * 8 + s
                if not dull(kit[p:p + 16]):
                    n = next(n for a, b, n in name_of if a <= p < b)
                    found.setdefault(n, []).append((p, kit[p:p + 16]))
        print(f"{title}{how}: {sum(map(len, found.values()))} places of 16 bytes")
        for n, l in found.items():
            print("   ", n, len(l), [b.hex() for _, b in l[:3]])
