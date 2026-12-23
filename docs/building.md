# Building from your ROM set

Nothing from the game is in this repository. The audio (and later the
graphics and course data) is made from your own MAME ROM set at build time,
under `build/daytonasaturn/` (git-ignored). Never commit or share what it produces.

## Which ROM set

The game is MAME's **`daytonas`** (Daytona USA with the Saturn adverts, a
later revision of Revision A). Everything comes from it: program, geometry,
sound, art and the adverts themselves. MAME calls it a clone of `daytona`; a merged
or non-split `daytonas.zip` holds all it needs. From a split set, merge it with its parent into one archive (the
importer reads one):

```bash
mkdir -p ~/roms/merged && python3 tools/merge_romset.py ~/roms/daytonas.zip ~/roms/daytona.zip ~/roms/merged/daytonas.zip
```

Until 23 December 2026 the port was built from `daytona93` (Deluxe '93), the
set upstream's native port is verified against.
`patches/upstream/0012-saturn-set.patch` moves upstream's tools to this
revision: the program's tables stand elsewhere and some moved from the program
to the main data; the geometry and texture ROMs hold the same models at the
same addresses. What the revision itself changes is listed at the end of this
page.

The comments of upstream's tools give this revision's program addresses; one written `93:x` is where it stood in
`daytona93`, its place here not worked out. Upstream's gameplay sources (`include/`, `code/`) still cite `daytona93`'s,
which they were written from.

A checkout already built from `daytona93`: apply only that patch (`git -C extern/daytona-arcade-recomp apply
"$PWD"/patches/upstream/0012-saturn-set.patch`), put the new set under `roms/`, then follow this page from the
`cmake` line of "Upstream's host build". Everything this build
makes goes under `build/daytonasaturn`; what an older checkout left in `build/` itself (`build/romdata`, 8 GB) is no
longer read.

## tiny3d

The renderer sends its texture loads through a command that
`patches/tiny3d/0001-rdp-send.patch` adds to tiny3d's RSP program (plan row
71). Apply it once, then build the library:

```bash
git -C extern/tiny3d apply "$PWD"/patches/tiny3d/*.patch
```

```bash
make -C extern/tiny3d
```

After pulling a change to that patch: `git -C extern/tiny3d checkout .`, then
both again.

## Upstream's host build

In `extern/daytona-arcade-recomp` (its `extern/`, `roms/` and `build/` are
git-ignored upstream):

```bash
cd extern/daytona-arcade-recomp && git apply ../../patches/upstream/*.patch
```

The second patch adds the camera's focus to `m2segment --trace-race` rows
(the intro's shots zoom; the attract follows them).

```bash
mkdir -p extern roms && ln -sfn ../../softfloat extern/softfloat && ln -sfn ~/roms/merged/daytonas.zip roms/daytonas.zip
```

```bash
git clone https://github.com/aaronsgiles/ymfm extern/ymfm && git -C extern/ymfm checkout 81aec25ccbb98f4873a255f7551ac4dadac59b4a
```

```bash
cmake -S . -B build -DM2_ROMSET=daytonas -DCMAKE_BUILD_TYPE=Release && python3 scripts/recompile.py --set daytonas
```

This imports the set into `build/rom_cache/daytonas` and recompiles the
game, geometry and sound programs (SDL3 is not needed: only upstream's
windowed game uses it).

## Audio

```bash
make -C tools/render_audio
```

```bash
mkdir -p build/daytonasaturn/romdata/music build/daytonasaturn/romdata/effects
```

```bash
tools/render_audio/render_audio extern/daytona-arcade-recomp/build/rom_cache/daytonas build/daytonasaturn/romdata/music --seconds 900
```

```bash
tools/render_audio/render_audio extern/daytona-arcade-recomp/build/rom_cache/daytonas build/daytonasaturn/romdata/effects --effects
```

`render_audio` links a copy of upstream's MultiPCM without its 16-bit output
clamp (`multipcm_unclamped.cpp`, made by its Makefile) and writes 12 dB down:
docs/audio.md, Known differences. `make game` then converts the renders
(`tools/soundtest_assets.py`, through `tools/music_loops.py` for the four race
pieces, and audioconv64) into `build/daytonasaturn/soundtest/filesystem`, about 2 minutes.
Its settings come from the environment: `SOUND_RATE` (default 32000) and
`ULC_QUALITY` (default 85). To convert again, delete
`build/daytonasaturn/soundtest/filesystem/index.txt` first. A 22,050 Hz ROM needs both the
conversion and the game at that rate:
`SOUND_RATE=22050 make build/daytonasaturn/soundtest/filesystem/index.txt`, then
`make game GAMEFLAGS=-DSOUND_RATE=22050`.

## Scene

The renderer's data come from upstream's `m2segment`, built with clang and
upstream's native port enabled (GCC rejects part of it):

```bash
cd extern/daytona-arcade-recomp && cmake -S . -B build-clang -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DM2_ROMSET=daytonas -DCMAKE_BUILD_TYPE=Release -DM2_DREAMCAST_NATIVE=ON -DM2_GEN_ROOT=$PWD/build/gen && cmake --build build-clang --target m2segment
```

Then `make game` runs it for what the game's scenes need (each course's cells
and video tables, the sky panoramas, the attract loop's trace, objects and
tile RAM, all under `build/daytonasaturn/romdata/export`) and converts the result into
`build/daytonasaturn/game/filesystem`. The arcade draws a frame with the view of the frame
before (checked against camera cuts and model switches): the recordings keep
that.

