#!/usr/bin/env python3
"""Where the RSP's program spends its cycles, from a log of ares with tools/ares/rsp-profile.patch (docs/testing.md).

    rsp_profile.py LOG FPS SECONDS [PROGRAM]    FPS: the frames a second in the log meanwhile; SECONDS: how long was counted;
                                                PROGRAM (rsp_tiny3d): that one's by its labels as well

Counts, not console times: ares' RDP takes no time, so what the RSP waits for it is missing. Needs the ROM's own
build/sloptona64.elf and extern/tiny3d/build. pip install pyelftools"""
import bisect
import collections
import os
import re
import subprocess
import sys

from elftools.elf.elffile import ELFFile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
NM = os.path.join(os.environ.get("N64_INST", ""), "bin/mips64-elf-nm")
MS = 62500   # the RSP's cycles in one


def symbols(path):
    lines = (l.split() for l in subprocess.run([NM, "-n", path], capture_output=True, text=True, check=True).stdout.splitlines())
    return [(int(l[0], 16) & 0xffffffff, l[1], l[2]) for l in lines if len(l) == 3]


def programs(path):
    """The RSP programs in the game: name, text."""
    where = {n: a for a, _, n in symbols(path)}
    with open(path, "rb") as f:
        parts = [(p["p_vaddr"] & 0xffffffff, p.data()) for p in ELFFile(f).iter_segments() if p["p_type"] == "PT_LOAD"]
    for name, start in where.items():
        if name.startswith("rsp_") and name.endswith("_text_start"):
            for at, data in parts:
                if at <= start < at + len(data):
                    yield name[:-11], data[start - at:where[name[:-5] + "end"] - at]


def main(log, fps, seconds, program=None):
    frames, halted, rows = float(fps) * float(seconds), 0, collections.defaultdict(dict)
    for line in open(log, errors="replace"):
        m = re.match(r"RSPPROFILE (\w{16}) (\w+) (\d+) (\d+)", line)
        if m:
            rows[bytes.fromhex(m[1])][int(m[2], 16)] = int(m[3]), int(m[4])
        elif line.startswith("RSPPROFILE halted"):
            halted = int(line.split()[2])
    if not rows:
        sys.exit("%s: no RSPPROFILE lines" % log)
    known = list(programs(os.path.join(ROOT, "build/sloptona64.elf")))
    total = sum(c for p in rows.values() for _, c in p.values())
    print("a frame: running %.2f ms, halted %.2f" % (total / frames / MS, halted / frames / MS))
    for key, p in sorted(rows.items(), key=lambda kv: -sum(c for _, c in kv[1].values())):
        # told apart by the words at 0x400 and 0x800 (short programs: the first alone)
        name = next((n for n, t in known if t[0x400:0x404] + t[0x800:0x804] == key), None) or \
            next((n for n, t in known if t[0x400:0x404] == key[:4]), "? " + key.hex())
        cycles = sum(c for _, c in p.values())
        print("%-24s %6.2f ms (%.0f%%), %.0f instructions" %
              (name, cycles / frames / MS, 100 * cycles / total, sum(r for r, _ in p.values()) / frames))
        if name != program:
            continue
        labels = [(a & 0xfff, n) for a, kind, n in symbols(os.path.join(ROOT, "extern/tiny3d/build/rsp", name + ".elf")) if kind in "tT"]
        by = collections.OrderedDict()
        for pc in sorted(p):
            label = labels[max(0, bisect.bisect_right([a for a, _ in labels], pc) - 1)][1]
            runs, cycles = by.get(label, (0, 0))
            by[label] = max(runs, p[pc][0]), cycles + p[pc][1]
        for label, (runs, cycles) in by.items():
            if cycles > total / 250:
                print("    %-38s %6.3f ms, run %.0f times" % (label, cycles / frames / MS, runs / frames))


if __name__ == "__main__":
    if len(sys.argv) not in (4, 5):
        sys.exit(__doc__)
    main(*sys.argv[1:])
