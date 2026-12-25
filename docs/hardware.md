# Checking on a console

Real hardware is the reference. The work is tried in ares first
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

It also shows the time a tick took (longer than in the game: it writes a text
trace of every car) and how many FPU operations were completed in software.

## 3. sloptona64.z64, the game

The game starts at the BOOT MENU: up and down pick START SOLO GAME, START
MULTIPLAYER GAME or START HEAD TO HEAD GAME (with a pad in controller port 2), START TIME TRIAL GAME, START SPECTATOR
MODE, START BENCHMARK (L starts that one from any row: §4) or OPTIONS MENU, A or START take it. In the OPTIONS MENU (its pages: WEATHER, SUPERSPEED,
MIRROR MODE, RESOLUTION, FILTERING, MUSIC, SOUNDTRACK (in the version with the Saturn's music), SOUND EFFECTS, ENGINE VOL, RUMBLE, LANGUAGE; FPS COUNTER, DEBUG MODE, DIRECT BOOT, CHANGE CONTROLS,
RESIZE SCREEN, SOUND TEST, DISABLE CUSTOM CONTENT, CLEAR SAVED DATA) left, right or A change or open a row, START or B save and go back;
the last two ask first. The resolution holds for every screen after it; the report does not change it.
Then the attract; START (or A) on it or on the title goes to the
course select (left/right, A or START to confirm), the transmission select
and the race (any C button pressed or held from the transmission screen to the
start: Pounding Pavement). In the race, with the controls as they come (CHANGE CONTROLS gives each player their own;
Z+START and the menus never change): A accelerates, B or Z brakes, the D-pad's up and
down shift (manual), C-left, C-up, C-right, C-down are the views VR1..VR4 (held
as the arcade's buttons). Once the race is under way START pauses (START
resumes) and the arcade's START (the recovery, the slot machine; held, the
CONDITION panel's zoom) is on D-pad left or right (in Spectator mode they go to
the car behind or ahead). In multiplayer both pads drive and pause, controller 2 picks its
transmission after controller 1, and there is no free camera, record or name entry. R turns the free camera on
or off (FREE CAMERA ON or OFF shows briefly): C-left/C-right turn it about the car, C-up/C-down tilt it, L with
C-up/C-down zooms. A Rumble Pak in controller 1 (in multiplayer in 2 also) follows its driver's engine, with jolts for
crashes, landings, hits and gear changes (RUMBLE sets how strong). After it: the victory lap and the podium (top three),
the results, and with a top-six time the name entry (the stick picks a letter,
A takes it). A time trial's time is compared with that course's own 16 (no place: GAME OVER alone; none with Superspeed).
The best times are saved on the cartridge (16 kbit EEPROM: the
flash cart must provide it; the log says "SAVE records written (read back
equal)"). With DEBUG MODE on, **L** shows the report and again hides it (FPS COUNTER shows the frame rate alone); with the free
camera on, L is its zoom instead. **Z+START** (hold Z, press START) resets the whole game, as the console's switch would, from
anywhere. The report is updated every two seconds:

| line | meaning |
|---|---|
| frame, worst | average and longest frame time |
| CPU: sim, draw, waiting | per frame: the race simulation, preparing the frame's drawing, waiting for the RCP (a free frame buffer, a frame still being drawn) |
| CPU: snd (dry D gap G), rep, flip | per frame: music and effects (decoding waits for the RSP too), printing the report, showing the frame. D counts since boot the times the audio buffers were all played before the game refilled them (each one a click). G: the longest wait between two refills in the last two seconds, in ms; past about 160 the buffers (four of 40 ms) run dry |
| draw: list, sky, scn, car, HUD | the parts of "draw", without their waits: listing the frame's objects, the frame's start and sky, the scenery, the cars (lighting and colouring them), the HUD |
| RDP: busy, pipe, tmem / clock | the RDP's own counters per frame: `busy` is its work; `pipe` runs from a frame's first command to its last, the time the RDP waits for commands included; texture memory busy; out of the time measured. `pipe` well above `busy`: the RDP is kept waiting (plan row 71). In ares these read 0: only a console has them |
| RDP passes | the RDP's time per frame in each pass: the sky (and the depth clear), the scenery, the cars, the frame's own block (the HUD), the end (the report) |
| tris, chunks, objects | scenery triangles and chunks drawn, cars and parts drawn |
| ticks dropped | game ticks skipped because frames took too long (the race slows down then) |
| heap free, cells | memory left; scenery cells in memory, their size, cells read so far |
| low, block, stack, skipped | the least heap free seen this race; the largest block that can be allocated now (a power of two: fragmentation); the most stack used, in bytes of 65536; cells and objects left out for lack of memory since the last report |

While the report is up, the **D-pad** changes one setting at a time:
left and right pick it, up and down change it. Each leaves out or simplifies
one cost: scenery, cars, sky, HUD, z-buffer, filter (bilinear or point),
far (draw distance), near (near plane), textures (flat shading: what texture
loads cost), half screen (only the left 160 columns drawn: what pixel fill
costs), music (what decoding it costs), guard band (tiny3d's: larger sends
fewer triangles through the clipper), pass timing (OFF: without the full sync
per pass that timing the RDP passes costs, so the frame time is the game's
own), car culling (ON: the cars' faces turned away from the
camera are not drawn). A photo of the report with a setting
changed shows what that cost is.

## 4. The benchmarks

### In the game itself: how fast the races are