The board's settings (its EEPROM) come from upstream's `settings_eeprom.py`: the DELUXE
cabinet, country JPN for all but the region's own art, free play for the HUD, and
the board's own Saturn adverts off, so the attract's frames stand where the Makefile
expects them. That set's factory settings are another cabinet, whose colours are brighter.

## Native gameplay

The game itself is upstream's native C reimplementation (platform/dreamcast-native).
`make game` makes its gameplay packs and generated headers with
`tools/native/build_native.sh` (the steps `rom_packs` and `rom_headers` of
upstream's asset recipe) into `build/daytonasaturn/romdata/native`.

The packs are little-endian structs read straight into memory;
`tools/native/convert_packs.py` swaps every scalar for the N64, taking the
structs' layouts from the DWARF of `tools/native/pack_types.c` compiled for
the N64's ABI (needs `pip install pyelftools`). `patches/upstream/0004-big-endian-packs.patch` lets upstream's
loaders read them (`NM_PACK_LOW_BYTE=0`).

`make racetest` builds a ROM that runs upstream's headless race driver
(`tests/trace_race_native.c`, unmodified: 40 cars, Beginner, `gas` mode, 3000
ticks) and prints the FNV-1a hash of the trace it writes. The same hash of
the host's trace of that run must be equal; it is (51,186,234 bytes,
c88f6089c21ed8d8).

### The HUD

