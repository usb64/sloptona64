#!/usr/bin/env python3
"""The race pieces with what they repeat inside their loop stored once.

    music_repeats.py ROMDATA MUSIC_IN MUSIC_OUT [TRACK...]

ROMDATA: build/romdata: soundtest-work/tNN.wav as tools/soundtest_assets.py wrote it (one loop, its seam blended) and
the longer render music/tNN.wav. MUSIC_IN: that tool's music folder, for the loop. Writes MUSIC_OUT/tNN.wav64 and
tNN.jmp for tracks 3 to 6.

The arcade's sequencer plays some passages of a song twice (The King of Speed: 105 seconds). The two are the same music
but not the same samples (tools/music_loops.py), so they are found as the loop is, in the spectrum. A passage counts as a
repeat only where, second by second, it is as much like the earlier one as the song's next time round is like this one
there (the longer render goes round several times), and as loud. Where the player goes from one place to another, a blend
of BLEND samples is stored between two copies of the same music, so the sound flows on. LEAD samples of what comes before
go in front of it, never played: the VADPCM encoder then starts the blend from the samples the decoder will have come with.

tNN.jmp, big-endian words: the length played before the loop starts over, in samples at 32 kHz; the count of jumps; per
jump the sample of the file it is at and the one it goes to (multiples of 32), in the order they are played, each once a
time round (game/sound.c, game/room_reverb.c). Needs numpy and audioconv64 (N64_INST). ROM-derived: keep it out of git.
"""
import os
import re
import struct
import subprocess
import sys
import wave

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from music_loops import band_spectra  # noqa: E402
from soundtest_assets import AUDIOCONV  # noqa: E402

RATE, UNIT = 32000, 32             # two VADPCM frames
FFT, HOP = 2944, 1472              # 46 ms
BLEND = 50 * UNIT                  # 50 ms
LEAD = 8 * UNIT
SHORTEST = 6 * RATE
BEHIND = 0.02                      # a second may be this much less like its repeat than like its next time round
FPS = RATE / HOP
SECOND = int(round(FPS))


def raw(source, folder):
    """What audioconv64 makes of a recording at 32 kHz, mono, not compressed."""
    subprocess.run([AUDIOCONV, "--wav-compress", "0", "--wav-mono", "--wav-resample", str(RATE), "-o", folder, source],
                   check=True, stdout=subprocess.DEVNULL)
    path = os.path.join(folder, os.path.basename(source)[:-4] + ".wav64")
    with open(path, "rb") as f:
        data = f.read()
    os.remove(path)
    length, start = struct.unpack(">i", data[12:16])[0], struct.unpack(">i", data[24:28])[0]
    return np.frombuffer(data[start:start + 2 * length], ">i2").astype(np.float64)


def write(path, x):
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(np.clip(np.round(x), -32768, 32767).astype("<i2").tobytes())


def spectra(x):
    return band_spectra(x / 32768.0, FFT, HOP)[0]


def smooth(s, n):
    c = np.concatenate([[0.0], np.cumsum(s, dtype=np.float64)])
    return (c[n:] - c[:-n]) / n


def runs(good):
    edge = np.flatnonzero(np.diff(np.concatenate([[0], good.astype(np.int8), [0]])))
    return zip(edge[::2], edge[1::2])


