# Testing

Real hardware is the reference. ares is the emulator used during development,
because it models the VR4300's FPU exceptions (which this port depends on,
see `src/platform/fpu_ieee.h`) and runs libdragon's RSP microcode at low level.

## ares, headless

### Test switches: set at run time, no rebuild

Test settings are runtime switches, not compile flags (the author's rule, 16
December 2026): add a new one the same way. The ROM's filesystem holds
`test.opt` (all switches off); `tools/test_opts.py ROM OUT name=value ...`
copies a built ROM with the switches set, in a second. The game reads them at
boot (`game/testopt.h` lists them; `testopt("name", default)` reads one) and
logs `TESTOPT ...`. For example, the scripted Beginner race measured with one
texture in the scenery:

```bash
python3 -I tools/test_opts.py sloptona64.z64 /tmp/t.z64 course=0 script=1 throttle=1 one_texture=2
```

A race in weather: add `weather=N` (1 night, 2 snow, 3 rain, 4 autumn: the options menu's row, over what the EEPROM
holds); with `freeze=700` the frame on Beginner shows it (the headlights and the moon, the snow, the rain's fog).
`settings=0` skips the boot menu (no pad in ares). `time_trial=1`: the time trial (the player alone, plan rows 62, 150), with `autopilot=1` driven by the computer to its results; `tornado=2` (or 3, 4, ...: another way each) with `weather=3`: a tornado two seconds after GO, 200 units ahead (row 152); `select=1`: the course select, every time. `resolution=N`: the picture's size (0 low, 1 normal, 2 high,
3 arcade, 4 potato; plan rows 81, 86, 103), on every screen but the settings. `superspeed=N`: every car at
one and a half times (1), twice (2) or four times (3) the pace, 4 Chaos (plan row 90); `reset=N`: Z+START's full reset after N polls of
the pads, over and over (-1: as a race loads); `music_set=N`: the MUSIC row (0 on, 1 not in the menu, 2 off); `spectator=1`: Spectator mode, with `watch=N` the picture on the car N places ahead; `benchmark=1`: the options menu's benchmark, whole (`docs/hardware.md` §4; `GAME benchmark shown` in the log at its results screen), `benchmark=N`: N seconds of each course; `multiplayer=1`: two drivers (plan row 116), with `autopilot=1` both driven by the computer, for a whole race without pads (and `time_trial=1`: head to head); `fps=1`: the FPS counter; `debug=1`: L opens the report; `unfiltered=1`, `effects_off=1`, `japanese=1`, `direct_boot=1`, `stock=1`, `saturn=1` (`sloptona64-saturn.z64` only): the menu's other rows (plan rows 119 to 128); `menu=N`: the options menu from the start, at its row N (from 1), `menu_push=N` with A pushed there N times, so `menu=6 menu_push=1` is CHANGE CONTROLS (`controls_row=N`: at that row), `menu=10 menu_push=1` RESIZE SCREEN and `menu=14 menu_push=1` (15 in the Saturn version, which has one more row before it) the sound test (`sound=N`: number N played); `small_tri=1`: the triangles under a pixel drawn too; `cpu_light=1`: the cars' faces lit by the CPU, as before plan row 133; `whole_ground=1`: the panorama's ground all the way down (row 134); `engine_vol=N`: the engines 0 normal, 1 low, 2 off; `course=0 throttle=1 superspeed=2 freeze=650` shows the player's car in the air. `music=3`: Pounding Pavement (0 to 2: the courses' own). `coast=0`: every
opponent on the arcade's full AI (plan row 91; 1, the default: the far ones coast). `near_cars=0`: the opponents' detail as before plan row 79. `objects_last=1`: the cars after the scenery, as
before plan row 76. `rain_fog=1`: rain's fog as the two sheets it was (2: none; row 87). `freeze=T` without `course` holds
the attract at its tick T (Beginner's first: the arcade's frame T + 185, `m2segment --dump-frames`).

Two runs at once need two displays (`ARES_DISPLAY=:97` and `:98`); on four
cores each then runs at about two thirds of its speed alone. The renderer's own
compile flags are `RENDERFLAGS`, not `GAMEFLAGS` (`GAMEFLAGS` reaches only
`game/`): one more reason to use switches. Older checks still use
`GAMEFLAGS`/`DEMOFLAGS` macros (below); convert one when it is next needed.

