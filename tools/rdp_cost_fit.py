#!/usr/bin/env python3
"""Fit an RDP cost model to a console's benchmark photo.

ares draws instantly; with tools/ares/rdp-cost.patch and ARES_RDP_COST=1 it prints, at each clear of the RDP
counters, what the RDP was given since the last one ("RDPCOST" and ten counts: pixels in 1-cycle, 2-cycle,
copy and fill modes, z-buffered pixels, pixels read back for blending, texture bytes loaded, palette entries
loaded, triangles, rectangles). The benchmark ROM (GAME_BENCH) clears them every frame and logs a "BENCH stop
option" line after each option's frames. This averages each option's measured frames, fits cycles per unit of
each count (non-negative, plus a constant per frame) to the console's RDP busy milliseconds for the same
stops and options, and prints the fit, its error and a leave-one-out check, and the ARES_RDP_COEF to use.

Usage: tools/rdp_cost_fit.py ARES_LOG CONSOLE_CSV
CONSOLE_CSV: one line per option, "option,ms at each stop" in the log's stop order, e.g.
    base,25.4,27.0,23.8,26.9,26.9
"""
import sys
import numpy as np

NAMES = ["pix 1cyc", "pix 2cyc", "pix copy", "pix fill", "pix z", "pix read", "load bytes", "tlut", "tris",
         "rects"]
FRAMES = 30            # measured frames per option (game/main.c BENCH_FRAMES), after the warm ones
RDP_HZ = 62.5e6


def nnls(a, b, iters=500):
    """Lawson-Hanson non-negative least squares: argmin |a x - b| with x >= 0."""
    m, n = a.shape
    x = np.zeros(n)
    passive = np.zeros(n, bool)
    for _ in range(iters):
        w = a.T @ (b - a @ x)
        if passive.all() or w[~passive].max(initial=-1) <= 1e-12:
            break
        j = np.argmax(np.where(passive, -np.inf, w))
        passive[j] = True
        while True:
            z = np.zeros(n)
            z[passive] = np.linalg.lstsq(a[:, passive], b, rcond=None)[0]
            if (z[passive] > 0).all():
                x = z
                break
            neg = passive & (z <= 0)
            alpha = np.min(x[neg] / (x[neg] - z[neg]))
            x = x + alpha * (z - x)
            passive &= x > 1e-12
    return x


def rows(log):
    """(stop, option, mean counts of the option's measured frames) per BENCH line."""
    pending, out = [], []
    for line in open(log, errors="replace"):
        if line.startswith("RDPCOST"):
            pending.append([float(v) for v in line.split()[1:]])
        elif line.startswith("BENCH ") and " frame " in line:
            head = line.split(":")[0].split()
            stop, option = head[1], " ".join(head[2:])
            frames = pending[-FRAMES:]
            if len(frames) == FRAMES:
                out.append((stop, option, np.mean(frames, axis=0)))
            pending = []
    return out


def main():
    measured = rows(sys.argv[1])
    stops = list(dict.fromkeys(s for s, _, _ in measured))
    console = {}
    for line in open(sys.argv[2]):
        if line.strip() and not line.startswith("#"):
            parts = line.strip().split(",")
            for stop, ms in zip(stops, parts[1:]):
                console[(stop, parts[0])] = float(ms)
    pts = [(s, o, c, console[(s, o)]) for s, o, c in measured if (s, o) in console]
    if not pts:
        sys.exit("no options in common between the log and the console's numbers")
    x = np.array([np.append(c, 1.0) for _, _, c, _ in pts])           # the counts, and 1: a cost per frame
    y = np.array([ms * RDP_HZ / 1000 for *_, ms in pts])
    scale = np.maximum(x.max(axis=0), 1e-9)                            # columns to ~1, for a well-posed fit
    coef = nnls(x / scale, y) / scale
    fit = x @ coef
    print("%-5s %-9s %8s %8s %6s" % ("stop", "option", "console", "model", "error"))
    for (s, o, _, ms), f in zip(pts, fit):
        print("%-5s %-9s %8.1f %8.1f %+5.1f" % (s, o, ms, f * 1000 / RDP_HZ, f * 1000 / RDP_HZ - ms))
    err = (fit - y) * 1000 / RDP_HZ
    print("rms error %.2f ms over %d points" % (np.sqrt(np.mean(err ** 2)), len(pts)))
    loo = []
    for k in range(len(pts)):                                          # each point predicted without it
        keep = np.arange(len(pts)) != k
        c = nnls(x[keep] / scale, y[keep]) / scale
        loo.append((x[k] @ c - y[k]) * 1000 / RDP_HZ)
    print("leave-one-out rms error %.2f ms" % np.sqrt(np.mean(np.square(loo))))
    print("cycles per unit:")
    for name, c in zip(NAMES + ["per frame"], coef):
        print("  %-10s %.4g" % (name, c))
    print('ARES_RDP_COEF="%s"   (the constant per frame is left out: ares adds counts only)'
          % " ".join("%.6g" % c for c in coef[:-1]))


if __name__ == "__main__":
    main()
