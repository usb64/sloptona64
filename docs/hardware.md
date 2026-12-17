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

The game starts in the attract; START (or A) on it or on the title goes to the
course select (left/right, A or START to confirm), the transmission select
and the race. In the race: A accelerates, B or Z brakes, the D-pad's up and
down shift (manual), C-left, C-up, C-right, C-down are the views VR1..VR4 (held
as the arcade's buttons). Once the race is under way START pauses (START
resumes) and the arcade's START (the recovery, the slot machine; held, the
CONDITION panel's zoom) is on D-pad left or right. R turns the free camera on
or off (FREE CAMERA ON or OFF shows briefly): C-left/C-right turn it about the car, C-up/C-down tilt it, L with
C-up/C-down zooms. A Rumble Pak in controller 1 rumbles with the crashes, wall
hits and rubs and the skids. After it: the podium (top three),
the results, and with a top-six time the name entry (the stick picks a letter,
A takes it). The best times are saved on the cartridge (16 kbit EEPROM: the
flash cart must provide it; the log says "SAVE records written (read back
equal)"). **Z+START** (hold Z, press START)
shows the report (the frame rate is no longer shown without it), again hides
it. It is updated every two seconds:

| line | meaning |
|---|---|
| frame, worst | average and longest frame time |
| CPU: sim, draw, waiting | per frame: the race simulation, preparing the frame's drawing, waiting for the RCP (a free frame buffer, a frame still being drawn) |
| CPU: sound (dry D), report, flip | per frame: music and effects (decoding waits for the RSP too), printing the report, showing the frame. D counts since boot the times the audio buffers were all played before the game refilled them (each one a click) |
| draw: list, sky, scn, car, HUD | the parts of "draw", without their waits: listing the frame's objects, the frame's start and sky, the scenery, the cars (lighting and colouring them), the HUD |
| RDP: busy, pipe, tmem / clock | the RDP's own counters per frame: busy with commands, its pixel pipeline busy, texture memory busy, out of the time measured. In ares these read 0: only a console has them |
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

## 4. The benchmark: every speed option in one photo

`make game REGION=USA GAMEFLAGS=-DGAME_BENCH` builds a ROM that boots
straight into the benchmark (no pad needed, about five minutes on a console).
It stops the race at five places: Beginner's grid and mid-lap (the arcade's
own run, replayed), Expert's grid and tick 700 (the bridge and its buildings),
Advanced's grid. At each it draws the same frame 30 times under each option
and ends on one table, four blocks of option by place:

| block | what |
|---|---|
| frame ms | time from one frame to the next |
| RDP busy ms | the RDP's busy counter (0 in ares, which does not model it) |
| CPU ms | building and submitting the frame, its waits left out |
| wait ms | the CPU's waits: for a free framebuffer, or for the RDP to finish a frame it needs back |

The options: base (the game as it is), no submit (the cars and props lit,
coloured and placed as usual but not sent to the RSP: base less no submit is
what sending them costs, the RSP's and RDP's work and the CPU blocked on a full
queue; no submit less no objs is the CPU's own work on them), old sky (the sky drawn
the old way, with rdpq_tex_blit: base less old sky is what plan row 50's faster
sky saves; it replaced `no anim`, answered on 17 December), all anim (the moving
scenery drawn at every distance, as before plan row 51: base less all anim is what
drawing it only near saves), no objs (every
object left out: what simpler cars could save at most). (`cull all`, every
face culled from behind, was dropped on 17 December to make room for the
sound split: the console answered it on 16 December, plan §0; `half scr`, half
the pixels, on 17 December for `no submit`: it saved 4 to 5 ms.) Where frame ms is well
above both RDP and CPU, the two are waiting for each other (plan #27): wait ms
says how much of it the CPU spends waiting.

Under the table, the race stage: the scripted Beginner race from its start,
played as the game plays it (ticks on real time, at most 4 a frame, its music,
effects and engine, and the HUD), 2300 ticks (about 40 s). `race`: `fr` the
average frame, `sim` the simulation's time per tick, `obj` the objects' CPU
time a frame (lighting, colouring, submission), `snd` the sound's per frame,
`dry` the times the audio buffers ran out (a click each), `dr` the ticks
dropped. The last line, `sound W: music X fx Y engine Z`: the same race three
more times, without the music, without the effects, without the engine. W is
the race's sound time a frame (ms); X, Y and Z what each part costs (W less the
sound's time without it; they overlap, and a small negative number is noise).
`ULC fr snd dry dr`: the race again with its piece from a ULC copy (the codec the
music used before plan row 41) instead of VADPCM: its frame, sound time, dry and
dropped against the `race` line; `tex fr` (the same line): the race's frame with the
scenery's textures at full size (plan row 47: the game now halves them), against
the `race` line's `fr`. `night`: the race at night (plan row 42: the
headlight pools and the music's echo), frame, objects, sound, dry, dropped.
`snow` and `rain`: the same in snow (its falling flakes) and in rain (its
streaks and fog sheets). The last line, `sim ex A near B tgp C O2 D Os E`: the
simulation's ms a tick, each against the `race` line's `sim`: A every opponent
stepped every tick (the arcade's way: what the far cars' coasting, plan row 29,
saves); B with the near tier added (plan row 46: cars from 6 profiles ahead or 3
behind step fully one tick in 2); C with the arcade's maths tables for divide,
length and sine instead of the FPU (plan row 53: what native maths saves); D and E
with the per-tick simulation built `-O2` and `-Os` instead of `-O3` (plan row 54:
how its code fits the instruction cache; lower is better).
The benchmark takes about 10 minutes. **One
photo of the table** is all it needs.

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
USB as well (`UNFLoader -r ROM -d`).
