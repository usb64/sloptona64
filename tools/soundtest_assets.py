#!/usr/bin/env python3
"""Audio files and index for the sound test ROM (and, later, the game).

    soundtest_assets.py ROMDATA OUT_FS

ROMDATA: build/romdata, with music/ and effects/ from tools/render_audio
(music.tsv, tNN.wav; effects.tsv, eCCCCCC.wav). OUT_FS: the ROM's filesystem
directory. Writes:

  music/tNN.wav64   every music piece: the race pieces through music_loops.py
                    (loop found, seam crossfaded), the others as rendered;
                    +3 dB with a soft knee near full scale (render_audio keeps
                    the peaks the chip's 16-bit clamp cut); ULC, VBR quality
                    ULC_QUALITY (env, 85)
  sfx/eCCCCCC.wav64 every effect the game sends (upstream recipes/sfx-banks.txt,
                    without the engine layers): +3 dB as the music, mono when left equals
                    right; VADPCM
  index.txt         one line per file: kind (M/S), path, loops (0/1), title

Titles of the music are the sound program's own sound-test labels, as
upstream's include/audio/music_map.h records them. Everything written is
ROM-derived: keep it out of git. Needs numpy and audioconv64 (N64_INST).
"""
import csv
import os
import re
import subprocess
import sys
import wave

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
UPSTREAM_DN = os.path.join(HERE, "..", "extern", "daytona-arcade-recomp", "platform", "dreamcast-native")
AUDIOCONV = os.path.join(os.environ.get("N64_INST", "/opt/libdragon"), "bin", "audioconv64")
ULC_QUALITY = os.environ.get("ULC_QUALITY", "85")
# The settings screen's pieces (game/sound.c SOUND_MUSIC_SETTINGS) loop whole: each cut or padded with silence to the end
# of a bar after its last chord, so that it starts again in time: {track: bars * seconds a bar}.
SETTINGS_SECONDS = {41: 5 * 2.054, 42: 6 * 1.4848, 43: 6 * 1.7186, 44: 10 * 1.786}
BENCH_ULC_TRACK = 3   # the scripted Beginner race's piece (game/main.c bench_race)
# +3 dB over the board's level, with soft_limit's knee near full scale; render_audio writes 12 dB down (it keeps
# the peaks the chip's 16-bit clamp cut, up to 7.9 dB over full scale), hence +15 dB from its files.
GAIN_DB = 3 + 12
GAIN = 10 ** (GAIN_DB / 20)
# To the game's mixing rate (game/sound.c, SOUND_RATE, env SOUND_RATE here): the mixer then plays every sample as it
# is instead of resampling from the MultiPCM's 44,643 Hz each frame. 32 kHz keeps up to 16 kHz (22,050 Hz, tried
# for speed, sounded dull on the console). audioconv64 moves the loop points with the rate.
RESAMPLE = ["--wav-resample", os.environ.get("SOUND_RATE", "32000")]


def read_wav(path):
    with wave.open(path) as w:
        rate = w.getframerate()
        data = np.frombuffer(w.readframes(w.getnframes()), dtype="<i2").reshape(-1, 2).astype(np.float64)
    return data, rate


def soft_limit(x, full):
    """Above 80% of full scale a smooth knee instead of a flat clip: the unclamped render's rare peaks
    (about 0.01% of the samples at +3 dB) bend under full scale rather than crackle."""
    knee = 0.8 * full
    a = np.abs(x)
    over = a > knee
    y = x.copy()
    y[over] = np.sign(x[over]) * (knee + (full - knee) * np.tanh((a[over] - knee) / (full - knee)))
    return y


def write_wav(path, data, rate):
    channels = 1 if data.ndim == 1 else data.shape[1]
    with wave.open(path, "wb") as w:
        w.setnchannels(channels)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes(np.clip(np.round(soft_limit(data, 32767.0)), -32768, 32767).astype("<i2").tobytes())


def convert(src, out_dir, args):
    subprocess.run([AUDIOCONV] + args + ["-o", out_dir, src], check=True, stdout=subprocess.DEVNULL)


def music_titles():
    titles = {}
    text = open(os.path.join(UPSTREAM_DN, "include", "audio", "music_map.h")).read()
    for line in text.splitlines():
        entries = re.findall(r"\{0x([0-9a-f]{6}), (\d+), (\d)\}", line)
        label = re.search(r"/\*\s*(.*?)\s*\*/", line)
        for command, track, _ in entries:
            # A lone entry's comment is its title; comments that start with a
            # command range describe a group, not a piece.
            if label and len(entries) == 1 and not label.group(1).startswith("ae1"):
                titles[int(track)] = label.group(1)
            elif 0xae1010 <= int(command, 16) <= 0xae102a:
                titles[int(track)] = "Name entry piece %s" % command
            else:
                titles[int(track)] = "Unused piece %s" % command
    return titles


