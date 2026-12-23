#!/usr/bin/env python3
"""What one frame asks of the RDP, from libdragon's RDP command log.

    rdp_cost.py LOG

LOG: the output of a RENDER_RDPLOG build (src/render/render.c logs one frame
between "RDPLOG BEGIN" and "RDPLOG END", with rdpq_debug_log, and marks the
passes with "PASS n" messages). libdragon 39d0d60 logs triangles in runs, by
their number alone: then only their count is given (its flag to list each one,
__rdpq_debug_log_flags = 1, prints so long that the RSP's 200 ms watchdog ends
the frame). Per pass: triangles, the pixels they cover
inside the 320x240 screen, the scanlines they span (inside and outside it),
the thin ones (under 2 pixels a scanline) and what they cost,
texture and palette loads, syncs and mode changes, and a rough RDP cycle
estimate; then the triangles that cost most. The cycle model is only a
guide (the RDP's real cost also depends on memory); the counts are exact.
"""
import collections
import math
import re
import sys

W, H = 320, 240
PASS_NAMES = {0: "clear+sky", 1: "scenery", 2: "cars", 3: "frame block (HUD)", 4: "end"}
# Rough RDP costs in cycles (62.5 MHz): see the docstring.
COST = {"tri": 40, "scanline": 2, "pixel_1cyc": 1.0, "pixel_2cyc": 2.0, "pixel_copy": 0.25, "pixel_fill": 0.25,
        "sync_pipe": 30, "sync_load": 30, "sync_tile": 30, "sync_full": 200, "load_byte": 0.125, "other": 4}

LINE = re.compile(r"^\[(0x[0-9a-f]+|\.+)\] ([0-9a-f]{16}|\.+)\s+(\S.*)?$")


def parse(path):
    """Commands as (name, text, continuation lines) in log order."""
    cmds, cur, on = [], None, False
    for raw in open(path, errors="replace"):
        line = raw.rstrip("\n")
        if "RDPLOG BEGIN" in line:
            on = True
            continue
        if "RDPLOG END" in line:
            break
        if not on:
            continue
        m = LINE.match(line)
        if not m:
            continue
        rest = (m.group(3) or "").strip()
        if not rest or rest[0].islower() and "=" in rest.split()[0]:
            if cur is not None:
                cur[2].append(rest)       # a continuation line (xl=..., r=...)
            continue
        name = rest.split()[0]
        cur = (name, rest, [])
        cmds.append(cur)
    return cmds


def nums(text, keys):
    out = {}
    for k in keys:
        m = re.search(r"\b%s=(-?[0-9.]+)" % k, text)
        if m:
            out[k] = float(m.group(1))
    return out


def raster(tri):
    """(pixels inside the screen, scanlines spanned in all, scanlines on screen)."""
    name, text, cont = tri
    m = re.search(r"y=\((-?[0-9.]+), (-?[0-9.]+), (-?[0-9.]+)\)", text)
    yh, ym, yl = (float(v) for v in m.groups())
    e = {}
    for c in cont[:3]:
        e.update(nums(c, ["xl", "isl", "xh", "ish", "xm", "ism"]))
    if len(e) < 6:
        return 0, 0, 0
    y0 = math.floor(yh)
    pixels, onscreen = 0, 0
    for y in range(max(0, y0), min(H, math.ceil(yl))):
        yc = y + 0.5
        if yc < yh or yc > yl:
            continue
        xa = e["xh"] + e["ish"] * (yc - y0)
        xb = e["xm"] + e["ism"] * (yc - y0) if yc < ym else e["xl"] + e["isl"] * (yc - ym)
        lo, hi = max(0.0, min(xa, xb)), min(float(W), max(xa, xb))
        onscreen += 1
        if hi > lo:
            pixels += hi - lo
    return pixels, max(0.0, yl - yh), onscreen


