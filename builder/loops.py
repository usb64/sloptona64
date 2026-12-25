#!/usr/bin/env python3
"""loops.py: where the four race songs loop and which passages repeat, into data/loops.json, from `make game`'s own files.

Finding them takes 15 minutes of each song and gigabytes; the page carries the answers (a few numbers a song) and plays only
as much of each as is kept. After a change to tools/music_loops.py, music_repeats.py or the songs' gain: again.
{"tNN": {"rate", "start", "lag" (samples: music_loops.py), "seconds" (to play), "removed": [[start, end, lag]...] (music_repeats.py)}}
"""
import json
import os
import pathlib
import struct
import sys
from concurrent.futures import ProcessPoolExecutor

REPO = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO / "tools"))


def one(name):
    import numpy as np
    import music_loops
    import music_repeats as r
    romdata = REPO / "build/romdata"
    data, rate = music_loops.read(str(romdata / "music" / f"{name}.wav"))
    start, lag, _ = music_loops.find_loop(data, rate)
    del data
    work = REPO / "build/builder/loops" / name
    os.makedirs(work, exist_ok=True)
    with open(REPO / "build/soundtest/filesystem/music" / f"{name}.wav64", "rb") as f:
        _, length, loop_len = struct.unpack(">3i", f.read(32)[8:20])
    x = r.raw(str(romdata / "soundtest-work" / f"{name}.wav"), str(work))        # as music_repeats.convert
    first = length - loop_len
    x = np.concatenate([x, x[first - (length - len(x)):first]])
    removed = r.repeats(x, r.raw(str(romdata / "music" / f"{name}.wav"), str(work)), loop_len, first)
    return name, {"rate": rate, "start": int(start), "lag": int(lag), "seconds": -(-(start + lag) // rate) + 2, "removed": [[int(v) for v in t] for t in removed]}


if __name__ == "__main__":
    with ProcessPoolExecutor(2) as pool:
        found = dict(pool.map(one, ("t03", "t04", "t05", "t06")))
    (REPO / "builder/data/loops.json").write_text(json.dumps(found) + "\n")
    print(json.dumps(found))
