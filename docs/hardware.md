# Checking on a console

Real hardware is the reference. Everything so far has been developed in ares
(docs/testing.md); these three ROMs check what an emulator can get wrong. All
three need a flash cartridge (SummerCart64, EverDrive 64 X7/V3, 64drive). The
game also needs the Expansion Pak.

## 1. sloptona64-selftest.z64

Checks the FPU trap layer (`src/platform/fpu_ieee.c`): the VR4300 raises an
exception on some IEEE cases (denormals, some conversions), which this layer
completes in software so the race comes out as the arcade's. Takes a few
seconds (the contact checks about ten); the last line reads
`SELFTEST END pass=N fail=M`. Expected: `pass=12 fail=0`.

## 2. sloptona64-racetest.z64

Runs the arcade's race (40 cars, Beginner, 3000 ticks) on the console and
hashes every car's position on every tick. About two minutes. Expected, at the
bottom of the screen:

```
hash 8619a63dc931b76e
expected 8619a63dc931b76e
PASS: bit-exact with the arcade
```

It also shows the time a tick took (in ares 32.7 ms here, as it formats a text
trace of every car) and how many FPU operations were completed in software.

## 3. sloptona64.z64, the game

Pick a course in the boot menu and drive. **Z+START** (hold Z, press START)
shows the report, again hides it:

| line | meaning | in ares |
|---|---|---|
| frame, worst | average and longest frame time over 2 s | 33–70 ms, worst under 100 |
| ticks dropped | game ticks skipped because a frame took too long (the race slows down then) | 0–4 a second |
| heap free | memory left | above 1 MB |
| cells drawn, kept | scenery cells in view; cells in memory and their size | kept up to about 1 MB |
| cell loads | cells read from the cartridge so far | grows as you drive |
| FPU emulations | operations the FPU trap layer completed | grows slowly |

## What to report

A phone photo of each test's final screen, and for the game:
- the report on each course at the start line and mid-lap;
- anything that looks wrong (missing or flickering scenery, wrong colours, cars
  in the wrong place), stutter when new scenery comes into view, crashes (a
  photo of the crash screen);
- whether sound plays, and whether it crackles or lags behind;
- the console's region (NTSC/PAL) and cartridge model.

With [UNFLoader](https://github.com/buu342/N64-UNFLoader) the logs arrive over
USB as well (`UNFLoader -r ROM -d`).
