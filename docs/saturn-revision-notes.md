# The Saturn advert revision: what was found (halted 23 December 2026)

The game is built from `daytona93`. For a day it was also built whole from MAME's `daytonas` ("With Saturn Adverts");
the user halted that and had it undone. This page keeps what it found. The work itself is in the history of `dev`:
`7aa12fc` to `68f97fd`, taken back by the commit that added this page (`git show 7aa12fc`; its build steps:
`git show 68f97fd:docs/building.md`).

## State when it was halted

- It built from the one zip and ran in ares: all three courses, a whole Beginner race to the podium, both adverts, the
  self-test. Never tried on the console, so nothing is known about its speed there.
- Not looked at: the selects, results and name entry in ares; a build from an empty folder (stopped in its exports).

## For the `daytona93` game

- **Nothing found makes it faster or look better.** The renderer and the simulation were not changed for the Saturn
  set, and its models, textures, music and effects are `daytona93`'s.
- **Watch mode (`course=0 script=1`) does not finish its race.** The recording is the arcade's
  (`inputs-finish-fast.txt`), made with its TGP tables; the game has used the FPU instead since plan row 53, and drifts
  off it after lap 3 (tick 4005) until the time runs out (tick 6887). Seen by upstream's `tests/drive_race_native.c
  --replay` on the host, with and without `-DNM_NATIVE_MATH`. With `tgp_math=1` added the race should finish. The
  benchmark is not affected: it uses the first 2,300 ticks. To fix it, search a race with `-DNM_NATIVE_MATH` (about a
  minute; the Saturn one, `68f97fd:tools/native/watch_race.txt`, then matched the console build tick for tick), and
  make the script header from it with `68f97fd:tools/native/race_script.py`.
- **`make -j` into an empty `build/game/filesystem`** stopped: some rules did not make the folder. Fixed (Makefile).
- **Emptying `build/game` but keeping the exports** made a ROM without `worldN.obj`, `clockN.clk` and `attract2d.t2d`, with
  no error: they were by-products of steps whose own output was still there. Fixed (Makefile, `&:`).
- **The HUD art took 20 minutes to pack** (again after each new timestamp on `tools/native/prepare_hud_region.py`): all
  but a few seconds went on cutting its sprites into rectangles for the Dreamcast, which this game does not draw. Left
  out: 8 seconds, the same sheets and palette.
- gcc's `stringop-overflow` warning in `car_detail.h` is harmless: the array is passed one entry in, with one car less.

## The adverts

- They are in this revision's program alone (its test mode's PROMOTE SATURN: OFF, COMING SOON, AVAILABLE NOW), not in
  `daytona93` or Revision A. The object is at 0x228860, its two scripts in the table at 0x23b1c8, its characters and
  palette at 0x23b2d4: steps of 16 bytes (ticks to wait, blocks to write, how the layer scrolls, a sound).
- They slide over the V.R. demo's end, 8 pixels a tick, the last page from both sides at 32; the demo runs 705 ticks on.
  About 540 KB in the port while they show.

## The ROM set

- `daytonas` is Revision A but for four program chips (epr-17965 to 17968). A merged zip holds everything. Its sound
  renders are byte for byte the ones made from `daytona93` with Revision A's sound program.
- Same models and textures at the same addresses in the geometry ROMs. Every program table stands elsewhere, some moved
  from the program to the main data; a few fields of the car's record and the frame counter (0x5010b0, there 0x540058)
  moved too.
- With the factory EEPROM the board waits for the other cabinets of a link, so every trace needs a settings EEPROM.
- The characters are two lists at power-on (0x2600000 and 0x2700000), where `daytona93` has a small overlay.

## What plays differently in it

- The race's HUD: larger position digits without ST/ND/RD/TH, plain lap digits, the radar and the map 16 lines lower.
- The rolling start begins in top gear at 6000 rpm, from further back; the race starts two frames earlier.
- New camera moves in the attract's drive-bys; longer spins from lap 5; one more spoken line; four more secret initials
  (KOS, P.P, LGA, SKH); the pit box's place; the passing sounds' sides swapped; Beginner's revolving sign turning the
  other way.
- The race test's hash was `c88f6089c21ed8d8` (here `8619a63dc931b76e`).
