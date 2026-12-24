#!/usr/bin/env python3
"""Synthesize the rain weather's loops, the rain and its tornado (game/sound.c sound_rain, sound_tornado): no recording,
made from noise.

    rain_sound.py AUDIOCONV OUT_DIR rain|tornado

Writes OUT_DIR/rain.wav64 (VADPCM, mono, 32 kHz, looping): a hiss of band-limited noise whose level drifts slowly,
with droplets (short decaying ticks of filtered noise) scattered over it, 4 seconds made seamless by crossfading
its tail into its head. Or OUT_DIR/tornado.wav64 (the same, 11025 Hz): a low roar that beats as it turns, and a howl whose
pitch wanders over it."""
import os
import subprocess
import sys
import tempfile
import wave

import numpy as np

RATE = 32000         # rain's; the tornado's is TORNADO_RATE
TORNADO_RATE = 11025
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


def rain(rng, total):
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
    return hiss + drops


def tornado(rng, total):
    t = np.arange(total) / RATE
    roar = band(rng.standard_normal(total), 45.0, 260.0)
    roar /= np.sqrt(np.mean(roar ** 2))
    roar *= 1.0 + 0.45 * np.sin(2 * np.pi * 1.25 * t) + 0.2 * np.sin(2 * np.pi * 3.0 * t + 1.0)   # it turns
    wind = band(rng.standard_normal(total), 350.0, 1800.0)
    wind /= np.sqrt(np.mean(wind ** 2))
    wind *= 0.30 * (1.0 + 0.6 * np.sin(2 * np.pi * 0.75 * t + 2.0))
    # the howl: noise round a pitch that wanders (a slowly varying random amplitude and phase on a carrier)
    pitch = 330.0 + 90.0 * np.sin(2 * np.pi * 0.5 * t) + 30.0 * np.sin(2 * np.pi * 1.25 * t + 0.7)
    phase = 2 * np.pi * np.cumsum(pitch) / RATE
    a, b = (one_pole_lowpass(rng.standard_normal(total), 14.0) for _ in range(2))
    howl = a * np.cos(phase) + b * np.sin(phase)
    howl *= 0.45 / np.sqrt(np.mean(howl ** 2))
    return roar + wind + howl


def main():
    global RATE
    if len(sys.argv) != 4 or sys.argv[3] not in ("rain", "tornado"):
        sys.exit(__doc__)
    audioconv, out, name = sys.argv[1:]
    if name == "tornado":
        RATE = TORNADO_RATE
    rng = np.random.default_rng(1234)   # the same loop every build
    n, f = int(RATE * SECONDS), int(RATE * FADE)
    x = (tornado if name == "tornado" else rain)(rng, n + f)
    loop = x[:n].copy()   # the tail's last FADE seconds fade into the head's first: the loop end meets its start
    ramp = np.linspace(0.0, 1.0, f)
    loop[:f] = x[n:n + f] * (1.0 - ramp) + x[:f] * ramp
    loop *= 0.9 / max(1e-9, np.max(np.abs(loop)))
    with tempfile.TemporaryDirectory() as tmp:
        wav = os.path.join(tmp, name + ".wav")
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