`tools/run-ares.sh ROM --until TEXT --timeout SECONDS [--shot FILE.png]` runs
a ROM under Xvfb, prints what it logs through IS-Viewer, and exits 0 once TEXT
appears. `make check` runs the self-test and the audio test this way.

`--shots TEXT PREFIX` takes a screenshot `PREFIX-WORD.png` after every new log
line holding TEXT (WORD: the line's last word, then `-COUNT` if that name was taken), `ARES_SHOT_DELAY` seconds after
it: many shots in one run. The attract runs live (since 19 December) and logs
`GAME attract tick N: phase P, ...` about every 2 s: `--shots "GAME attract tick" DIR/a`
shoots it as it goes. (The recorded attract's `GAME_ATTRACT_SWEEP` and
`GAME_ATTRACT_HOLD`, which held recorded frames, went with the recording.)

### Every screen in one run

No pad is needed: `tools/test_opts.py sloptona64.z64 t.z64 settings=0 flow=1 finish=1` makes a ROM that goes from the title through
the course select to the race by itself, fakes a finish at tick 300 (`finish=1` first place; `finish=5` is 5th, without the victory
lap and podium), plays on through the victory lap, the podium, the results and the name entry, then does the next course.
`--shots "GAME " DIR/x` photographs each (four to six minutes in all; a finish without a podium takes half). `japanese=1`,
`weather=N`, `pause=N` and the other switches work with it (`game/testopt.h`).

A change to how something is stored is checked against the last ROM: the same switches and `freeze=T` on both, then the two
screenshots compared.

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


After a change to what the renderer keeps in memory, run a whole race where it is shortest, two players on Expert
(`multiplayer=1 autopilot=1 course=1`, some 13,000 ticks, a quarter of an hour): `skipped` in the log is to stay small and the road
in the last pictures (row 138 was found so, and no shorter run had shown it).

### On the PC, no emulator

`tools/save_test.c` cuts the power at every point of thousands of saves (`game/save.c`); `tools/native/autopilot_race.c`
runs Spectator mode's driver over 18 whole races in three seconds (after `game/autopilot.h` changes);
`tools/native/two_drivers.c` races two of them against the field on the arcade's steps, on one player's and on two players', 216
races in about a minute (after changes to the opponents or to multiplayer): places, lap times, passes, and a FAIL if a driver met
a car that was coasting. Each one's build line is at its top.

`tools/native/fuzz_race.sh [FIRST_SEED [RACES]]` races the game's own `game/race.c` at random on a PC, with the compiler's checks of
memory and arithmetic: courses, gearboxes, modes, weathers, Superspeeds, one driver, two or the computer, pads that drive,
mash, circle or do nothing, to the finish, the victory lap and the attract. A seed it names gives the same race again. Two
drivers against each other found what no other test had: a car rolling back stopped the race (plan row 171).

### Random players

`tools/ares/monkey.patch` (for ares, applied as the one above) puts somebody at the pads who presses anything:

```
ARES_MONKEY="12 3" tools/run-ares.sh sloptona64.z64 --timeout 600 --until ASSERTION
```

12 is the seed, 3 adds Z+START now and then (1) and pads pulled out and put back (2). All four pads mash, drive, hold one button, wait or
press many at once by turns, in the menus as in a race. The log says what each does; `MONKEY STILL` that the picture has not
changed for 1200 reads of the pads: a hang, or a screen that waits. `ARES_NO_RDP=1` draws nothing, for more races in the same time (no
screenshots). To begin at the course select each time: `settings=0 select=1`, with any mode's and weather's switch.

### Every pair of settings

`tools/ares/sweep.py sloptona64.z64` races 45 seconds in each of 75 combinations of course, weather, resolution, mode, Superspeed and the
smaller settings, in which every pair of values occurs, and says what went wrong and how much memory was left (the renderer keeps 256 KiB
free). About half an hour, two emulators at once.

### The intro beside the arcade's

After a change to the scenery's converters or how scenery is drawn: the intro of each course in ares, a picture about every two
seconds, and the arcade's own frames of it (every 20th), then `tools/ares/attract_check.py` puts each picture beside the frame most like it:

```bash
for c in 0 1 2; do python3 tools/test_opts.py sloptona64.z64 t$c.z64 settings=0 attract=$c; mkdir -p shots/$c
ARES_DISPLAY=:$((97 + c)) tools/run-ares.sh t$c.z64 --timeout 420 --until "attract tick 27" --shots "GAME attract tick" shots/$c/a & done; wait
```

```bash
(cd extern/daytona-arcade-recomp && build-clang/m2segment build/rom_cache/daytona93 9000 --nvram ../../build/romdata/USA/nvram \
    --dump-frames "$FRAMES" 200 9000 20)
```

```bash
for c in 0 1 2; do python3 -I tools/ares/attract_check.py shots/$c "$FRAMES" pairs$c.png; done
```

`ARES_DISPLAY`: runs side by side need a screen each. Missing scenery shows as sky the arcade does not have: 5% and more on Beginner when a wall of rock
was gone (plan row 178), under 5% elsewhere. One picture of each course says 14 to 19% and is right: the view over the car's own blue roof.

### What a console's RDP would choke on

ares draws much that a console's RDP hangs on or draws wrong. `touch game/main.c && make game REGION=USA GAMEFLAGS=-DGAME_VALIDATE`
has libdragon check every command sent to it, `[RDPQ_VALIDATION]` in the log (a flag, not a switch: the checker takes memory in every
build that has it). Two warnings are known and harmless: SYNC_PIPE missing before a SET_TEX_IMAGE (the HUD's own commands: only the
load after it reads that register), and texels outside the tile in COPY mode of rectangles one pixel high. Touch `game/main.c` again
before the next normal build.

### Estimating RDP time

**Cache misses.** `tools/ares/cache-trace.patch` writes down every line of code fetched and every data miss between two marks
of a `PROFILE=trace` build (`trace=N`: 40 ticks from tick N) into `ARES_CACHE_TRACE=FILE`, and with `ARES_ACCESS_TRACE=FILE
ARES_ACCESS_RANGE=ADDRESS,BYTES` every access to one structure (plan rows 131, 135). These are counts, not times: good for
comparing two builds over the same ticks (docs/building.md, "The profile").

**The RSP's program.** `tools/ares/rsp-profile.patch` adds up every instruction's cycles for a while:
`ARES_RSP_PROFILE="75 3"` counts from 75 to 78 emulated seconds after power on and prints `RSPPROFILE` lines up to
`RSPPROFILE END`; `tools/ares/rsp_profile.py LOG FPS 3 rsp_tiny3d` sums them by program and label. Hold one frame meanwhile
(`freeze=TICK`). Counts again: ares' RDP takes no time, so what the RSP waits for it is missing.

ares draws instantly, so the RDP counters read 0. `tools/ares/rdp-cost.patch`
(applied after the SDL3 patch: `git apply`, then rebuild) counts each
command list's work: pixels by cycle mode, triangles, rectangles, texture
and palette loads. Two environment variables use it:

- `ARES_RDP_COST=1` prints `RDPCOST c0 … c9` each time the game clears the
  busy counter (once a frame).
- `ARES_RDP_COEF="w0 … w9"` makes the busy counter read the weighted sum, in
  RDP cycles, so the game's "RDP" figures become estimates.

Not used any more: the author (17 December 2026) asked for no benchmarks in ares,
whose timings do not reflect the console's. Kept for reference only.

The weights came from the console benchmark (`make` the bench ROM, as in
`hardware.md`). Run it in ares with `ARES_RDP_COST=1 … --until "BENCH done"`,
then `tools/rdp_cost_fit.py LOG tools/ares/console-bench-2026-12-15.csv`
fits them to the console's "RDP busy" rows and prints the `ARES_RDP_COEF`
line. Fit to the 15 December photo: 1.4 ms rms, 1.7 ms leave-one-out, on
frames of 17–27 ms. Use it to rank changes, not as a measurement: the sky's
copy-mode cost is set by one option (half screen) only, and the palette
term stands in for all material switches. Refit after each console bench.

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