Take **START BENCHMARK** (OPTIONS MENU, the last page) and leave the pad alone: the computer drives whole laps with
all the opponents, three on Beginner, one on Advanced, one on Expert, always at the default settings (Normal resolution, clear
weather, all the sound): the settings chosen are kept, and back after it. After about five minutes one screen holds the numbers
until START: photograph it. (With CUSTOM CONTENT off there is no such row.)

| on the screen | what |
|---|---|
| first line | the build (its commit), the resolution, the weather, Superspeed |
| a line a course | frames a second on average, `low` in its slowest two seconds; then ms a frame: the RDP busy, the CPU, of which `sim` the race's ticks and `snd` the sound; `obj` the cars and props drawn |
| Slowest two seconds | the two slowest places of each course, at least ten seconds apart: the lap, the seconds into it, fps, `R` RDP, `C` CPU, `o` objects |
| mem ... | the least memory free, KB; scenery reads skipped for want of it; times the sound ran dry; ticks dropped |
| the bars | a bar every two seconds, from the green light: blue where the RDP takes longer than the CPU, orange where the CPU does; the two lines are 20 and 30 fps |

It is the same program as the race (a benchmark ROM's race stage is one scripted run of 40 seconds: plan §0, 24 December, evening).

### `sloptona64-bench.z64`: every speed option in one photo

`make game REGION=USA GAMEFLAGS=-DGAME_BENCH` builds a ROM that boots
straight into the benchmark (no pad needed, about ten minutes on a console).
It stops the race at five places: Beginner's grid and mid-lap (the arcade's
own run, replayed), Expert's grid and tick 700 (the bridge and its buildings),
Advanced's grid. At each it draws the same frame 30 times under each option
and ends on one table, three blocks of option by place:

| block | what |
|---|---|
| frame ms | time from one frame to the next |
| RDP busy ms | the RDP's busy counter (0 in ares, which does not model it) |
| CPU ms | building and submitting the frame, its waits left out |

The options: base (the game as it is), all depth (the scenery all with the depth
buffer, as before plan row 117), cpu light (the cars' faces coloured by the CPU,
as before row 133), all sky (the panorama's ground drawn all the way down, as
before row 134). Rows answered on the console and dropped: `no depth` and `one pixel` (24 December, row 110),
`no objs` (4 to 8 ms, 24 December), `tris all` (row 102, kept), `objs last` (row 76, kept), `rdpq cmds` (row 71, kept), `tri list` (the strips, plan row 57, kept), `no submit` (sending the objects is
most of their cost: plan §0, 18 December), `old sky` and `all anim` (rows 50 and
51, kept), and before them `cull all`, `half scr` and `no anim`. Where frame ms is well
above both RDP and CPU, the RSP is what takes the time, or the processors wait
for each other (plan #27, row 71).

Under the table, the race stage: the scripted Beginner race from its start,
played as the game plays it (ticks on real time, at most 4 a frame, its music,
effects and engine, and the HUD), 2300 ticks (about 40 s). Each stage starts
with every car instance freed (a failed race start reads `start failed`).
Every line reads `fr` the average frame, `r` the RDP's busy time a frame (0 in
ares), `w` the CPU's idle waits a frame (for a framebuffer, for the RDP; since
plan row 91 without the ticks run in them), `t` the simulation's time per tick
(its sound left out), `o` the objects' CPU time a frame (lighting, colouring,
submission), `s` the sound's a frame (the ticks' and the night echo's in it),
`d` the ticks dropped. `race` is the game as it is; the others change one thing:
`cpu light` and `all depth` as in the table; `near AI`, the near opponents on the
simpler AI too (row 46, off in the game's one-player races); `night` (its light, its music in the cave:
docs/audio.md); `rain`; `freecam`, the free camera turned 60 degrees (row 78); `low 256`
and `high 384`, 256x192 (the settings' Low) and 384x240 (High) (row 81);
`potato`, that setting's race (row 103); `2 players`, multiplayer with both cars
driven by the computer (row 116; its `o` is both halves' since the benchmark of row 136, before the second's alone), and `2p old AI`, the same with one
player's opponents, the near ones on every step (row 137; in ROMs up to `da9a4cd` `2 players` was that, and `2p near AI` the
simpler one).
The stages answered on the console before are no longer run: 27 lines, all that fit.
**One photo of the table** is all it needs.

## 5. The CPU profile: where the frame's time goes, in one photo

`make game REGION=USA GAMEFLAGS="-DGAME_SAMPLE=2300 -DGAME_SAMPLE_ALL"`
builds the game with a sampling profiler (`game/sampler.c`). From the green
light it notes where the CPU is every 100 us; at tick 2300 (about 40 s into
the race) it groups those notes by function and the report comes up with the
busiest functions and their share of the time (an inlined function counts as
its caller's). Drive normally until it appears. **One photo of that screen.**
Waits show as the functions that wait (a framebuffer, the RSP, the RDP).

## What to report

A phone photo of each test's final screen, and for the game:
- the report on each course at the start line and mid-lap;
- the report with scenery OFF, with cars OFF and with z-buffer OFF (one each,
  same place on the course, Beginner is enough);
- anything that looks wrong (missing or flickering scenery, wrong colours, cars
  in the wrong place), stutter when new scenery comes into view, crashes (a
  photo of the crash screen);
- whether sound plays, and whether it crackles or lags behind;
- the console's region (NTSC/PAL) and cartridge model.

With [UNFLoader](https://github.com/buu342/N64-UNFLoader) the logs arrive over
USB as well (`UNFLoader -r ROM -d`); the game's only with the test switch `usb=1`
(`tools/test_opts.py`).
