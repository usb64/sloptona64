#!/usr/bin/env python3
"""Make a looping music recording from a long render (tools/render_audio).

    music_loops.py IN.wav OUT.wav [--gain DB] [--crossfade MS]

The race pieces repeat musically but not sample for sample (the sound
driver's 868 Hz tick does not divide the sample rate and the MultiPCM LFOs run
free), so the loop is found in the spectrum, not the waveform:

1. lag: the delay L (30..450 s) at which log-band spectra match best;
2. start: the earliest time S from which the spectrum at S + t keeps matching
   S + L + t;
3. seam: L refined to the sample by waveform correlation around S + L, and the
   last CROSSFADE ms before S + L blended (equal power) with the audio just
   before S, so that jumping from S + L back to S continues the music without
   a click.

Writes intro + one loop ([0, S + L)) and prints `loop_offset=S frames=N`:
the loop offset for audioconv64 --wav-loop-offset. --gain (default +3 dB: the
board's MultiPCM sum, rendered without the chip's 16-bit clamp, peaks near
full scale) is applied with a soft knee above 80% of full scale. Without a loop (no lag matches), writes the input as it is with the
gain and prints `loop_offset=none`.

Needs numpy. Outputs are ROM-derived: keep them out of git.
"""
import argparse
import sys
import wave

import numpy as np


def read(path):
    with wave.open(path) as w:
        if w.getsampwidth() != 2 or w.getnchannels() != 2:
            sys.exit(f"{path}: 16-bit stereo expected")
        rate = w.getframerate()
        data = np.frombuffer(w.readframes(w.getnframes()), dtype="<i2").reshape(-1, 2).astype(np.float64)
    return data / 32768.0, rate


def soft_limit(x, full):
    """Above 80% of full scale a smooth knee instead of a flat clip: the unclamped render's rare peaks
    (about 0.01% of the samples at +3 dB) bend under full scale rather than crackle."""
    knee = 0.8 * full
    a = np.abs(x)
    over = a > knee
    y = x.copy()
    y[over] = np.sign(x[over]) * (knee + (full - knee) * np.tanh((a[over] - knee) / (full - knee)))
    return y


def write(path, data, rate):
    pcm = np.clip(np.round(soft_limit(data, 1.0) * 32767.0), -32768, 32767).astype("<i2")
    with wave.open(path, "wb") as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes(pcm.tobytes())


def band_spectra(mono, fft=4096, hop=2048, bands=64):
    win = np.hanning(fft)
    frames = np.lib.stride_tricks.sliding_window_view(mono, fft)[::hop] * win
    mag = np.abs(np.fft.rfft(frames, axis=1))
    edges = np.unique(np.geomspace(2, fft // 2, bands + 1).astype(int))
    b = np.log1p(np.stack([mag[:, a:z].sum(1) for a, z in zip(edges[:-1], edges[1:])], 1))
    b -= b.mean(1, keepdims=True)
    b /= np.linalg.norm(b, axis=1, keepdims=True) + 1e-9
    return b, hop


def find_loop(data, rate, min_lag=30.0, max_lag=450.0, threshold=0.95):
    mono = data.mean(1)
    spec, hop = band_spectra(mono)
    # Lags in half frames: Sky High and Pounding Pavement repeat 4854.5 and 4656.5 frames on, and in whole ones only the
    # second repeat matched, twice as long.
    odd = band_spectra(mono[hop // 2:])[0]
    fps = rate / hop
    s0 = int(60 * fps)

    def match(half_lag, start=0):
        later = (odd if half_lag & 1 else spec)[start + half_lag // 2:]
        return np.sum(spec[start:start + len(later)] * later, 1)
    sims = []
    for lag in range(int(min_lag * fps) * 2, int(max_lag * fps) * 2):
        if s0 + lag // 2 + int(30 * fps) > len(odd):
            break
        sims.append((float(np.mean(match(lag, s0))), lag))
    if not sims:
        return None
    best = max(sims)[0]
    if best < threshold:
        return None
    # The shortest lag that matches about as well as the best: two passes of a
    # loop match too, and would double the cartridge space.
    first = min(lag for sim, lag in sims if sim >= best - 0.01)
    best, lag_half = max(x for x in sims if first <= x[1] <= first + 2)
    sim = match(lag_half)
    # Earliest frame from which a 10 s average of the match stays above threshold.
    span = int(10 * fps)
    run = np.convolve(sim, np.ones(span) / span, mode="valid")
    ok = np.nonzero(run >= threshold)[0]
    if not len(ok):
        return None
    start = int(ok[0] * hop)
    lag = lag_half * hop // 2
    # Refine the lag to the sample: waveform correlation of 1 s after the start
    # with the same second one lag later, within +-25 ms.
    n, reach = int(rate), int(0.025 * rate)
    a = mono[start:start + n]
    seg = mono[start + lag - reach:start + lag + reach + n]
    corr = np.correlate(seg, a, mode="valid")
    lag += int(np.argmax(corr)) - reach
    return start, lag, best


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("input")
    ap.add_argument("output")
    ap.add_argument("--gain", type=float, default=3.0)
    ap.add_argument("--crossfade", type=float, default=50.0)
    args = ap.parse_args()
    data, rate = read(args.input)
    gain = 10 ** (args.gain / 20)
    found = find_loop(data, rate)
    if not found:
        write(args.output, data * gain, rate)
        print("loop_offset=none frames=%d" % len(data))
        return
    start, lag, sim = found
    c = int(args.crossfade / 1000 * rate)
    if start < c or start + lag > len(data):
        sys.exit("loop too close to the edges of the render")
    out = data[:start + lag].copy()
    theta = (np.arange(c) + 0.5) / c * (np.pi / 2)
    fade_out, fade_in = np.cos(theta)[:, None], np.sin(theta)[:, None]
    # The seam: what ends the loop blends into what precedes its start.
    out[start + lag - c:start + lag] = out[start + lag - c:start + lag] * fade_out + data[start - c:start] * fade_in
    write(args.output, out * gain, rate)
    print("loop_offset=%d frames=%d loop_seconds=%.3f intro_seconds=%.3f spectral_match=%.3f"
          % (start, len(out), lag / rate, start / rate, sim))


if __name__ == "__main__":
    main()