The race HUD's art comes from HUD traces of scripted races (`m2segment ...
--inputs tools/native/hud_race.txt --trace-hud DIR 250`, the
Advanced and Expert time-outs, and Expert with the player put three laps ahead, `--hud-lead`, for the map's second
marker), then
`tools/native/prepare_hud_region.py`, upstream's `prepare_hud.py`
with the program's entries for the build's country (the TRAFFIC label, the
REVERSE message, and for USA the mph unit; `game/hud.c` shows the speed in mph).
`make game` runs it all, into `build/daytonasaturn/romdata/export/REGION/hud`. The
packing takes about twenty minutes.

### Advanced and Expert

`make game` exports and converts their scenery, palettes, skies and
attract camera paths as Beginner's. The renderer keeps only the cells in view and
those seen lately in memory, reading the rest from the ROM as they come into
view (src/render/render.c, `cell_load`).

### Watch mode

`tools/test_opts.py sloptona64.z64 OUT course=0 script=1` (docs/testing.md,
test switches: no attract, the race again and again) replays the decoded controls of a
scripted race through the simulation: `tools/native/watch_race.txt`, 8 laps of Beginner to 1st
place, found by upstream's `tests/drive_race_native.c` (its header has the options) on the simulation with the game's
own maths (`-DNM_NATIVE_MATH`; a race found with the arcade's tables hits a wall in lap 3), and
turned into controls by `tools/native/race_script.py` in `make game`. The recordings upstream made on the '93
revision do not fit the Saturn one (its rolling start begins elsewhere), and a blind replay on the arcade program
drifts from ours at the first touch of another car: the HUD's captures only need a race, not that one.

### Attract, title and select

The game boots into the arcade's flow: the attract, as the arcade loops it
over the three courses in its order (Beginner, Advanced, Expert): each
course's cinematic, its ranking table (the course's saved records) and its
V.R. demo race, then the title. They run live, as the arcade runs them
(since 19 December; they were recordings, about 9 MB of the ROM): upstream's
attract scene (`include/intro_scene.h`, `nm_intro_scene_step`, each course's
stages from the podium header's `nm_attract_courses`) and its V.R. demo
(`include/vr_demo.h`), on the race's packs and cars (`race_attract_start`,
`game/race.c`), drawn by `race_frame`. The arcade's attract trace
(`m2segment --trace-race --trace-attract` to frame 9408, and per course
`--trace-objects` and `--dump-2d` over its frames) still gives the camera
path (`tools/scene/camera_path.py`, CAM4,
`build/daytonasaturn/romdata/export/attract/intro{0,1,2}.cam`, not in the ROM), from which
`convert_cells.py` takes the views that decide a face's lit side. The live
camera matches that path (ares, 19 December: the eye within 0.01 units, the
same focus). The 2D layer over them is
upstream's port of the arcade's writers (`include/attract_2d.h`: the
footer, the ranking's lines, the demo's text), set to free play (PUSH START
BUTTON), its characters from upstream's `prepare_attract_2d.py`
(`tools/scene/convert_attract_2d.py`). After a game the loop goes on from
the course raced. `DEMOFLAGS=-DGAME_ATTRACT_COURSE=N` starts it on course N.
START or A in the attract or the title goes to the arcade's course select,
transmission select and GENTLEMEN START YOUR ENGINES screens (upstream's
select logic, `include/select.h`, with its timers and announcer calls), then the
race, which returns to the attract a few seconds after its finish.

The arcade's COUNTRY setting (test mode > GAME ASSIGNMENTS) is a build setting:
`make game REGION=USA` (or `EXPORT`; the default `JPN` is the factory value and
the arcade this port was made from). It selects the select screens' art,
captured from arcade runs with that setting in the board's EEPROM, the attract
demo's text, the race's country voices and the HUD (above, The HUD).

`make game` exports the 2D art itself:
- the title (`m2segment ... 3124 --export-native-2d`, as upstream's recipe
  step `export_ui`), converted by `tools/scene/convert_title.py`, which also
  reads the logo's slide-in from the program image;
- the select screens (`m2segment --export-native-select` on three runs through
  them, upstream's `race_to_end.txt`, `course_advanced.txt` and
  `course_expert.txt`), converted by `tools/scene/convert_select.py`.

- the results and the podium's screen (upstream's `--export-result-label-colors`,
  `--export-name-label-colors`, `--export-native-result-models` and the staff
  photo's `--export-native-objects 2844e20`), converted by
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
(3D quads drawn by the RDP). A time in the course's top six then asks for
initials: the name entry (upstream's `name_scene.c` and `include/name_entry.h`;
its 3D letter ring as flat-shaded models, lit as upstream lights them; the
art and models from `--export-native-name-models`, converted by
`tools/scene/convert_name.py`, the layout header by upstream's
`prepare_models.py`). The records are saved on the cartridge's 16 kbit EEPROM
(`game/save.c`; the ROM header asks for it, flash carts provide it). Then the
attract.

At the finish line the arcade's GOAL flies in (upstream's finish actor,
`include/finish_actor.h`, already part of the race's state; its four letters
from `--export-native-finish-models`, drawn as the GAME OVER letters are,
`game/quad3d.c`).

The transmission screen's two turning cars are the arcade's own: every object
it draws there is traced (`m2segment --trace-objects`, frames 1700..1730 of
`race_to_end.txt`), with the video tables of that moment for their colours, and
`tools/scene/convert_select_cars.py` keeps each part's pose in its car's frame;
the game turns the cars with the select's spin. `DEMOFLAGS="-DGAME_SELECT_ONLY -DGAME_FLOW_TEST -DGAME_RESULTS_TEST=1"`
fakes a finish (rank from 0: 1 is 2nd, the podium; 39 is 40th) at tick 300,
with a record (the name entry follows); `-DGAME_RESULTS_HOLD` stops the
results with GAME OVER at rest.

`make sloptona64-demo.z64 DEMOFLAGS=-DGAME_FLOW_TEST` runs the flow without a
pad: START on the title after two seconds, Advanced and manual in the select,
the race (throttle held) cut after 1500 ticks, and round again.

### The Saturn adverts

After a V.R. demo race the arcade can show an advert for the Saturn version, COMING SOON or
AVAILABLE NOW (its test mode's PROMOTE SATURN). The settings screen's SATURN ADS turns them on (off by default).
`tools/scene/convert_adverts.py` reads the program's scripts (table 0x23b1c8: each
step's wait, blocks, scroll and sound) and the art they place from the main
data, and writes a T2D1 file for each (`advert1.t2d`, `advert2.t2d`; `--sheet` writes a
PNG of the pages). `game/advert.c` plays them: the demo runs on for 705 more
ticks under them, as the arcade's does.

### What the Saturn revision changes

Against Deluxe '93, as the port was built before: new camera moves in the intros, longer spins from
lap 5, the rolling start in top gear and from further back, the race's HUD (larger position digits without ST/ND/RD/TH, plain lap
digits, the radar and the map 16 lines lower), one more spoken line, four more secret initials (KOS, P.P, LGA, SKH), the pit box's position,
the passing sounds' sides the other way round, the revolving sign on Beginner turning the other way, and the lap
labels' art.
