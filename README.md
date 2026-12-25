# sloptona64

Daytona USA (Sega Model 2, 1993) on the Nintendo 64, for real hardware.

**Status: playable on a console, being made faster.** All three courses race
with the arcade's own gameplay, opponents, sound and screens. On a console,
over whole laps with all opponents (24 December 2026), Beginner averages 35
fps, Advanced 41 and Expert 40, and 24 to 29 in their slowest places. An
earlier build ran at 27 at night, 29 in rain and 12 with two players.

No game data is in this repository, and none ever will be. You need your own
MAME ROM sets (`daytona93` and `daytona`); the build converts everything from
them on your machine. Built ROMs hold converted game data: never share them.

## What works

- **The race**: Beginner, Advanced and Expert, automatic and manual, with up
  to 40 cars. The simulation is upstream's C rewrite of the arcade program.
  The port aims for a close match, not a bit-exact one, where that buys
  speed. A race-test ROM replays a recorded arcade race to show when gameplay
  changes.
- **Graphics** on [tiny3d](https://github.com/HailToDodongo/tiny3d): the
  courses streamed from the cartridge, the cars at the arcade's levels of
  detail (the intro's models up close), damage on the player's car, the sky,
  mirrors, tunnel reflections, the grandstand's glass, tyre and spin smoke,
  sparks, start signals, the slot machine, the pit crew, the animated flags and banners of Advanced and
  Expert, and Expert's birds, horses and statue.
- **Screens**: attract mode and its cinematics, title, course and
  transmission select, the race HUD (fitted to a CRT's safe area), the
  victory lap, results, name entry and high scores (saved to EEPROM, the time
  trial's in tables of their own), pause.
- **Sound**: the arcade's music and effects rendered offline from your ROM set
  through the recompiled sound program and MAME's MultiPCM, then compressed
  for the cartridge, all in mono; the engine's ten layers played live from the arcade's
  tables ([docs/audio.md](docs/audio.md)).
- **Boot menu**: a solo game, multiplayer (an experiment: two players, the top
  and the bottom half of the screen, side by side at the start in a race with
  the computer's cars), head to head (the same, only the two of you), a time
  trial (your car alone on the course, with its own saved best times),
  or Spectator mode (the computer drives, you move the camera and, with the
  D-pad's left and right, go from car to car).
- **Options** (from the boot menu; four pages: game, picture, sound, system):
  - *Weather*: normal; night with floodlights and headlights that light the
    cars; snow; rain that streams past at speed, splashes on the road and
    flies up behind the cars, with its sound, its fog and now and then a
    tornado that throws the cars it touches; autumn at sunset with falling leaves.
  - *Superspeed*: every car at one and a half (X.5), two (X1) or four times
    (X2) the speed and acceleration, where any car you touch flies, or Chaos:
    X2 with your car flipping far more easily. The intro follows it.
  - *Mirror Mode*: every course the other way round.
  - *Resolution* of every other screen: Low (256x192, faster), Normal
    (320x240), High (384x240), Arcade (the arcade's 496x384, interlaced; an
    experiment, slow) and Potato (Low's 256x192, races with everything cut
    that can be, for speed). *Filtering* turns texture filtering and
    anti-aliasing off.
  - *Sound*: music on, not in the menus or off; the arcade's soundtrack or the
    Saturn's (in the version of the ROM that has both); sound effects on or
    off; the volume of the cars' noises.
  - *Rumble*: off, low, normal or high.
  - *Language*: international or Japanese signs, HUD and voices.
  - *Controls*: both players' buttons, on a picture of the controller.
  - *Resize Screen*: the picture's size and place on your TV.
  - An FPS counter, a debug screen (L in a race), Direct Boot (past the boot
    menu), a sound test, clearing the saved settings and records, and Custom
    Content: off, it leaves the arcade's game and the plain settings.
  - *Start Benchmark*: the computer races all three courses at the default
    settings, whatever yours are, then shows how fast they ran.
- **Music**: press or hold any C button between the transmission screen and
  the start of the race to hear Pounding Pavement, on any course.
- **Extras**: Z+START resets the game from anywhere; a Rumble Pak that follows the engine;
  a free camera (R); a speed report on screen (L, with DEBUG MODE on) with toggles for measuring
  what each part of the frame costs.

Needs the Expansion Pak.

## Building

Everything about the toolchain, the ROM sets and the conversion steps is in
[docs/building.md](docs/building.md). In short, with the libdragon toolchain
and the libdragon **preview** branch built at `39d0d60` in `N64_INST`:

```bash
git clone --recursive https://github.com/usb64/sloptona64
```

```bash
git -C sloptona64/extern/tiny3d apply "$PWD"/sloptona64/patches/tiny3d/*.patch
```

```bash
make -C sloptona64/extern/tiny3d
```

```bash
make -C sloptona64
```

That builds the two ROM-free test ROMs (below). The game itself,
`sloptona64.z64`, is `make game REGION=USA` once your ROM sets are converted
(`building.md`); the ROM is about 26 MB. With a disc image of
the Saturn's Daytona USA, `make game-saturn` builds a second one with that
version's music beside the arcade's (46.6 MB).

## Test ROMs

| ROM | Needs your ROM set | What it does |
| --- | --- | --- |
| `sloptona64-selftest.z64` (`make`) | no | runs upstream's gameplay checks and the FPU layer's on the N64's CPU (latest, ares: 12 of 12 pass) |
| `sloptona64-audiotest.z64` (`make`) | no | checks the MultiPCM engine, which the game does not use, against reference renders (latest, ares: 12 of 16 within its limits) |
| `sloptona64-racetest.z64` (`make racetest`) | yes | replays a recorded arcade race through the simulation; its hash (`8619a63dc931b76e` today) changes only when gameplay does |
| the benchmark (`make game GAMEFLAGS=-DGAME_BENCH`) | yes | measures every speed option on the same frames and shows one table |

How to run them in ares and on a console: [docs/testing.md](docs/testing.md)
and [docs/hardware.md](docs/hardware.md).

## Arcade-exact floating point on the VR4300

The VR4300's FPU differs from IEEE/x86 only on special values, but there it
differs badly: a denormal operand, or a NaN that MIPS considers quiet, raises
an exception that **cannot be masked**, so the console would stop where the
arcade carries on (the drive model reads NaN words in live play). Invalid
operations and float-to-int overflow give different bits than x86 too.

`src/platform/fpu_ieee.c` sets the FPU so that exactly those cases trap, then
computes the trapping instruction with Berkeley SoftFloat 3e (8086-SSE
specialisation, the commit upstream pins) and resumes, including instructions
in branch delay slots. Normal arithmetic runs at full hardware speed. The
self-test compares 8,324 special-value results against x86-64 bit for bit.

## Where it is going

The plan, the console measurements and the open problems are in
[docs/performance-plan.md](docs/performance-plan.md) (section 6 is the
current state and what comes next). In short: more speed for the full race
(the RDP sets the pace: pixel fill and the scenery), and what the console checks
turn up.

## Repository

| Path | What |
| --- | --- |
| `game/` | the game: race loop, screens, HUD, sound, save, test switches |
| `src/render/` | the renderer (scenery, cars, sky, moving scenery) |
| `src/audio/` | the MultiPCM engine and its libdragon mixer backend |
| `src/platform/` | the FPU layer, SoftFloat's platform header, the packed files' opener |
| `racetest/`, `selftest/`, `audiotest/`, `soundtest/`, `musictest/` | test ROMs |
| `tools/` | host tools: scene, car and audio converters, the ares runner, test switches |
| `patches/upstream/` | the changes applied to upstream at build time |
| `extern/` | submodules: daytona-arcade-recomp, tiny3d, SoftFloat |
| `docs/` | building, testing, hardware, audio, the performance plan |

This port builds on [alphanu1/daytona-arcade-recomp](https://github.com/alphanu1/daytona-arcade-recomp)
(its `platform/dreamcast-native` port, a pinned submodule) and
[libdragon](https://github.com/DragonMinded/libdragon). Licensing of the
submodules is theirs; see each one. This repository's own code: see LICENSE
(to be added).
