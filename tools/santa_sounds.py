#!/usr/bin/env python3
"""Snow mode's Santa voices, cut from the user's two recordings in assets/santa (not in git: keep them out).

    santa_sounds.py AUDIOCONV IN_DIR OUT_DIR

IN_DIR holds hohoho.mp3 (a 32 s run of "ho ho ho"s, silences between) and merry.mp3 ("ho ho ho, merry
Christmas", 3.7 s). Writes OUT_DIR/santa/ho0.wav64 .. (one clip each), mono at 32 kHz, VADPCM, each normalized
to a peak of -1 dBFS; merry.wav64 (the "merry Christmas" alone) 6 dB hotter into the limiter, as loud as it goes.
With no recordings in IN_DIR it writes nothing: the game then keeps the announcer in snow (game/sound.c).
Needs ffmpeg.
"""
import os
import subprocess
import sys
import tempfile

# (file, start s, end s): found with ffmpeg's silencedetect and an RMS envelope (plan row 48).
CLIPS = [
    ("ho0", "merry.mp3", 0.00, 0.33),    # one "ho": the countdown's three, two, one
    ("ho1", "merry.mp3", 0.00, 1.62),    # "ho ho ho": GO and the other calls
    ("ho2", "hohoho.mp3", 0.80, 2.35),
    ("ho3", "hohoho.mp3", 2.58, 4.55),
    ("ho4", "hohoho.mp3", 10.25, 11.70),
    ("ho5", "hohoho.mp3", 12.35, 13.70),
    ("ho6", "hohoho.mp3", 19.30, 20.70),
    ("ho7", "hohoho.mp3", 21.20, 22.90),
    ("merry", "merry.mp3", 1.92, 3.62),  # "merry Christmas": the player's crash
]


def main():
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    audioconv, src, out = sys.argv[1:]
    if not all(os.path.exists(os.path.join(src, f)) for f in ("hohoho.mp3", "merry.mp3")):
        print("santa_sounds: no recordings in", src, "- snow keeps the announcer")
        return
    os.makedirs(os.path.join(out, "santa"), exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp:
        for name, f, t0, t1 in CLIPS:
            wav = os.path.join(tmp, name + ".wav")
            loud = "volume=6dB," if name == "merry" else ""   # into the limiter: as loud as it goes
            subprocess.run(["ffmpeg", "-v", "error", "-y", "-ss", str(t0), "-to", str(t1), "-i", os.path.join(src, f),
                            "-af", loud + "afade=t=in:d=0.01,areverse,afade=t=in:d=0.03,areverse,"
                            "alimiter=limit=0.89:level=false", "-ac", "1", "-ar", "32000", wav], check=True)
            subprocess.run([audioconv, "--wav-compress", "1", "-o", os.path.join(out, "santa"), wav], check=True,
                           stdout=subprocess.DEVNULL)


if __name__ == "__main__":
    main()
