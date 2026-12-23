#!/usr/bin/env python3
"""The pause's drum loop (game/sound.c sound_pause) from your own ROM set.

    pause_loop.py ROM_CACHE OUT.raw

ROM_CACHE: upstream's build/rom_cache/daytona93. The King of Speed's drums are one recording in the MultiPCM's samples:
pcm1.bin, bank 2, sample 103 (8-bit, 24,750 Hz, one bar). Writes it as 16-bit big-endian mono at 32 kHz, resampled as
a loop, so that its end runs into its start. ROM-derived: keep it out of git. Needs numpy.
"""
import sys

import numpy as np

SAMPLE, BANK, FRAMES, RATE, OUT_RATE = 103, 2, 43498, 24750, 32000
LEVEL = 0.81   # of full scale: beside the race's music

rom = open(sys.argv[1] + "/pcm1.bin", "rb").read()
h = rom[SAMPLE * 12:SAMPLE * 12 + 12]   # start (24 bits), loop, end (complemented)
start = int.from_bytes(h[:3], "big") & 0x3fffff
if 0x10000 - int.from_bytes(h[5:7], "big") != FRAMES or start < 0x100000:
    sys.exit("pause_loop: pcm1.bin does not hold the drum loop where it should")
start += (BANK - 1) * 0x100000
x = np.frombuffer(rom[start:start + FRAMES], "i1") / 128
n = round(FRAMES * OUT_RATE / RATE)
y = np.fft.irfft(np.fft.rfft(x), n) * n / FRAMES
np.clip(np.round(y * LEVEL * 32767), -32768, 32767).astype(">i2").tofile(sys.argv[2])
