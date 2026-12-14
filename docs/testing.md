# Testing

Real hardware is the reference. ares is the emulator used during development,
because it models the VR4300's FPU exceptions (which this port depends on,
see `src/platform/fpu_ieee.h`) and runs libdragon's RSP microcode at low level.

## ares, headless

`tools/run-ares.sh ROM --until TEXT --timeout SECONDS [--shot FILE.png]` runs
a ROM under Xvfb, prints what it logs through IS-Viewer, and exits 0 once TEXT
appears. `make check` runs the self-test this way.

`--shots TEXT PREFIX` takes a screenshot `PREFIX-WORD.png` after every new log
line holding TEXT (WORD: the line's last word, then `-COUNT` if that name was taken), `ARES_SHOT_DELAY` seconds after
it: many shots in one run. With `make game GAMEFLAGS="-DGAME_ATTRACT_SWEEP=50"`
(and `-DGAME_ATTRACT_SWEEP_FROM=N` to start later) the attract's first cinematic
holds every 50th frame for 2 s and logs `GAME attract hold INDEX`, so
`--shots "GAME attract hold" DIR/n` shoots the cinematic frame by frame
(`-DGAME_ATTRACT_HOLD=N` holds one). Index i is the arcade's frame 181 + i
(`m2segment ... --dump-frames`, BGR).

ares needs a current build (the Ubuntu 24.04 package has no N64 core). On a
system without SDL3, `tools/ares/ares-no-sdl3.patch` (with
`tools/ares/sdl_null.hpp` copied to `ruby/audio/`) builds ares with silent audio
and no host input, which is all the test runs need:

```bash
git clone https://github.com/ares-emulator/ares && cd ares
```

```bash
git apply ../sloptona64/tools/ares/ares-no-sdl3.patch && cp ../sloptona64/tools/ares/sdl_null.hpp ruby/audio/
```

```bash
cmake -S . -B build -G Ninja -DARES_CORES=n64 -DCMAKE_BUILD_TYPE=Release && ninja -C build
```

Then `ARES=$PWD/build/rundir/bin/ares make -C ../sloptona64 check`. Build packages on
Ubuntu 24.04: `libgtk-3-dev mesa-vulkan-drivers libgl-dev libglx-dev
libx11-dev libxrandr-dev libudev-dev libasound2-dev libpulse-dev
imagemagick x11-utils`. `tools/run-ares.sh` passes
`Developer/HomebrewMode=true Audio/Mute=true`, the names a fresh install of
that commit knows. ares refuses a name it does not know ("Invalid setting"),
so an ares with an older settings file needs
`ARES_SETTINGS="General/HomebrewMode=true Audio/Driver=None"`. Tested
with ares `dd73766` (6 November 2026), Mesa's software Vulkan driver for
paraLLEl-RDP.

For playtesting on a desktop, any accurate low-level emulator works (ares,
simple64, gopher64); high-level (HLE) emulators do not run tiny3d's
microcode.

## On hardware

Copy `sloptona64-selftest.z64` to a flash cartridge (SummerCart64, EverDrive
64 X7/V3, 64drive) and boot it. The results are on screen. With
[UNFLoader](https://github.com/buu342/N64-UNFLoader) the same lines arrive
over USB:

```bash
UNFLoader -r sloptona64-selftest.z64 -d
```

Please report the full log, the console's region and whether an Expansion Pak
is fitted.
