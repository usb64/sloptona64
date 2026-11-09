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
