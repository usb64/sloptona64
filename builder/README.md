# The HTML builder

One HTML file that makes `sloptona64.z64` or `sloptona64-saturn.z64` in a browser, from the visitor's own `daytona93.zip` (and, for
the second, a disc image of the Saturn game, USA or Europe). It needs no server and no network: open it from the disk. The ROM is the
Makefile's, byte for byte.

**It is not made again with every change of the game.** A new builder is made when a release is wanted, by one command (below, "A new
release"), and goes out with that release.

**What it asks of a computer:** two processor cores, 4 GB of memory, a current Chrome, Edge or Firefox. More cores and memory make it
faster; the page looks at both and builds accordingly.

## How it works

`page.py` puts together, in one file:

- `web/index.html`, `web/inputs.js` (opens archives, checks the set and the disc), `web/app.js` (the build: hands out steps to
  workers, shows how it goes, offers the ROM) and `web/show.js` (the car on the road, the music and the calls);
- the *kit*, packed: Python with NumPy and Pillow (Pyodide), the converters (`scripts.py`), the programs that run the arcade's
  and pack the N64's files (WebAssembly), and the game's program with the arcade's tables left blank;
- `recipe.py`'s steps: what `docs/building.md` and the Makefile do, a step at a time, each with what it needs and what it leaves.
  One run of the arcade's program serves every step that would have played the same frames (`patch_up.py`, `--and`).

**Archives.** `web/inputs.js` reads `.zip` files with the browser's own inflate. `.7z`, `.rar` and zips packed in rarer ways go to
libarchive (`unpack/unpack.c`, `unpack.sh`, `web/unpack.js`) in a worker of its own. Archives in archives are opened too. Either file box takes
either file, or both at once; what is given while others are being checked waits its turn (`take`, `web/app.js`).

Each worker (`web/worker.js`) runs one step at a time in a file system of its own, in memory; `web/shim.py` stands in for the
programs that the converters start.

**The program.** The Makefile keeps the tables made from the ROM set in objects of their own (`tools/native/arcade_tables.py`).
`program.py` blanks their bytes in the program it built; on the page `web/fill_program.py` writes them back in from the
visitor's set. The result is the same program.

**Worked out beforehand.** The drawing order of the scenery (`tools/scene/draw_order.c`, many minutes on every core) comes with the page:
`data/*.order`, by the scenery's hash, a list of face numbers, and which of Beginner's are hidden from where (a place given from a numbered face on). In the same way `data/loops.json` holds where the four race songs
loop and what they repeat (`loops.py`): finding that took 15 minutes a song and over a gigabyte of memory.

**The show.** The build's first steps are those whose results the show needs: `web/show.py` makes the car, the road and the trees of the
visitor's own files, for WebGL. The car's place on the road is the progress. The music and the calls are made from the
visitor's ROMs too; nothing of them is in the page. *Simple Builder*, at the bottom, turns the page into plain HTML: no show, none of
it made. The ROM is the same.

## Memory and speed

What the steps hand on is packed and goes straight from worker to worker; a file that a step does not read is passed over as its pack
is opened; long sounds are worked on a stretch at a time (`scripts.py`). The recordings of the arcade's races keep only
the fields that the converters read (`patch_up.py`, `sieve.hpp`: a race is 23 MB for 201), and of the attract's tile memory the scroll
registers alone: a converter that comes to read another field finds it missing until it is named there. The files of a native run
(`run_native.py`) hold everything: cut them the same way before `test/steps.mjs` compares the two.

`web/app.js` takes the computer's cores and memory from the browser (Firefox and Safari do not say how much memory: a careful guess
then) and has as many steps running as fit in both, on two thirds of the cores at most: `data/memory.json` holds the most that each step took, `data/times.json` how long.
A step that runs out of memory is started again, with fewer beside it from then on. **Low-memory mode** (a box under the files; ticked by itself
where the browser says 4 GB or less): one step at a time, the step that frees the most first, and a new worker after each one that grew.
`MEMORY=1 node test/page.mjs ...` lists the most that the browser took, by step; `TIMES=1` the times; `LOW=1` ticks the box.

## Safety

- The page's Content-Security-Policy allows its own script (by hash) and workers made from it, and nothing else: no request of
  any kind can leave it. `test/page.mjs` counts requests (0).
- The visitor's files are only read. Nothing is kept: no cookies, no storage.
- An archive cannot flood the page or write anywhere: names in it are compared and shown (as text, without control characters), never used
  as a path; links and folders are passed over; at most 5,000 files, 5 layers and 1 GB unpacked (3 with the disc) are opened, whatever it
  says of itself; a file longer than it says is refused; libarchive has 768 MB of memory, no file system, and is ended when it is done or
  silent for a minute. Locked, split, damaged and unknown archives are refused with the reason. `test/archives.mjs` tries all of it.
- It holds nothing converted from the ROM set or the disc: `test/audit.py` looks for shared runs of bytes; `program.py`
  blanks the tables and checks that filling them in gives the compiled program back.
- The licences of what it carries are at the bottom of the page (`notices.py`, from the repository's `NOTICES.txt`).

## A new release

With everything committed, and these set:

| Variable | What |
|---|---|
| `N64_INST`, `LIBDRAGON` | libdragon, installed; its source folder (`docs/building.md`) |
| `EM`, `EM_CONFIG` | Emscripten 7.0.5's folder, its configuration file |
| `PYODIDE` | the folder of Pyodide 314.0.8's files (`page.py`, `kit`, names them) |
| `ROMS`, `SPLIT` | the folder of the full `daytona93.zip`; of the split `daytona93.zip` and `daytona.zip` (the tests' alone) |
| `DISC` | the folder of the Saturn disc's `.cue` and `.bin` files |

    builder/release.sh

It builds both ROMs with the Makefile, makes the page from them, checks the page's ROMs against them by hash (both versions, and the
simple look with low memory), checks what the page holds, and leaves `build/builder/release/sloptona64-builder.html`. After a change
to how the race songs are made (`tools/music_*.py`): `release.sh --loops`. The release's tag goes on the commit it was run at: the ROMs show it.

By hand, a part at a time:

    builder/stage.sh && builder/wasm.sh          # upstream's runtime and libdragon's tools in WebAssembly
    python3 builder/program.py                   # the program without its tables (after make game)
    python3 builder/page.py build/builder/builder.html

## Tests

- `test/inputs.mjs`: the checks of the ROM set and the disc: good, split, wrong, damaged.
- `ROOT=DIR test/steps.mjs STEP...`: steps in Chromium, against `run_native.py DIR`'s files (the same recipe with the native programs).
- `test/page.mjs arcade OUT daytona93.zip`, `test/page.mjs saturn OUT daytona93.zip -- DISC...`: the whole page, to the download.
- `test/archives.mjs`: archives of every kind on the page, both files in any order and box, and archives made to do harm. Needs `7z`; `rar`
  if it is there. `ONLY=pattern`: some of it; `MORE=folder`: every file in it as well (libarchive's own test archives, say).
- `test/fail.mjs daytona93.zip`: a step that runs out of memory, one that fails, and starting again.
- `test/audit.py`: what the page holds. `test/shot.mjs`: pictures of it.