def main():
    cmds = parse(sys.argv[1])
    stats = collections.defaultdict(collections.Counter)
    worst = []
    cycle, pass_no = "1cyc", -1
    for cmd in cmds:
        name, text, cont = cmd
        if name == "RDPQ_MESSAGE":
            m = re.search(r"PASS (\d+)", text)
            if m:
                pass_no = int(m.group(1))
            continue
        s = stats[pass_no]
        s["commands"] += 1
        if name == "SET_OTHER_MODES":
            s["mode changes"] += 1
            for c in ("1cyc", "2cyc", "copy", "fill"):
                if c in text:
                    cycle = c
        elif name.startswith("TRI") and "num_cmds=" in text:   # libdragon counts a run of them, without their edges
            s["triangles"] += int(text.split("num_cmds=")[1])
        elif name.startswith("TRI"):
            px, span, on = raster(cmd)
            s["triangles"] += 1
            s["pixels"] += px
            s["scanlines spanned"] += span
            s["scanlines on screen"] += on
            cost = COST["tri"] + COST["scanline"] * on + px * COST["pixel_" + cycle]
            s["cycles"] += cost
            if on and px / on < 2:   # under 2 pixels a scanline: poles, cables, rails seen edge-on
                s["thin triangles"] += 1
                s["thin cycles"] += cost
            if cycle == "2cyc":
                s["2-cycle triangles"] += 1
            worst.append((px, span, pass_no, text))
        elif name in ("TEX_RECT", "TEX_RECT_FLIP", "FILL_RECT"):
            m = re.search(r"xy=\((-?[0-9.]+),(-?[0-9.]+)\)-\((-?[0-9.]+),(-?[0-9.]+)\)", text)
            px = 0
            if m:
                x0, y0, x1, y1 = (float(v) for v in m.groups())
                px = max(0.0, min(W, x1) - max(0, x0)) * max(0.0, min(H, y1) - max(0, y0))
            s["rectangles"] += 1
            s["pixels"] += px
            s["cycles"] += COST["tri"] + px * COST["pixel_" + cycle]
        elif name.startswith("SYNC"):
            s[name.lower()] += 1
            s["cycles"] += COST.get(name.lower(), 30)
        elif name in ("LOAD_BLOCK", "LOAD_TILE", "LOAD_TLUT"):
            s[name.lower()] += 1
            n = nums(text, ["n"]).get("n", 0) * 8
            m = re.search(r"st=\((\d+),(\d+)\)-\((\d+),(\d+)\)", text)
            if m:
                s0, t0, s1, t1 = (int(v) for v in m.groups())
                n = max(n, (s1 - s0 + 1) * (t1 - t0 + 1) * 2)
            s["load bytes"] += n
            s["cycles"] += 20 + n * COST["load_byte"]
        else:
            s["cycles"] += COST["other"]
    total = collections.Counter()
    for p in sorted(stats):
        s = stats[p]
        total.update(s)
        print("== pass %d: %s" % (p, PASS_NAMES.get(p, "?")))
        for k in sorted(s):
            print("   %-20s %12.0f" % (k, s[k]))
        print("   %-20s %12.2f ms (model)" % ("time", s["cycles"] / 62500.0))
    print("== total: %d triangles, %.0f pixels (%.1f screens), %.0f cycles = %.1f ms (model)"
          % (total["triangles"], total["pixels"], total["pixels"] / (W * H), total["cycles"], total["cycles"] / 62500))
    print("== the 15 triangles covering most pixels:")
    for px, span, p, text in sorted(worst, reverse=True)[:15]:
        print("   pass %d: %7.0f px, %7.1f scanlines  %s" % (p, px, span, text[:70]))
    print("== the 10 spanning most scanlines:")
    for px, span, p, text in sorted(worst, key=lambda w: -w[1])[:10]:
        print("   pass %d: %7.0f px, %7.1f scanlines  %s" % (p, px, span, text[:70]))


if __name__ == "__main__":
    main()
