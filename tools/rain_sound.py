#!/usr/bin/env python3
"""Synthesize the rain loop for the rain weather (game/sound.c sound_rain): no recording, made from noise.

    rain_sound.py AUDIOCONV OUT_DIR

Writes OUT_DIR/rain.wav64 (VADPCM, mono, 32 kHz, looping): a hiss of band-limited noise whose level drifts slowly,
with droplets (short decaying ticks of filtered noise) scattered over it, 4 seconds made seamless by crossfading
its tail into its head."""
import os
import subprocess
import sys
import tempfile
import wave

import numpy as np

RATE = 32000
SECONDS = 4.0
FADE = 0.25          # seconds of tail crossfaded into the head: the loop has no seam
DROPS = 70           # droplets a second
LEVEL = 0.16         # the hiss's RMS, of full scale: the game sets the channel's volume under the music


def one_pole_lowpass(x, cutoff):
    a = np.exp(-2.0 * np.pi * cutoff / RATE)
    y = np.empty_like(x)
    acc = 0.0
    for i, v in enumerate(x):
        acc = (1.0 - a) * v + a * acc
        y[i] = acc
    return y


def band(x, low, high):
    """Noise between about low and high Hz: a one-pole low-pass at high, less one at low."""
    return one_pole_lowpass(x, high) - one_pole_lowpass(x, low)


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    audioconv, out = sys.argv[1:]
    rng = np.random.default_rng(1234)   # the same loop every build
    n, f = int(RATE * SECONDS), int(RATE * FADE)
    total = n + f
    hiss = band(rng.standard_normal(total), 500.0, 7000.0)
    hiss += 0.5 * band(rng.standard_normal(total), 150.0, 900.0)   # the body: rain on the ground
    drift = 1.0 + 0.15 * np.sin(2 * np.pi * np.arange(total) / total * 3 + 1.0)   # 3 slow swells a loop
    hiss *= drift / np.sqrt(np.mean(hiss ** 2)) * LEVEL
    drops = np.zeros(total)
    for _ in range(int(DROPS * (SECONDS + FADE))):
        at = int(rng.integers(0, total - 400))
        length = int(rng.integers(80, 400))                   # 2.5 to 12.5 ms
        tick = band(rng.standard_normal(length), 1500.0, 9000.0)
        tick *= np.exp(-np.arange(length) / (length / 5.0)) * rng.uniform(0.05, 0.35)
        drops[at:at + length] += tick
    x = hiss + drops
    loop = x[:n].copy()   # the tail's last FADE seconds fade into the head's first: the loop end meets its start
    ramp = np.linspace(0.0, 1.0, f)
    loop[:f] = x[n:n + f] * (1.0 - ramp) + x[:f] * ramp
    loop *= 0.9 / max(1e-9, np.max(np.abs(loop)))
    with tempfile.TemporaryDirectory() as tmp:
        wav = os.path.join(tmp, "rain.wav")
        with wave.open(wav, "wb") as w:
            w.setnchannels(1)
            w.setsampwidth(2)
            w.setframerate(RATE)
            w.writeframes(np.round(loop * 32767.0).astype("<i2").tobytes())
        os.makedirs(out, exist_ok=True)
        subprocess.run([audioconv, "--wav-compress", "1", "--wav-loop", "true", "-o", out, wav], check=True,
                       stdout=subprocess.DEVNULL)


if __name__ == "__main__":
    main()