def exact(x, at, y, near, length):
    """The sample of y, near `near`, where x[at:at + length]'s music is found (by its middle second), and how alike the two
    are, frame by frame, side by side."""
    mid, reach, size = min(length // 2, length - RATE), 3 * HOP, 1 << 17
    seg = y[near + mid - reach:near + mid + RATE + reach]
    c = np.fft.irfft(np.fft.rfft(seg, size) * np.conj(np.fft.rfft(x[at + mid:at + mid + RATE], size)), size)[:2 * reach]
    near += int(np.argmax(c)) - reach
    if near < 0 or near + length > len(y):
        return near, np.zeros(1)
    return near, np.einsum("ij,ij->i", spectra(x[at:at + length]), spectra(y[near:near + length]))


def rounds(x, render, loop_len, start, length):
    """How alike x's music there is to the song's own next times round."""
    out, at = [], start
    for _ in range(3):
        at, s = exact(x, start, render, at + loop_len, length)
        if len(s) > 1:
            out.append(s)
    return np.mean(out, 0)


def candidates(x, first):
    """(start, end, lag) of what sounds roughly like something earlier, the longest first."""
    whole, odd = spectra(x).astype(np.float32), spectra(x[HOP // 2:]).astype(np.float32)
    found = []
    for half in range(int(4 * FPS) * 2, 2 * len(whole) - 2 * SECOND):
        later = (odd if half & 1 else whole)[half // 2:]      # half half frames later
        s = np.einsum("ij,ij->i", whole[:len(later)], later)
        if len(s) <= SECOND:
            break
        lag = half * HOP // 2
        for a, b in runs(smooth(s, SECOND) >= 0.86):
            start, end = max(int(a) * HOP + lag, first), min(int(b + SECOND - 1) * HOP + lag, len(x) - 2 * RATE)
            if end - start >= SHORTEST:
                found.append((float(s[(start - lag) // HOP:(end - lag) // HOP].mean()) * (end - start), start, end, lag))
    return [f[1:] for f in sorted(found, reverse=True)]


def repeats(x, render, loop_len, first):
    """(start, end, lag) of the passages of x after `first` that repeat an earlier one, disjoint."""
    kept, seen = [], []
    for start, end, lag in candidates(x, first):
        for a, b, _ in kept:                       # what is left of it beside those already taken
            if start < b and end > a:
                start, end = (b, end) if end - b > a - start else (start, a)
        end = min(end, start + lag)
        if end - start < SHORTEST or any(abs(lag - o) < 2 * HOP and start < b and end > a for a, b, o in seen):
            continue
        if len(seen) == 60:
            break
        seen.append((start, end, lag))
        there, s = exact(x, start, x, start - lag, end - start)
        lag, own = start - there, rounds(x, render, loop_len, start, end - start)
        n = min(len(s), len(own))
        if n <= SECOND:
            continue
        near, loop = smooth(s[:n], SECOND), smooth(own[:n], SECOND)
        a, b = max(runs(near >= loop - BEHIND), key=lambda r: r[1] - r[0], default=(0, 0))
        end, start = start + int(b + SECOND - 1) * HOP, start + int(a) * HOP
        if end - start < SHORTEST:
            continue
        half = RATE // 2
        n = (end - start) // half * half
        level = [10 * np.log10((x[t:t + n].reshape(-1, half) ** 2).mean(1) + 1.0) for t in (start, start - lag)]
        off = float(np.abs(level[0] - level[1]).mean())
        if off > 0.5:
            continue
        kept.append((start, end, lag))
        worst = a + int(np.argmin(near[a:b]))
        print("  %.1f to %.1f s is %.1f to %.1f s again: alike %.3f (its next times round %.3f), the worst second %.3f (%.3f); %.2f dB apart"
              % (start / RATE, end / RATE, (start - lag) / RATE, (end - lag) / RATE, near[a:b].mean(), loop[a:b].mean(),
                 near[worst], loop[worst], off), flush=True)
    return sorted(kept)


def passages(start, end, removed):
    """[start, end) of the song as stretches of what is kept of it: (from, to), in the order they are played."""
    if start >= end:
        return []
    for a, b, lag in removed:
        if start < b and end > a:
            lo, hi = max(start, a), min(end, b)
            return passages(start, lo, removed) + passages(lo - lag, hi - lag, removed) + passages(hi, end, removed)
    return [(start, end)]


def blend(a, b):
    """a into b, all b by the last 128 samples."""
    n = len(a) - 128
    t = np.concatenate([(np.arange(n) + 0.5) / n, np.ones(128)]) * np.pi / 2
    return a * np.cos(t) + b * np.sin(t)


def cut(x, removed):
    """The file's samples and its jumps: (at, to)."""
    kept, at = [], 0
    for a, b, _ in removed:
        kept.append((at, -(-a // UNIT) * UNIT + BLEND))       # the way out may be a little later than planned
        at = b // UNIT * UNIT
    parts, where, length = [], [], 0
    for a, b in kept:
        parts.append(x[a:b])
        where.append((a, b, length))
        length += b - a

    def place(sample):
        for a, b, start in where:
            if a <= sample <= b:
                return start + sample - a
        raise ValueError(sample)

    order = []
    for a, b in passages(0, len(x), removed):
        if order and a == order[-1][1]:
            order[-1][1] = b
        else:
            order.append([a, b])
    todo, off = [], 0                              # off: how far the player is from the plan
    for (_, out), (into, _) in zip(order, order[1:]):
        out = round(out / UNIT) * UNIT + off
        seg = x[into - RATE // 40:into + RATE + RATE // 40]
        to = round((into - RATE // 40 + int(np.argmax(np.correlate(seg, x[out:out + RATE], "valid")))) / UNIT) * UNIT
        off = round((to - into) / UNIT) * UNIT
        todo.append((out, to))
        parts += [x[out - LEAD:out], blend(x[out:out + BLEND], x[to:to + BLEND])]
    where.append((at, len(x), length + len(todo) * (LEAD + BLEND)))   # the song's end is the file's: its loop's
    parts.append(x[at:])
    jumps = []
    for i, (out, to) in enumerate(todo):
        start = length + i * (LEAD + BLEND) + LEAD
        jumps += [(place(out), start), (start + BLEND, place(to + BLEND))]
    return np.concatenate(parts), jumps


def played(file, jumps):
    out, at = [], 0
    for here, to in jumps:
        if here < at or here % UNIT or to % UNIT:
            raise ValueError("jump %d to %d, from %d" % (here, to, at))
        out.append(file[at:here])
        at = to
    return np.concatenate(out + [file[at:]])


def convert(track, romdata, music_in, music_out):
    name = "t%02d" % track
    work = os.path.join(romdata, "repeats-work", name)
    os.makedirs(work, exist_ok=True)
    with open(os.path.join(music_in, name + ".wav64"), "rb") as f:
        rate, length, loop_len = struct.unpack(">3i", f.read(32)[8:20])
    x = raw(os.path.join(romdata, "soundtest-work", name + ".wav"), work)
    first = length - loop_len                      # audioconv64 turned the loop to start on 32 samples: so here
    x = np.concatenate([x, x[first - (length - len(x)):first]])
    if rate != RATE or not loop_len or len(x) != length or first % UNIT:
        sys.exit("%s: not the piece of %s" % (name, music_in))
    render = raw(os.path.join(romdata, "music", name + ".wav"), work)
    print("%s: %.1f s" % (name, length / RATE), flush=True)
    removed = repeats(x, render, loop_len, first)
    file, jumps = cut(x, removed)
    again = played(file, jumps)
    n = min(len(x), len(again))
    s = smooth(np.einsum("ij,ij->i", spectra(x[:n]), spectra(again[:n])), SECOND)
    print("  as played against the whole song: %.3f, its worst second %.3f at %.1f s; %d samples longer"
          % (s.mean(), s.min(), np.argmin(s) / FPS, len(again) - len(x)))
    source, seeks = os.path.join(work, name + ".wav"), os.path.join(work, name + ".seek")
    write(source, file)
    write(os.path.join(work, name + "-played.wav"), again)
    write(os.path.join(work, name + "-whole.wav"), x)
    with open(seeks, "w") as f:
        f.write("".join("%d\n" % to for _, to in jumps))
    subprocess.run([AUDIOCONV, "--wav-compress", "1", "--wav-loop-offset", str(first)] + (["--wav-seek", seeks] if jumps else [])
                   + ["-o", work, source], check=True, stdout=subprocess.DEVNULL)
    with open(os.path.join(work, name + ".wav64"), "rb") as f:
        data = f.read()
    n, loop = struct.unpack(">2i", data[12:20])
    points = {struct.unpack(">i", data[264 + 8 * i:268 + 8 * i])[0] for i in range(struct.unpack(">H", data[36:38])[0])}
    if n != len(file) or n - loop != first or not data[35] & 1 or not points >= {first} | {to for _, to in jumps}:
        sys.exit("%s: audioconv64 changed the piece" % name)
    os.makedirs(music_out, exist_ok=True)
    table = struct.pack(">2I", len(again), len(jumps)) + b"".join(struct.pack(">2I", *j) for j in jumps)
    for ending, body in ((".wav64", data), (".jmp", table)):
        path = os.path.join(music_out, name + ending)
        with open(path + ".tmp", "wb") as f:       # replaced, not written into: the folder shares its files with another
            f.write(body)
        os.replace(path + ".tmp", path)
    print("  %.1f s stored for %.1f s, %d KB, %d jumps" % (len(file) / RATE, len(again) / RATE, len(data) // 1024, len(jumps)), flush=True)


if __name__ == "__main__":
    if len(sys.argv) < 4:
        sys.exit(__doc__)
    for t in [int(re.sub(r"\D", "", a)) for a in sys.argv[4:]] or (3, 4, 5, 6):
        convert(t, *sys.argv[1:4])
