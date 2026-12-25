#!/usr/bin/env python3
"""The Saturn's soundtrack for the game: from tools/saturn_disc.py's WAVs to the ROM's saturn/ folder.

    saturn_assets.py SATURN_WAVS ARCADE_WAVS INDEX OUT_FS

Each piece of the disc that the arcade has too goes under the arcade piece's number (TRACKS), so that the game plays one
for the other (game/sound.c sound_music_piece). Stored as the arcade's are (tools/soundtest_assets.py): 32 kHz mono, the
race songs VADPCM, the rest ULC. Each is as loud as the arcade's piece it stands for, by a plain change of volume that
never reaches full scale: nothing is limited or cut. The race songs were played, not sequenced: no part repeats to the
sample and each ends in its own way, so they play whole and then start again.

ARCADE_WAVS: soundtest_assets.py's own (build/romdata/soundtest-work). INDEX: the game's index.txt; the one in OUT_FS is
replaced by the same with these pieces after the arcade's music, for the sound test. Outputs come from the disc: keep them
out of git.
"""
import os
import sys
import wave

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from soundtest_assets import RESAMPLE, ULC_QUALITY, convert, read_wav  # noqa: E402

RACE = (3, 4, 5, 6)
# The disc's track: the arcade's (extern's include/audio/music_map.h). Found by comparing their notes, and they come in the
# arcade's order. 2, the makers' logo, has none: 46, for the sound test only. 20 to 22 are 7 to 9 without the voice, left
# out for want of room (the author, 24 December 2026).
TRACKS = {3: 1, 5: 2, 6: 3, 7: 4, 8: 5, 9: 6, 10: 7, 11: 8, 12: 9, 13: 10, 14: 11, 15: 12, 16: 13, 17: 14, 18: 15, 19: 16, 4: 45, 2: 46}


def level(mono, rate):
    """The loudness of what sounds, half a second at a time, over the first four minutes."""
    n = rate // 2
    x = mono[:min(len(mono), rate * 240) // n * n].reshape(-1, n)
    e = (x ** 2).mean(1)
    return np.sqrt(e[e > (32768 * 0.01) ** 2].mean())


def main():
    if len(sys.argv) != 5:
        sys.exit(__doc__)
    disc, arcade, index, out = sys.argv[1:]
    folder, work = os.path.join(out, "saturn"), os.path.join(disc, "work")
    os.makedirs(folder, exist_ok=True)
    os.makedirs(work, exist_ok=True)
    with open(index) as f:
        lines = f.read().splitlines()
    names = {int(line.split("\t")[1][7:9]): line.split("\t")[3] for line in lines if line[0] == "M"}
    names[46] = "AM2 LOGO"
    added = []
    for source, track in sorted(TRACKS.items(), key=lambda x: x[1]):
        data, rate = read_wav(os.path.join(disc, "s%02d.wav" % source))
        mono = data.mean(1)
        # audioconv64 drops the loop when the length comes out whole at 32 kHz (its resampler makes one sample less than it
        # counts on): a few samples of silence make it four fifths of one more.
        while len(mono) * 32000 % rate < rate * 4 // 5:
            mono = np.append(mono, 0.0)
        gain = 1.0
        if track != 46:
            theirs, their_rate = read_wav(os.path.join(arcade, "t%02d.wav" % track))
            gain = level(theirs.mean(1), their_rate) / level(mono, rate)
        gain = min(gain, 0.97 * 32767 / np.max(np.abs(mono)))
        final = os.path.join(work, "t%02d.wav" % track)
        with wave.open(final, "wb") as w:   # not soundtest_assets' write_wav: that bends the peaks
            w.setnchannels(1)
            w.setsampwidth(2)
            w.setframerate(rate)
            w.writeframes(np.round(mono * gain).astype("<i2").tobytes())
        codec = ["--wav-compress", "1", "--wav-loop-offset", "0"] if track in RACE else ["--wav-compress", "ulc,quality=" + ULC_QUALITY]
        convert(final, folder, codec + RESAMPLE)
        with open(os.path.join(folder, "t%02d.wav64" % track), "rb") as f:
            if track in RACE and int.from_bytes(f.read(20)[16:], "big") == 0:
                sys.exit("saturn t%02d: audioconv64 dropped its loop" % track)
        added.append("M\tsaturn/t%02d.wav64\t%d\t%s (SATURN)" % (track, track in RACE, names[track]))
        print("saturn t%02d %+.1f dB %s" % (track, 20 * np.log10(gain), names[track]))
    last = max(i for i, line in enumerate(lines) if line[0] == "M")
    path = os.path.join(out, "index.txt")
    with open(path + ".tmp", "w") as f:   # replaced, not written into: the file is shared with the other ROM's folder
        f.write("\n".join(lines[:last + 1] + added + lines[last + 1:]) + "\n")
    os.replace(path + ".tmp", path)


if __name__ == "__main__":
    main()
