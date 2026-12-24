#!/usr/bin/env python3
"""The CD music of the Saturn's Daytona USA (1995) out of a disc image: one 44.1 kHz stereo WAV a track.

    saturn_disc.py IMAGE OUT_DIR

IMAGE, or the folder that holds it:
- a .cue with its .bin files, one a track or one for the disc;
- a .cue with an .iso for the data and the music as .wav files (.mp3, .flac and .ogg too, with ffmpeg);
- a single .bin or .iso of the whole disc without a .cue, when it is the USA disc: its tracks are known (USA_DISC).
An .iso that holds the data track alone has no music in it: CD music is not part of that format. That is said, with what
to use instead.

Writes OUT_DIR/s02.wav to s22.wav, named by the disc's tracks, each from its index 01 (the pause before it left out).
Outputs come from the disc: keep them out of git.
"""
import os
import re
import subprocess
import sys
import wave

RAW, FRAMES = 2352, 75   # bytes in a raw sector, sectors a second
# The USA disc's tracks: each one's sectors and, of those, the pause before its music (index 00).
USA_DISC = [(4061, 0), (688, 150), (4292, 150), (2611, 150), (2334, 150), (22352, 152), (19348, 152), (21213, 150), (21864, 150),
            (725, 152), (758, 152), (715, 152), (735, 152), (2652, 152), (2930, 152), (2873, 152), (2871, 150), (754, 150),
            (1886, 152), (19254, 150), (21193, 150), (21779, 150)]


def sectors(msf):
    m, s, f = (int(x) for x in msf.split(":"))
    return (m * 60 + s) * FRAMES + f


def read_cue(path):
    """[(number, mode, file, format, start sector of index 01 in the file, index 00 or None)], in the disc's order."""
    tracks, name, kind = [], None, None
    for line in open(path, encoding="utf-8-sig", errors="replace"):
        w = line.split()
        if not w:
            continue
        if w[0].upper() == "FILE":
            m = re.match(r'\s*FILE\s+(?:"([^"]+)"|(\S+))\s+(\S+)', line, re.I)
            if not m:
                sys.exit("%s: cannot read %r" % (path, line.strip()))
            name, kind = (m.group(1) or m.group(2)).replace("\\", "/").split("/")[-1], m.group(3).upper()
        elif w[0].upper() == "TRACK":
            tracks.append({"number": int(w[1]), "mode": w[2].upper(), "file": name, "format": kind, "index": {}})
        elif w[0].upper() == "INDEX":
            tracks[-1]["index"][int(w[1])] = sectors(w[2])
    return tracks


def find_file(folder, name):
    for f in os.listdir(folder):
        if f.lower() == name.lower():
            return os.path.join(folder, f)
    sys.exit("%s names %s, which is not beside it" % (folder, name))


def write_track(out, number, pcm):
    if not pcm or len(pcm) % 4:
        sys.exit("track %d: %d bytes of music: the image is cut short" % (number, len(pcm)))
    with wave.open(os.path.join(out, "s%02d.wav" % number), "wb") as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(44100)
        w.writeframes(pcm)


def decode(path):
    """A music file that is not raw sectors, as 44.1 kHz stereo."""
    if path.lower().endswith(".wav"):
        with wave.open(path) as w:
            if (w.getnchannels(), w.getsampwidth(), w.getframerate()) == (2, 2, 44100):
                return w.readframes(w.getnframes())
    try:
        return subprocess.run(["ffmpeg", "-v", "error", "-i", path, "-f", "s16le", "-ac", "2", "-ar", "44100", "-"],
                              check=True, capture_output=True).stdout
    except (OSError, subprocess.CalledProcessError) as e:
        sys.exit("%s: ffmpeg is needed to read it (%s)" % (path, e))


def from_cue(cue, out):
    folder, tracks = os.path.dirname(os.path.abspath(cue)), read_cue(cue)
    for t in tracks:
        if 1 not in t["index"]:
            sys.exit("%s: track %d has no INDEX 01" % (cue, t["number"]))
        t["size"] = RAW if t["mode"] == "AUDIO" else int(t["mode"].split("/")[1])
    # A file's tracks one after another: a sector's place in it depends on the sizes of those before it.
    at, last = 0, None
    for i, t in enumerate(tracks):
        first = t["index"].get(0, t["index"][1])
        if t["file"] != last:
            at, first_in_file, last = first * t["size"], first, t["file"]
        else:
            at += (first - first_in_file) * tracks[i - 1]["size"]
            first_in_file = first
        t["begin"], t["music"] = at, at + (t["index"][1] - first) * t["size"]
    done = 0
    for i, t in enumerate(tracks):
        if t["mode"] != "AUDIO":
            continue
        path = find_file(folder, t["file"])
        if t["format"] != "BINARY" and t["format"] != "MOTOROLA":
            write_track(out, t["number"], decode(path))
        else:
            following = tracks[i + 1] if i + 1 < len(tracks) and tracks[i + 1]["file"] == t["file"] else None
            with open(path, "rb") as f:
                f.seek(t["music"])
                pcm = f.read(following["begin"] - t["music"] if following else -1)
            if t["format"] == "MOTOROLA":   # its samples the other way round
                swapped = bytearray(pcm)
                swapped[0::2], swapped[1::2] = pcm[1::2], pcm[0::2]
                pcm = bytes(swapped)
            write_track(out, t["number"], pcm)
        done += 1
    return done


def from_whole(path, out):
    """A disc in one file without a .cue: the USA disc's own tracks, the data in raw or in 2048-byte sectors."""
    size, music = os.path.getsize(path), sum(n for n, _ in USA_DISC[1:]) * RAW
    for data in (RAW, 2048):
        if size == USA_DISC[0][0] * data + music:
            break
    else:
        if size % 2048 == 0 and size < music:
            sys.exit("%s: this .iso holds the disc's data track only. CD music is not part of an .iso, so there is none in it "
                     "to extract. Use the .cue with its .bin files, or an .iso of the whole disc (about %d MB)."
                     % (path, (USA_DISC[0][0] * RAW + music) >> 20))
        sys.exit("%s: not the USA disc in one piece (%d bytes), and no .cue beside it says where its tracks are." % (path, size))
    with open(path, "rb") as f:
        at = USA_DISC[0][0] * data
        for number, (count, pause) in enumerate(USA_DISC[1:], 2):
            f.seek(at + pause * RAW)
            write_track(out, number, f.read((count - pause) * RAW))
            at += count * RAW
    return len(USA_DISC) - 1


def extract(image, out):
    if os.path.isdir(image):
        found = sorted(os.path.join(d, f) for d, _, fs in os.walk(image) for f in fs)
        pick = [f for f in found if f.lower().endswith(".cue")] or [f for f in found if f.lower().endswith((".iso", ".bin", ".img"))]
        if not pick:
            sys.exit("%s: no .cue, .iso or .bin in it" % image)
        image = pick[0]
    elif not image.lower().endswith(".cue"):   # the image itself given: its .cue, when there is one
        beside = os.path.splitext(image)[0] + ".cue"
        image = beside if os.path.exists(beside) else image
    if not os.path.exists(image):
        sys.exit("%s: not there" % image)
    os.makedirs(out, exist_ok=True)
    return from_cue(image, out) if image.lower().endswith(".cue") else from_whole(image, out)


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    print("%d tracks of music" % extract(sys.argv[1], sys.argv[2]))
