# Building from your ROM set

Nothing from the game is in this repository. The audio (and later the
graphics and course data) is made from your own MAME ROM set at build time,
under `build/` (git-ignored). Never commit or share what it produces.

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

Older MAME `daytona93` sets carry Revision A's sound program
(`epr-16720`/`16721`) instead of `epr-16489`/`16490`. Upstream's importer
expects the latter; `patches/upstream/0001-daytona93-reva-sound.patch` adds
the option `M2_DAYTONA93_REVA_SOUND` that accepts the former (the program
upstream's native port based its sound work on).

## Upstream's host build

In `extern/daytona-arcade-recomp` (its `extern/`, `roms/` and `build/` are
git-ignored upstream):

```bash
cd extern/daytona-arcade-recomp && git apply ../../patches/upstream/0001-daytona93-reva-sound.patch ../../patches/upstream/0002-trace-camera-focus.patch
```

The second patch adds the camera's focus to `m2segment --trace-race` rows
(the intro's shots zoom; the scene viewer follows them).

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

## Audio

```bash
make -C tools/render_audio
```

```bash
tools/render_audio/render_audio extern/daytona-arcade-recomp/build/rom_cache/daytona93 build/romdata/music --seconds 900
```

```bash
tools/render_audio/render_audio extern/daytona-arcade-recomp/build/rom_cache/daytona93 build/romdata/effects --effects
```

Then `tools/music_loops.py` for the four race pieces (see docs/audio.md),
and audioconv64. These steps will become one make target.

## Scene

The renderer's data come from upstream's `m2segment`, built with clang and
upstream's native port enabled (GCC rejects part of it):

```bash
cd extern/daytona-arcade-recomp && cmake -S . -B build-clang -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DM2_ROMSET=daytona93 -DCMAKE_BUILD_TYPE=Release -DM2_DREAMCAST_NATIVE=ON -DCMAKE_CXX_FLAGS=-DM2_DAYTONA93_REVA_SOUND -DM2_GEN_DIR=$PWD/build/gen && cmake --build build-clang --target m2segment
```

Then `make sceneview` runs it for what the scene needs (the course's cells
and video tables, the sky panorama, the attract loop's trace and the intro's
tile RAM, all under `build/romdata/export`) and converts the result into
`build/scene/filesystem`. `make scenehold HOLD=N` holds the view of trace
frame N (the arcade shows it at frame N + 1: the geometry board draws the
view of the frame before, checked against camera cuts and model switches), for
comparisons.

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

The packs are little-endian structs read straight into memory;
`tools/native/convert_packs.py` swaps every scalar for the N64, taking the
structs' layouts from the DWARF of `tools/native/pack_types.c` compiled for
the N64's ABI. `patches/upstream/0004-big-endian-packs.patch` lets upstream's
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