# The front end's voices beyond upstream's race banks (include/select.h): the select's calls (ae2158,
# ae215a-ae2160), time attack (ae2173, ae221c), the course calls (ae2112, ae2113) and ae2001 at the
# GENTLEMEN screen; the podium's YOU MADE IT (ae211c); the results' rank calls (ae2200-ae221a, result_actor_data.h);
# the name entry's letters, moves and replies (ae2139-ae2156, ae2161, ae2162: include/name_entry.h).
# The standing start's signal beeps for 3, 2, 1 (ae216e) and GO (ae216f) (game/race.c signal_sounds).
SIGNAL = ["signal - ae216e ae216f"]
FRONT_END = ["frontend - ae2001 ae2112 ae2113 ae2158 ae215a-ae2160 ae2173 ae221c ae211c ae2200-ae221a ae2139-ae2156 ae2161 ae2162"]


def used_effects():
    """(command, category) of every effect the game sends, engine layers aside."""
    out = []
    lines = list(open(os.path.join(UPSTREAM_DN, "recipes", "sfx-banks.txt"))) + FRONT_END + SIGNAL
    for line in lines:
        line = line.split("#")[0].split()
        if len(line) < 3:
            continue
        group = line[0]
        for item in line[2:]:
            if re.fullmatch(r"e\d-e\d", item):
                continue  # the engine layers: played from tables, not recordings
            a, _, b = item.partition("-")
            first = int(a, 16)
            last = int(b, 16) if b else first
            for c in range(first, last + 1):
                if c <= 0xffff:  # 9exx: a kit note at velocity 127
                    out.append(("%04x7f" % c, "Kit note %02x" % (c & 0xff)))
                else:
                    out.append(("%06x" % c, ("Announcer %06x" if group in ("voices", "frontend") else "Race cue %06x") % c))
    return out


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    romdata, out = sys.argv[1:]
    music_in = os.path.join(romdata, "music")
    work = os.path.join(romdata, "soundtest-work")
    for d in (os.path.join(out, "music"), os.path.join(out, "sfx"), work):
        os.makedirs(d, exist_ok=True)
    index = []

    titles = music_titles()
    rows = list(csv.DictReader(open(os.path.join(music_in, "music.tsv")), delimiter="\t"))
    rows.sort(key=lambda r: int(r["track"]))
    for r in rows:
        track = int(r["track"])
        name = "t%02d" % track
        src = os.path.join(music_in, name + ".wav")
        final = os.path.join(work, name + ".wav")
        loop_args = []
        if r["loops"] == "1":
            result = subprocess.run([sys.executable, "-I", os.path.join(HERE, "music_loops.py"), src, final, "--gain", str(GAIN_DB)],
                                    check=True, capture_output=True, text=True).stdout
            offset = re.search(r"loop_offset=(\d+|none)", result).group(1)
            if offset != "none":
                loop_args = ["--wav-loop-offset", offset]
        else:
            data, rate = read_wav(src)
            if track in SETTINGS_SECONDS:
                n = round(SETTINGS_SECONDS[track] * rate)
                data = np.pad(data, ((0, max(0, n - len(data))), (0, 0)))[:n]
                fade = rate // 33   # 30 ms: no click where a held chord is cut
                data[-fade:] *= np.linspace(1, 0, fade)[:, None]
                loop_args = ["--wav-loop-offset", "0"]
            write_wav(final, data * GAIN, rate)
        # Mono: half the decoding (the user's choice); effects and the engine keep their stereo placement.
        # The looping ones (the race's, the settings') are VADPCM: the mixer decodes them on the RSP, where ULC unpacks on the CPU
        # and waits for its RSP transform (the console's race spent 11 ms a frame on the music: plan row 41). The rest
        # stays ULC: all of it as VADPCM would not fit in 64 MB.
        codec = ["--wav-compress", "1"] if loop_args else ["--wav-compress", "ulc,quality=" + ULC_QUALITY]
        convert(final, os.path.join(out, "music"), codec + ["--wav-mono"] + RESAMPLE + loop_args)
        if track == BENCH_ULC_TRACK:   # the benchmark's comparison: its race's first minute as ULC, uNN.wav64
            data, rate = read_wav(final)
            short = os.path.join(work, "u%02d.wav" % track)
            write_wav(short, data[:rate * 60], rate)
            convert(short, os.path.join(out, "music"), ["--wav-compress", "ulc,quality=" + ULC_QUALITY, "--wav-mono"] + RESAMPLE)
        index.append(("M", "music/%s.wav64" % name, 1 if loop_args else 0, titles.get(track, name)))
        print("music", name, titles.get(track, ""), "loop" if loop_args else "")

    for command, title in used_effects():
        src = os.path.join(romdata, "effects", "e%s.wav" % command)
        if not os.path.exists(src):
            print("effect %s: not rendered (silent)" % command)
            continue
        data, rate = read_wav(src)
        # The announcer's loudest calls would still be 2 to 11 dB over full scale: those come down to fit.
        data = data * min(GAIN, 32767.0 / max(1.0, np.max(np.abs(data))))
        if np.max(np.abs(data[:, 0] - data[:, 1])) <= 1.0:
            data = data[:, 0]
        final = os.path.join(work, "e%s.wav" % command)
        write_wav(final, data, rate)
        convert(final, os.path.join(out, "sfx"), ["--wav-compress", "1"] + RESAMPLE)
        index.append(("S", "sfx/e%s.wav64" % command, 0, title))

    with open(os.path.join(out, "index.txt"), "w") as f:
        for kind, path, loops, title in index:
            f.write("%s\t%s\t%d\t%s\n" % (kind, path, loops, title))
    print("%d files" % len(index))


if __name__ == "__main__":
    main()
