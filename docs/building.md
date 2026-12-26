# Building from your ROM set

Nothing from the game is in this repository. The audio, graphics and
course data are made from your own MAME ROM set at build time,
under `build/` (git-ignored). Never commit or share what it produces.

## How long it takes

About 10 minutes from the zip to the ROM on 4 cores (measured 23 December 2026: 12 min 15 s, of which 2 min went on the
arcade's trace for watch mode, since dropped), with the N64 toolchain installed: compiling the host tools 1 min, sound
1 min, the courses 1 min, `make game` 7 min (mostly the arcade program replayed for its attract, races and HUD). It needs
about 8 GB of disk. After that a change to the game's code builds in seconds.

## Which ROM set

The game is **`daytona93`** (Daytona USA Deluxe '93): upstream's native port,
which this port builds on, is verified against it.

MAME splits sets into a parent and its clones. In many MAME versions
`daytona93.zip` holds only the 10 files that differ from its parent
`daytona` (Revision A) and borrows everything else, including the sound
program, from `daytona.zip`. Merge the two into one archive (the importer
reads one):

```bash
mkdir -p ~/roms/merged && python3 tools/merge_romset.py ~/roms/daytona93.zip ~/roms/daytona.zip ~/roms/merged/daytona93.zip
```

A full `daytona93.zip` (40 files) holds everything already: link it as it is, no merging.

Older MAME `daytona93` sets carry Revision A's sound program
(`epr-16720`/`16721`) instead of `epr-16489`/`16490`. Upstream's importer
expects the latter; `patches/upstream/0001-daytona93-reva-sound.patch` adds
the option `M2_DAYTONA93_REVA_SOUND` that accepts the former (the program
upstream's native port based its sound work on).

## tiny3d

The renderer needs three changes to tiny3d's RSP program: a command for its
texture loads (`patches/tiny3d/0001-rdp-send.patch`, plan rows 71 and 167), the
triangles too small to see left out (`0002-small-triangles.patch`, row 102) and
the arcade's light on the cars' faces (`0003-face-light.patch`, row 133).
`0004-no-particles.patch` leaves its particle program, which the game never
uses, out of the library.
Apply them once, then build the library:

```bash
git -C extern/tiny3d apply "$PWD"/patches/tiny3d/*.patch
```

```bash
make -C extern/tiny3d
```

After pulling a change to those patches: `git -C extern/tiny3d checkout .`, then
both again.

## The second version: the Saturn's soundtrack too

```bash
make game game-saturn REGION=USA
```

builds `sloptona64.z64` and `sloptona64-saturn.z64`: the same program and files, the second with the music of the Saturn's
Daytona USA (1995, the USA disc) and a SOUNDTRACK row in the options menu. The disc image is looked for in `~/roms/saturn`
(`SATURN_DISC=` says otherwise, a folder or a file). `tools/saturn_disc.py` takes the 21 music tracks out of it, from a
`.cue` with its `.bin` files (one a track or one in all), a `.cue` with an `.iso` and `.wav` files, or the whole USA disc as
one `.bin` or `.iso` without a `.cue`; all of these were checked to give the same music. An `.iso` of the data track alone
holds none, and the tool says so. `tools/saturn_assets.py` converts 18 of them (docs/audio.md). The build stops if a ROM
is over 64 MB; this one is at 45.8.

## The same ROM as the builder's

The HTML builder's ROMs are these, byte for byte (a new release compares them by SHA-256). The game shows the commit it was built from, so
build at the release's tag (`git checkout` the tag, then `git submodule update --init --recursive` and the patches) to get the same bytes;
at any other commit at least those letters differ. The compiler matters as well: libdragon's toolchain with GCC 16.2.0.

## The profile

The game's hot files are compiled with counts of which branches races take, and its functions placed so that those a frame
uses do not evict each other from the instruction cache (plan rows 130, 131). Both are in the repository
(`tools/native/profile/*.gcda`, `tools/native/layout.txt`: counts and names of functions, nothing of the game's data) and used
by every build; `PROFILE=none` builds without. Nothing needs doing after a small change: a function that no longer matches is
compiled without its counts (the build says so in warnings: harmless). After a large one, make them again, in this order, with
ares patched by `tools/ares/cache-trace.patch` for the second half:

```bash
make game REGION=USA PROFILE=make && python3 tools/native/profile.py run sloptona64.z64
```

```bash
make game REGION=USA PROFILE=trace && python3 tools/native/profile.py sections build/sloptona64.map > /tmp/sections
```

Then a trace of each course (40 ticks from tick N; `ARES_CACHE_TRACE=FILE` names the file, the run ends with `TRACE END`): the
ROM set with `tools/test_opts.py ROM OUT settings=0 trace=N` and `course=0 script=1` (900), `course=1 spectator=1` (700),
`course=2 spectator=1` (1100). Last, the search, a few seeds of it, and the best one's lines into `layout.txt` under its first
line:

```bash
cc -O3 -march=native -o /tmp/layout tools/native/layout.c && /tmp/layout 60 1 /tmp/sections TRACE0 TRACE1 TRACE2 > /tmp/order
```

## What the ROM holds

`build/game/filesystem` has the converted files as they are, `build/game/packed` (hard links to them, but for the packed
ones; `filesystem-saturn` is the same with the Saturn's) as the ROM holds them: what is read whole
behind a loading screen (the Makefile's `PACK`: screens, scenery, cars' textures, skies, race data) goes through
libdragon's `mkasset` (LZ4) and is opened with `asset_fopen` or `asset_load`, which also take a plain file. Upstream's own
loaders do through `src/platform/packed_fopen.h`. Never packed: what a race reads as it goes (the vertices, `course*.vtx`
and `cars.vtx`; `cars.anm`; the sound) and `test.opt`, which `tools/test_opts.py` looks for in the ROM. A new file that a
screen loads goes into `PACK`.

| 24 December | Before | After |
| --- | --- | --- |
| Music | 21.1 MB | 13.6: the race songs' repeats stored once |
| Effects and voices | 7.1 MB | 4.2: mono, a sound for the left and the right stored once |
| Cars (shapes, textures) | 3.6 MB | 1.4: equal parts once, 20 bytes a pair of vertices (32 in memory), packed |
| Courses | 4.0 MB | 3.4: packed but for the vertices |
| Screens and HUD, both languages | 4.0 MB | 0.5: packed, equal pictures once (less memory too) |
| Race data, skies, the program, the rest | 5.5 MB | 4.3: packed (the program was) |
| **The ROM** (in MB of 1,048,576 bytes) | **43.2** | **26.2** (with the Saturn's music 63.5, then 46.6) |

On 25 December the courses' vertices went from 3.0 to 2.1 MB: a quad in 44 bytes, 64 in memory (`convert_cells.py`, `split`).
The ROMs are 25.4 and 45.8 MB since.

Left as they are: the program (libdragon's tighter compression would save about 0.3 MB for a slower power-on), the moving
scenery (43 KB of repeats in 1.3 MB), the menus' voices (ULC would save half a megabyte and sound worse), the music (packed
once more, by Huffman codes, 2% smaller, for the CPU to unpack while it races).

## Upstream's host build

In `extern/daytona-arcade-recomp` (its `extern/`, `roms/` and `build/` are
git-ignored upstream). The patches go in two parts, **with `m2segment` built between them**: patch 0017 moves the cars'
records, and the checks compiled into `m2segment` hold the arcade's layout, so after it `m2segment` does not compile.
The first five are those its exports need:

```bash
cd extern/daytona-arcade-recomp && git apply ../../patches/upstream/000[1-5]-*.patch
```

The second patch adds the camera's focus to `m2segment --trace-race` rows
(the intro's shots zoom; the attract follows them).

```bash
mkdir -p extern roms && ln -sfn ../../softfloat extern/softfloat && ln -sfn ~/roms/merged/daytona93.zip roms/daytona93.zip
```

```bash
git clone https://github.com/aaronsgiles/ymfm extern/ymfm && git -C extern/ymfm checkout 81aec25ccbb98f4873a255f7551ac4dadac59b4a
```

```bash
cmake -S . -B build -DM2_ROMSET=daytona93 -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_FLAGS=-DM2_DAYTONA93_REVA_SOUND && python3 scripts/recompile.py --set daytona93
```

This imports the set into `build/rom_cache/daytona93` and recompiles the
game, geometry and sound programs (SDL3 is not needed: only upstream's
windowed game uses it).

Then `m2segment`, which plays the arcade's program and exports what the scenes
need, built with clang and upstream's native port enabled (GCC rejects part of it):

```bash
cmake -S . -B build-clang -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DM2_ROMSET=daytona93 -DCMAKE_BUILD_TYPE=Release -DM2_DREAMCAST_NATIVE=ON -DCMAKE_CXX_FLAGS=-DM2_DAYTONA93_REVA_SOUND -DM2_GEN_ROOT=$PWD/build/gen && cmake --build build-clang --target m2segment
```

And the other patches, the game's own:

```bash
git apply ../../patches/upstream/{000[6-9],00[1-9]}*.patch
```

To build `m2segment` again later, do it in another clone of upstream with the first five patches only.

## Audio

```bash
make -C tools/render_audio
```

```bash
mkdir -p build/romdata/music build/romdata/effects
```

```bash
tools/render_audio/render_audio extern/daytona-arcade-recomp/build/rom_cache/daytona93 build/romdata/music --seconds 900
```

```bash
tools/render_audio/render_audio extern/daytona-arcade-recomp/build/rom_cache/daytona93 build/romdata/effects --effects
```

`render_audio` links a copy of upstream's MultiPCM without its 16-bit output
clamp (`multipcm_unclamped.cpp`, made by its Makefile) and writes 12 dB down:
docs/audio.md, Known differences. `make game` then converts the renders
(`tools/soundtest_assets.py`, through `tools/music_loops.py` for the four race
pieces, and audioconv64) into `build/soundtest/filesystem`, half a minute on four
cores, and stores what the race pieces repeat once (`tools/music_repeats.py`, into
`build/repeats`: `tNN.wav64` and its jumps, `tNN.jmp`). `ULC_QUALITY` (default 85) in the
environment sets the short pieces' quality. To convert again, delete
`build/soundtest/filesystem/index.txt` first. The whole songs as they will be played, to listen to on a PC:
`build/romdata/repeats-work/tNN/tNN-played.wav`.

## Scene

The renderer's data come from upstream's `m2segment` (above, "Upstream's host
build"). `make game` runs it for what the game's scenes need (each course's cells
and video tables, the sky panoramas, the attract loop's trace, objects and
tile RAM, all under `build/romdata/export`) and converts the result into
`build/game/filesystem`. The arcade draws a frame with the view of the frame
before (checked against camera cuts and model switches): the recordings keep
that.

## Native gameplay

The game itself is upstream's native C reimplementation (platform/dreamcast-native),
bit-exact to the arcade. Its gameplay packs and generated headers come from the
steps `rom_packs` and `rom_headers` of upstream's asset recipe
(`platform/dreamcast-native/recipes/build_assets.sh`), run here directly:

```bash
cd extern/daytona-arcade-recomp/platform/dreamcast-native && R=../../build/rom_cache/daytona93 N=../../../../build/romdata/native && mkdir -p $N/packs && python3 tools/prepare_drive.py $R $N/packs/drive.dnd && python3 tools/prepare_contact.py $R 0 $N/packs/course0.dnc && python3 tools/prepare_road.py $R 0 $N/packs/course0.dnr && for r in 0 1 2 3 4 5 6 7; do python3 tools/prepare_path.py $R 0 $r $N/packs/course0-route$r.dnp; done && python3 tools/prepare_visibility.py $R 0 ../../../../build/romdata/export/cells240 $N/packs/scenery.dnv
```

and the headers as `rom_headers` makes them, into `build/romdata/native/headers/`
(intro, podium-data, race-start-data, record-data, intent-data, result-data,
name). Every pack and header matches upstream's `recipes/expected.sha256`.

The headers hold tables of the arcade's numbers. No source is compiled with them:
`tools/native/arcade_tables.py` writes each header with its tables only declared
(`build/tables/`), and the tables themselves into one file for the race's and one
for the game's (`race_tables.c`, `game_tables.c`), compiled apart. So everything
in the program that comes from the ROM set is in those two objects.

The packs are little-endian structs read straight into memory;
`tools/native/convert_packs.py` swaps every scalar for the N64, taking the
structs' layouts from the DWARF of `tools/native/pack_types.c` compiled for
the N64's ABI (needs `pip install pyelftools`). `patches/upstream/0004-big-endian-packs.patch` lets upstream's
loaders read them (`NM_PACK_LOW_BYTE=0`).

`make racetest` builds a ROM that runs upstream's headless race driver
(`tests/trace_race_native.c`, unmodified: 40 cars, Beginner, `gas` mode, 3000
ticks) and prints the FNV-1a hash of the trace it writes. The same hash of
the host's trace of that run must be equal; it is (51,192,146 bytes,
8619a63dc931b76e).

### The HUD

The race HUD's art comes from upstream's `tools/prepare_hud.py`, as the recipe
step `hud` runs it, from four HUD traces of scripted races (`m2segment ...
--inputs recipes/inputs/inputs-finish-fast.txt --trace-hud DIR 250`, and the
Advanced and Expert time-outs and the Expert finish; the recipe's `trace_hud*`
steps), written to `build/romdata/native/hud`. Its sheets and palette match
upstream's `recipes/expected.sha256`.

That art is the JPN board's. `make game` packs two countries' (below, `REGION`), each
in `build/romdata/export/COUNTRY/hud`: a fifth HUD trace of the fast race with
that country's EEPROM, then `tools/native/prepare_hud_region.py`, upstream's
tool with the program's entries for that country (the TRAFFIC label, the
REVERSE message, and for USA the mph unit; `game/hud.c` shows the speed in mph).
It makes the other three traces itself too (the course maps'). The packing
takes seconds: upstream's cut of each sprite into rectangles, for the
Dreamcast, took twenty minutes and is left out (23 December 2026).

### Advanced and Expert

Their packs are made the same way, with the course number (2: Advanced, 1:
Expert) and their own cells for the visibility pack:

```bash
cd extern/daytona-arcade-recomp/platform/dreamcast-native && R=../../build/rom_cache/daytona93 P=../../../../build/romdata/native/packs && for c in 2 1; do python3 tools/prepare_contact.py $R $c $P/course$c.dnc && python3 tools/prepare_road.py $R $c $P/course$c.dnr && for r in 0 1 2 3 4 5 6 7; do python3 tools/prepare_path.py $R $c $r $P/course$c-route$r.dnp; done && python3 tools/prepare_visibility.py $R $c ../../../../build/romdata/export/cells$c $P/course$c.dnv; done
```

(`make build/romdata/export/cells2/manifest.json build/romdata/export/cells1/manifest.json`
first). `make game` exports and converts their scenery, palettes, skies and
attract camera paths itself. The renderer keeps only the cells in view and
those seen lately in memory, reading the rest from the ROM as they come into
view (src/render/render.c, `cell_load`).

### Watch mode

`tools/test_opts.py sloptona64.z64 OUT course=0 script=1` (docs/testing.md,
test switches: no attract, the race again and again) replays the decoded controls of a
scripted Beginner race through the simulation: `tools/native/watch_race.txt`, 8 laps to 2nd place. `make game` turns it
into controls (`tools/native/race_script.py`); no ROM data goes into it.

Its first 3,200 ticks are the arcade's own race (upstream's `inputs-finish-fast.txt`), so the benchmark, which uses the
first 2,300, drives as it always did. The rest was searched with the game's own maths: the arcade's race is exact only
with the arcade's tables, and since the game went to the FPU (plan row 53) it left the road after lap 3 (fixed 23
December 2026). A change to the simulation's results needs a new search: upstream's `tests/drive_race_native.c` built with
`-DNM_NATIVE_MATH` and `nm_native_math_init` called after `nm_drive_load`, its `--replay` cut off at the tick to search
from (about a minute).

### Attract, title and select

After the boot menu (or at once, with DIRECT BOOT) comes the arcade's flow: the attract, as the arcade loops it
over the three courses in its order (Beginner, Advanced, Expert): each
course's cinematic, its ranking table (the course's saved records) and its
V.R. demo race, then the title. They run live, as the arcade runs them
(since 19 December; they were recordings, about 9 MB of the ROM): upstream's
attract scene (`include/intro_scene.h`, `nm_intro_scene_step`, each course's
stages from the podium header's `nm_attract_courses`) and its V.R. demo
(`include/vr_demo.h`), on the race's packs and cars (`race_attract_start`,
`game/race.c`), drawn by `race_frame`. The arcade's attract trace
(`m2segment --trace-race --trace-attract` to frame 9400, and per course
`--trace-objects` and `--dump-2d` over its frames) still gives the camera
path (`tools/scene/camera_path.py`, CAM4,
`build/romdata/export/attract/intro{0,1,2}.cam`, not in the ROM), from which
`convert_cells.py` takes the views that decide a face's lit side. The live
camera matches that path (ares, 19 December: the eye within 0.01 units, the
same focus). Which scenery is drawn from how far away (plan row 154), which without the
depth buffer, and in what order (row 117), is worked out in the same step, from whole races
driven on this PC (`tools/native/autopilot_race.c`, `tools/scene/draw_order.c`, built by `make`
with the host's gcc and its OpenMP): about six minutes for the three courses on
four cores. For Beginner also what is hidden from each square of the course (row 181). `tools/scene/convert_overhead.py` makes `courseN.ovr` from the
same cells: the tunnels, bridges and trees round the road, where the
weathers' rain, snow and leaves fall or do not. The 2D layer over them is
upstream's port of the arcade's writers (`include/attract_2d.h`: the
footer, the ranking's lines, the demo's text), set to free play (PUSH START
BUTTON), its characters from upstream's `prepare_attract_2d.py`
(`tools/scene/convert_attract_2d.py`). After a game the loop goes on from
the course raced. The test switch `attract=N` starts it on course N (0 Beginner,
1 Expert, 2 Advanced).
START or A in the attract or the title goes to the arcade's course select,
transmission select and GENTLEMEN START YOUR ENGINES screens (upstream's
select logic, `include/select.h`, with its timers and announcer calls), then the
race, which returns to the attract a few seconds after its finish.

The arcade's COUNTRY setting (test mode > GAME ASSIGNMENTS) is the options menu's LANGUAGE:
INTERNATIONAL is the build's `REGION` (`USA`, the default, or `EXPORT`), JAPANESE the JPN board, and one ROM
holds both (about 1 MB more). What differs: the select screens' art, captured from arcade runs with
that setting in the board's EEPROM, the attract demo's text, two of the race's voices, the HUD (above, The HUD)
and its mph or km/h. The first build makes both countries' captures, so it takes some minutes longer than it did.

`make game` exports the 2D art itself:
- the title (`m2segment ... 3120 --export-native-2d`, as upstream's recipe
  step `export_ui`), converted by `tools/scene/convert_title.py`, which also
  reads the logo's slide-in from the program image;
- the select screens (`m2segment --export-native-select` on three runs through
  them, upstream's `race_to_end.txt`, `course_advanced.txt` and
  `course_expert.txt`), converted by `tools/scene/convert_select.py`.

- the results and the podium's screen (upstream's `--export-result-label-colors`,
  `--export-name-label-colors`, `--export-native-result-models` and the staff
  photo's `--export-native-objects 288cb94`), converted by
  `tools/scene/convert_results.py`, which reads the tile art through upstream's
  own `prepare_result_labels.py` and `prepare_podium_screen.py`.

They are reduced to the N64's scale at build time (RGBA5551) and copied 1:1 by
the RDP at 320x240, stretched to the picture at the other resolutions
(`game/screen2d.c`).

After the finish: a top-three finish shows the arcade's victory
lap (the field on the course, the banner over it; START skips it), the podium's
screen (the staff photo, PRESENTED BY SEGA AM2), then the results on its background; otherwise the results come
over the race. The results are upstream's (`code/gameplay/results.c`): the
labels slide in, the rank is announced, then GAME OVER and its flying letters
(3D quads drawn by the RDP). A time trial that takes none of its course's
16 places shows GAME OVER alone; head to head has neither victory lap nor initials. A time in the course's top six (a time trial's in its
16) then asks for initials: the name entry (upstream's `name_scene.c` and `include/name_entry.h`;
its 3D letter ring as flat-shaded models, lit as upstream lights them; the
art and models from `--export-native-name-models`, converted by
`tools/scene/convert_name.py`, the layout header by upstream's
`prepare_models.py`). The records, the time trial's own tables, the settings, both
players' controls and the picture's size and place (RESIZE SCREEN) are saved on the cartridge's 16 kbit EEPROM
(`game/save.c`, each block in two copies written in turn, so that a save cut by
the power leaves the last one whole; tested on the PC by `tools/save_test.c`; the
ROM header asks for the EEPROM, flash carts provide it). Then the
attract.

At the finish line the arcade's GOAL flies in (upstream's finish actor,
`include/finish_actor.h`, already part of the race's state; its four letters
from `--export-native-finish-models`, drawn as the GAME OVER letters are,
`game/quad3d.c`).

The transmission screen's two turning cars are the arcade's own: every object
it draws there is traced (`m2segment --trace-objects`, frames 1700..1730 of
`race_to_end.txt`), with the video tables of that moment for their colours, and
`tools/scene/convert_select_cars.py` keeps each part's pose in its car's frame;
the game turns the cars with the select's spin. The switches `flow=1 finish=2` fake a finish
(2nd, the podium; `finish=40` is 40th) at tick 300, with a record (the name entry follows); `results_hold=1` stops the
results with GAME OVER at rest.

`flow=1500` runs the flow without a pad: START on the title after two seconds, a course and manual in the select, the race (throttle
held) cut after 1500 ticks, and round again with the next course (`docs/testing.md`, "Every screen in one run").
