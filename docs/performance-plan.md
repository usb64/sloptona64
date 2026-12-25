# Performance, stability, z-fighting and memory: diagnosis and plan

**Status (24 December 2026):** the race runs at 32 fps on the console (31.6 ms a frame, §0), night at 27, Potato at 55, two
players at 12. The depth buffer is 11.5 ms of the RDP's 28.6. Built since and waiting for a photo: the scenery that hides
nothing drawn without it (row 117), cheaper ticks for two players (row 118), all sound in mono and the ROM at 26 MB (row 129),
and the study of the caches and the RSP's program (rows 130 to 136; what it found: §0, "The study"), the trees cheaper (row 141).
The game now has its own benchmark: START BENCHMARK in the options menu (rows 140, 157).

How to read this file: §0 the console's numbers, newest first; §6 the hand-off (where things stand, what is next, how to
set up a machine); §7 every problem and change, a row each. §§1-5 are the original diagnosis of early December, written
from the source at `241279a` before any build, and kept for its reasoning: most of it has been built or dropped since
(§7 says which).

References used: libdragon preview `39d0d60` (the pinned build) and tiny3d
`f2eccc3` (the submodule).

## 0. Console measurements

### 24 December 2026, night (build `1fb1513`, the user's photo of the game's own benchmark): whole laps, 35 to 41 fps

Normal resolution, clear weather, all opponents, the computer driving (row 140). The first console numbers for whole laps, so not
to be compared with the older photos' `race` line (one scripted run of 40 s, 31.6 ms).

| | fps | slowest 2 s | RDP ms | CPU ms | sim | sound | objects |
|---|---|---|---|---|---|---|---|
| Beginner, 3 laps | 35.5 | 23.6 | 24.0 | 18.2 | 10.1 | 0.8 | 29 |
| Advanced, 1 lap | 41.2 | 26.1 | 19.0 | 16.5 | 6.5 | 1.0 | 19 |
| Expert, 1 lap | 40.0 | 29.0 | 17.3 | 15.6 | 7.8 | 1.0 | 20 |

Slowest places (fps, RDP, CPU): Beginner lap 3 at 10 s 23.6, 37.9, 26.5 and lap 2 at 10 s 23.8, 38.3, 28.0; Advanced at 39 s 26.1, 23.9,
22.8 and at 29 s 35.3, 23.7, 16.6; Expert at 23 s 29.0, 21.2, 19.4 and at 66 s 30.2, 22.6, 22.0. Least memory free 255 KB, no scenery
skipped, the sound never dry, 2 ticks dropped in the five laps.

- **Beginner is the RDP's, and one place is far the worst: the avenue of trees**, 10 s into every lap. Its frame counted in ares (tick
  2310, the mean of eight frames; first given here from one uneven line of the log, too high): 211,000 pixels, 2.7 screens' worth,
  112,000 with the depth buffer, 685 KB of textures (510 on average), 2,040 triangles. Of those the scenery is 167,000 pixels and
  380 KB, the cars the rest: a full pack in the avenue is both at once. **Built since: row 154.**
- **Advanced and Expert dip where neither processor is busy for the whole frame** (Advanced at 39 s: 38 ms a frame, RDP 23.9, CPU 22.8):
  the two wait for each other there. Orange bars, the CPU the longer, at Advanced's start and end and in some of Expert.
- **Next by this photo:** the avenue (trees' pixels and depth, the pack's texture loads), then the waits at those dips.

### The study of 24 December 2026: where the time goes, by counting (estimates, not console numbers)

Everything here is **counted** in ares: what the processors are asked to do, not how long it takes there. The milliseconds are
estimates from those counts; the console decides.

**The CPU mostly waits for memory.** Its instruction cache holds 16 KB, its data cache 8, each address in one place only; a
race runs some 130 KB of code a frame. `tools/ares/cache-trace.patch` makes ares write down every line fetched and missed. The
same 40 ticks and 20 frames, before and after rows 130 to 136:

| misses | Beginner | Expert | Advanced |
|---|---|---|---|
| instructions, before | 364,058 | 254,277 | 240,896 |
| instructions, after | 164,295 (-55%) | 150,228 (-41%) | 149,307 (-38%) |
| data, before | 329,567 | 224,014 | 201,502 |
| data, after | 219,127 (-34%) | 147,844 (-34%) | 124,955 (-38%) |

At about half a microsecond a miss that is some 7 ms of CPU a frame in Beginner's pack, 4 on the other two. The race on a clear
day waits for the RDP, so little of it shows there; night, rain and two players wait for the CPU.

**What is left of the data misses:** the cars' records 16 to 22%, the heap (scenery, catalogue, instances) 21 to 25%, the stack
25% (some nine lines an opponent, down a deep chain of calls), the rest over many tables. No single place stands out any more.

**The RDP** (exact counts of the benchmark's stops fitted to the photo of 24 December, 0.4 ms off on average): 8 clocks for
every 4 pixels written, 6 to 10 more with the depth buffer; 4 to 6 for 8 bytes of texture loaded (510 KB a frame: 4 to 6 ms);
10 for a palette's colour (1 to 1.7 ms); 65 to 140 a triangle (1,200 to 1,650 a frame); the depth buffer's clear 1 to 2.7 ms.
A screen is 76,800 pixels: Beginner's grid draws 200,000 of scenery and cars, Expert's 72,000.

**Upstream** (`HANDOFF.md`, `extern/daytona-arcade-recomp`): nothing newer than our pin. Its own Dreamcast gains were of the
same kind (fixed places for hot code and data); those of its ideas that suit this machine are in rows 130 to 135.

**Ideas counted and not built:** every other texture row for scenery beyond 100 units (0.3 to 0.5 ms of RDP; a third copy of each
chunk's commands); four-cornered faces drawn without the double diagonal, in tiny3d's program (0.7 to 1.7 ms, hard, and it has
184 of 4,096 bytes left); the near AI tier (row 46), worth more where the CPU is the limit: night, two players (on for two since
row 137).

### Counted, 24 December 2026, evening (build `8fdd8a0`): the benchmark against real races; distance; geometry (estimates)

The user asked why the benchmark's races run better than the game, whether a shorter draw distance would help, and what the course's
and the player's car's geometry could still give. Counted in ares and over the race cameras of `courseN.view`; milliseconds of RDP are
the study's fit (above), not the console's. A reading of the counters can hold two frames: only means over 2 s are used.

| RDP, estimated | mean | objects | triangles |
|---|---|---|---|
| the benchmark's race (Beginner, recorded, 40 s) | 21.2 ms | 24 | 1,345 |
| Beginner, Spectator, after those 40 s | 24.7 | 34 | 1,718 |
| Expert, the same, 2 minutes | 16.0 | 19 | 1,384 |
| Advanced, the same, 2 minutes | 16.5 | 18 | 1,419 |

- **The loops are the same; one mean hides the slow part.** Beginner's last bend and start straight, about 30% of each lap (ticks
  1040 to 1390, 2316 to 2548, 3476 to 3708), take 28 to 32 ms of RDP against 17 to 24 elsewhere. The stages at Low and Potato, a clean
  heap before every stage and Normal resolution in clear weather whatever the settings say make the rest of the difference.
- **What that stretch draws: trees.** Some 200,000 pixels of scenery for a 76,800-pixel screen, 150,000 of them cutouts, nearly all with
  the depth buffer (two textures, 469 faces, crossed planes). Only 58% of a tree's face is opaque: cut into four strips it is 76% of the
  pixels, in two about 82%. Without depth (halves in an order, as row 117 does the rest) they would cost some 40%.
- **Draw distance.** Faces beyond 200 units: 2 to 5% of the scenery's pixels, a quarter of its triangles; beyond 100: 9 to 13%, two
  thirds. About 1 ms of RDP for a cut at 200, 3 to 4 at 100, which is a second ahead at full speed. The console's `far 120` gave 0.1.
- **The player's car**: 31,000 pixels, 366 triangles and 134 KB of textures a frame for some 11,000 pixels seen, its shadow included;
  about 5 ms. Its back faces are culled already (`cull=1` changes nothing). Leaving out the parts no race camera can
  see was guessed at 1 to 2 ms here; measured since, it is next to nothing (row 142).
- **Far textures**: two thirds of the texture sets loaded hold no face of 24 pixels or more. Far chunks' small faces in their mean colour:
  about 0.5 ms (row 30's console number for all loads is 2.8 to 3.6). Two layers on the same four corners (Beginner 10,800 pixels a
  picture, Advanced 5,600, Expert 1,900) could be one texture: 0.6 ms on Beginner, little elsewhere.
- **Built since:** the trees (row 141) and a benchmark that is the game's own race (row 140). Whether RDP savings show in a frame depends on what rows 117 to 139 left as the limit: the next photo says.

### 24 December 2026 (build `05584ec`): the depth buffer is the largest single cost, and two players wait for the CPU

| Row | frame | RDP busy | CPU |
|---|---|---|---|
| base | 33.4 25.5 21.8 22.4 24.4 | 30.7 23.5 19.0 20.1 22.4 | 3.9 5.6 4.8 4.2 4.7 |
| no depth | 18.0 19.4 19.7 18.1 17.3 | 17.1 13.3 10.0 10.3 12.0 | 3.7 5.3 4.5 3.9 4.5 |
| one pixel | 17.2 20.0 19.9 18.3 17.5 | 6.7 7.2 5.3 4.8 6.6 | 3.7 5.4 4.6 4.0 4.5 |
| no objs | 29.3 17.2 17.2 17.2 17.2 | 27.0 15.2 13.7 15.0 12.3 | 2.8 3.9 3.5 3.4 3.2 |

| Race stage | frame | RDP busy | wait | sim a tick | objects | sound | dropped |
|---|---|---|---|---|---|---|---|
| **race** | **31.6** | 28.6 | 2.9 | 6.87 | 7.4 | 3.1 | 0 |
| **no depth** | **24.6** | 17.1 | 0.7 | 6.72 | 6.6 | 2.2 | 1 |
| night | 37.1 | 30.1 | 1.0 | 6.91 | 8.3 | 6.2 | 2 |
| rain | 34.0 | 29.3 | 1.8 | 6.91 | 9.4 | 3.4 | 2 |
| freecam | 33.2 | 29.2 | 2.3 | 6.88 | 7.7 | 3.3 | 0 |
| low 256 | 28.6 | 24.1 | 1.5 | 7.00 | 7.1 | 2.8 | 0 |
| high 384 | 33.8 | 31.2 | 3.7 | 6.85 | 7.5 | 3.5 | 0 |
| potato | 18.2 | 13.2 | 2.1 | 5.98 | 3.5 | 2.0 | 0 |
| **2 players** | **81.5** | 45.2 | 0.0 | 11.17 | 8.8 | 6.9 | 3 |

- **The depth buffer costs 9 to 14 ms of the RDP at the stops and 11.5 on the race, 7 ms of the race's frame** (row 110):
  about 7.7 of the RDP's clocks a pixel. Without it the race would run at 41 fps, and then waits for the CPU. The arcade
  has none and sorts its polygons: row 117 does the same for what needs no test.
- **Two players: 12 fps, all of it the CPU** (no wait at all). A tick is 11.17 ms, 4.3 more than with one, and at 81 ms a frame
  4.7 of them are due: the simulation is about two thirds of the frame, and a longer frame owes more ticks. Every
  millisecond off the tick takes about 9 off the frame. Row 118.
- The simulation is 0.45 ms a tick more than on 23 December (6.42), in every line: the code multiplayer added, or where it
  put the rest in the instruction cache. Not looked into.

### 23 December 2026, third photo (build `a555f3a`): rows 102 and 103 confirmed; the cost is pixels, not triangles

| Row | frame | RDP busy | CPU |
|---|---|---|---|
| base | 33.7 26.4 21.8 23.3 24.7 | 30.8 24.1 19.4 21.3 22.4 | 3.4 5.1 4.4 3.7 4.3 |
| tris all | 35.1 26.9 23.0 25.0 25.5 | 32.4 24.6 20.6 22.9 23.5 | 3.3 5.1 4.4 3.8 4.3 |
| one pixel | 17.2 20.0 20.2 18.4 17.4 | 7.1 7.4 5.6 5.1 6.9 | 3.3 5.0 4.2 3.6 4.1 |
| no objs | 31.8 18.4 17.2 18.2 17.2 | 29.2 16.9 15.1 16.3 13.5 | 2.4 3.4 3.2 2.9 2.8 |

| Race stage | frame | RDP busy | wait | sim a tick | objects | sound | dropped |
|---|---|---|---|---|---|---|---|
| **race** | **30.8** | 28.3 | 3.7 | 6.42 | 7.1 | 3.2 | 0 |
| tris all | 31.6 | 29.1 | 4.3 | 6.44 | 6.9 | 3.3 | 0 |
| night | 34.9 | 29.8 | 1.4 | 6.43 | 8.0 | 6.1 | 3 |
| rain | 32.5 | 29.1 | 2.8 | 6.43 | 8.8 | 3.4 | 2 |
| freecam | 32.2 | 28.8 | 3.2 | 6.41 | 7.4 | 3.3 | 0 |
| low 256 | 27.2 | 23.8 | 2.2 | 6.52 | 6.5 | 2.8 | 0 |
| high 384 | 33.0 | 30.8 | 4.8 | 6.44 | 7.0 | 3.5 | 0 |
| **potato** | **18.0** | 13.2 | 2.6 | 5.67 | 3.3 | 2.0 | 0 |

- **Row 102 is worth 0.5 to 1.7 ms at the stops, 0.8 on the race: kept. Potato runs at 55 fps: kept.**
- **With one pixel shown the RDP needs 5 to 7 ms of its 19 to 31**: triangles, loads and modes together. The rest goes
  with pixels, so the trapezoid idea (one RDP primitive a quad) is dropped: it could save a part of those 5 to 7 only.
- Low, Normal and High still fall on one line, about 12.5 ms for Normal's pixels: some 9 ms go neither with the size nor
  with the triangles. Not explained; the RDP waiting for the RSP in mid-frame is a guess.
- **`one pixel` is 17 to 20 ms a frame**, just over the display's 16.7: at the lap and on Expert the RSP or the CPU is the next
  limit, at about 50 fps.
- Little is drawn twice: ares' counters give 86,000 to 101,000 depth-tested pixels a frame on a screen of 76,800
  (three courses, tick 900). Better sorting cannot gain much. What each pixel costs can: the depth buffer took 4.9 ms of
  the RDP at 192x144 (21 December), never measured at full size. The benchmark's `no depth` does (row 110).

### 23 December 2026, second photo (build `487176f`): row 91 confirmed, the RDP is the limit again

| Row | frame | RDP busy | CPU |
|---|---|---|---|
| base | 35.5 28.0 24.2 25.9 26.5 | 32.4 25.7 21.6 23.5 24.1 | 3.5 5.0 4.3 3.7 4.3 |
| no objs | 33.0 19.9 18.6 21.1 17.2 | 30.3 18.0 16.6 19.1 15.3 | 2.4 3.4 3.2 2.9 2.8 |
| objs last | 35.4 28.3 27.0 25.8 27.2 | 32.4 25.7 21.7 23.4 24.6 | 3.3 5.0 4.3 3.7 4.2 |

| Race stage | frame | RDP busy | wait | sim a tick | objects | sound | dropped |
|---|---|---|---|---|---|---|---|
| **race** | **32.4** | 30.0 | 5.1 | 6.27 | 7.0 | 3.4 | 0 |
| exact AI | 33.6 | 30.8 | 2.6 | 8.22 | 6.4 | 3.5 | 0 |
| night | 36.1 | 31.8 | 1.8 | 6.30 | 8.2 | 6.8 | 1 |
| night dry | 34.3 | 31.4 | 4.2 | 6.31 | 7.8 | 3.6 | 0 |
| rain | 34.0 | 30.9 | 4.0 | 6.31 | 8.7 | 3.6 | 1 |
| freecam | 33.8 | 30.5 | 4.7 | 6.28 | 7.3 | 3.5 | 0 |
| low 256 | 28.8 | 25.8 | 3.3 | 6.41 | 6.7 | 3.0 | 0 |
| high 384 | 35.0 | 32.6 | 6.3 | 6.29 | 7.1 | 3.7 | 0 |
| speed X1 | 34.1 | 30.1 | 4.8 | 6.88 | 6.9 | 4.0 | 5 |
| speed X2 | 38.1 | 31.0 | 1.5 | 8.26 | 7.9 | 5.7 | 14 |

- **The race is at 31 fps (32.4 ms), night at 28 (36.1, from 45.2)**: the simulation went from 10.38 to 6.27 ms a tick.
  The far opponents' simpler AI is 1.2 ms of the race. The CPU has about 5 ms a frame to spare; the RDP sets the pace.
- **Of the RDP's 30 ms, about 12 are pixels** (Low, Normal and High on one line) **and 18 do not depend on the
  resolution.** The triangles' own cost is what is left: about half of the scenery's cover 4 pixels or fewer, a quarter to a
  third 1 or none, 0.1% of the picture together (`tools/scene/rdp_cost.py` on RDP logs of three places). Row 102 drops
  them; the benchmark's `tris all` and `one pixel` say what they and the triangles in all cost.
- **Night's echo is 1.8 ms** (`night` less `night dry`): kept.
- `Bgrd` +11.5 ms of RDP: the new rolling start's camera looks along the whole field (row 92), for those seconds only.
  `Blap` +4: Beginner's trees are whole again (row 93).

### 23 December 2026 (the user's photo; benchmark build `b362c69` or `7d52deb`, the table does not say): the CPU is a limit again

| Row | frame | RDP busy | CPU |
|---|---|---|---|
| base | 25.6 23.9 23.8 25.2 25.6 | 20.9 21.8 21.3 22.9 23.5 | 4.4 4.2 4.7 3.9 4.4 |
| no objs | 19.7 17.3 17.7 19.5 17.2 | 18.1 15.9 15.5 17.5 13.8 | 3.0 2.8 3.4 3.1 2.9 |
| objs last | 24.5 23.7 26.7 25.3 26.1 | 21.3 21.8 21.7 22.9 23.5 | 4.4 4.2 4.6 3.9 4.3 |

| Race stage | frame | RDP busy | wait | objects | sound | dropped |
|---|---|---|---|---|---|---|
| **race** (sim 10.38 ms a tick) | **34.0** | 30.1 | 7.0 | 6.0 | | 1 |
| low 256 | 32.7 | 25.0 | 3.7 | 6.1 | 0.9 | 1 |
| mid 288 | 33.8 | 28.7 | 4.2 | 5.9 | 1.0 | 2 |
| high 384 | 35.9 | 31.5 | 7.6 | 6.5 | 0.9 | 2 |
| night | 45.2 | 31.2 | 1.6 | 7.4 | 2.2 | 8 |
| rain | 37.8 | 29.9 | 3.7 | 8.2 | 1.2 | 5 |
| rain sheets | 38.7 | 33.6 | 5.6 | 7.7 | 1.2 | 2 |
| freecam | 37.7 | 30.3 | 7.0 | 6.8 | 1.0 | 6 |
| speed X1 (sim 10.5) | 35.9 | 28.9 | 6.9 | 6.7 | | 13 |
| speed X2 (sim 11.2) | 40.7 | 27.7 | 3.1 | 7.5 | | 31 |

- **The simulation went from 7.92 to 10.38 ms a tick**, about 5 ms more a frame, and the CPU's wait from 13.6 to 7.0. The
  arcade's full AI, on by default since 22 December, is about 1.4 of the 2.5 (18 December: 8.05 against 6.63). The other
  1 ms is not measured: Superspeed's per-tick factors (row 90, in the code with the setting off too) are one suspect.
- (Found after:) the `wait` column held the ticks run in the waits, so the CPU had less to spare than these tables say, in
  this one and in 21 and 22 December's; and `sim` held the ticks' sound, at night part of the echo. Superspeed's factors
  are not the 1 ms (0.2% of the simulation's instructions). Row 91.
- **So CPU savings show again**, against 21 December's reading: Low has 5 ms less RDP work and is 1.3 ms faster, not 6.
- **Night 36.7 to 45.2 ms**, the RDP the same: no wait left (1.6), so row 88's echo made in the waits has none to use.
  The simulation's rise explains most of it at least; whether row 88 costs anything itself is not known.
- Rain's new fog (row 87) takes 3.7 ms off the RDP and 0.9 off the frame: kept; the rest waits behind the CPU.
- Superspeed's X1 costs 1.9 ms and X2 6.7. Beginner mid-lap (`Blap`) 26.9 to 23.9 ms; the other stops as before.

### 22 December 2026 (build `4c59cd6`, the user's photo): rows 75 to 79, and the 60 fps mode's last table

| Row | frame | RDP busy | CPU |
|---|---|---|---|
| base | 26.4 26.9 23.7 24.9 25.3 | 21.3 24.6 20.8 22.3 22.9 | 4.1 5.0 4.4 3.6 4.2 |
| no objs | 20.4 19.0 17.8 19.6 17.2 | 18.7 17.5 15.6 18.1 13.8 | 2.8 3.3 3.0 2.7 2.6 |
| objs last | 24.8 27.2 26.7 25.2 26.1 | 21.2 24.6 21.7 22.8 23.5 | 4.2 4.9 4.3 3.6 4.1 |

| Race stage | frame | RDP busy | wait | objects | sound | dropped |
|---|---|---|---|---|---|---|
| **race** (sim 7.92 ms a tick) | **33.0** | 29.9 | 13.6 | 7.4 | | 0 |
| objs last | 33.1 | 30.0 | 13.6 | 7.6 | 0.9 | 1 |
| cars old | 32.3 | 29.5 | 14.5 | 6.7 | 0.9 | 1 |
| exact AI | 33.8 | 30.9 | 14.3 | 6.4 | 1.0 | 1 |
| night | 36.7 | 31.2 | 8.7 | 8.5 | 2.3 | 6 |
| rain | 37.2 | 33.5 | 14.0 | 9.1 | 1.2 | 4 |
| freecam | 35.6 | 31.6 | 14.6 | 7.4 | 1.1 | 4 |
| 60fps (160x120) | 18.8 | 13.9 | 10.2 | 3.1 | 1.0 | 1 |
| 60 192 (192x144) | 19.8 | 16.2 | 10.9 | 3.2 | 1.1 | 1 |
| 60 256 (256x192) | 22.9 | 20.8 | 13.6 | 3.4 | 1.2 | 1 |
| 60 d300 | 18.7 | 13.8 | 10.0 | 3.2 | 1.1 | 1 |
| 60 noHUD | 18.5 | 13.2 | 11.9 | 3.1 | 0.9 | 1 |

- **The race stays at 30 fps with the nearest cars in more detail** (row 79: 0.7 ms, under its 1 ms limit: kept). Rows 75
  and 76 show no clear gain of their own (`objs last` 0.1 ms on the race, up to 3 on Expert's grid); kept.
- **The arcade's full AI costs 0.8 ms: taken** (22 December; `coast=1` for the old). Beginner only is measured.
- **The free camera is 2.6 ms over the race** (it was several times it).
- **A pixel costs 0.21 to 0.28 us of the RDP** (the 60 fps lines: 19,200, 27,648 and 49,152 pixels): row 81's estimates.
- **The 60 fps mode, removed 22 December (the user) at 53 fps.** For whoever takes it up again (its code: `git show
  03ffb84:game/main.c`, `fps60`): the player alone, clear weather, no moving scenery, props or crew, 160x120 stretched,
  a flat sky, draw distance 500, small faces out from 80, back faces culled. From 40.0 ms (19 December) to 24.6 (the
  queue and row 71) to 18.8 (the half-size picture). What its tables say about the last 2.1 ms: the RDP is no longer the
  limit (13.9 of 18.8), nor the draw distance (0.1) nor the HUD (0.3). Still open: what the RSP takes (transform and
  the RDP waiting for it), so fewer triangles near the camera rather than far; the z-buffer, 5.3 ms at 192x144's size on
  21 December, by drawing the scenery sorted without it; the CPU's list work spread over the waits; a steady 60 also needs
  the worst frames, not the average, under 16.7.

### 21 December 2026 (build `92360ca`, the user's photo): the race at 30 fps

| Row | frame | RDP busy | CPU |
|---|---|---|---|
| base | 22.9 26.5 25.2 24.6 26.7 | 20.5 24.0 21.0 22.4 24.6 | 3.7 4.4 3.8 3.3 4.1 |
| no objs | 20.5 18.9 18.0 19.6 17.2 | 18.7 17.0 16.1 17.5 14.0 | 2.6 3.0 2.8 2.5 2.6 |
| rdpq cmds | 38.5 44.7 39.0 35.3 43.5 | 24.7 30.6 23.5 24.5 29.4 | 3.7 4.4 3.9 3.2 4.2 |

| Race stage | frame | RDP busy | wait | objects | sound | dropped |
|---|---|---|---|---|---|---|
| **race** (sim 8.15 ms a tick) | **32.9** | 30.1 | 14.3 | 7.1 | | 1 |
| rdpq cmds | 56.8 | 37.9 | 31.5 | 9.2 | 1.0 | 30 |
| no queue | 33.4 | 30.2 | 0.7 | 9.0 | 1.4 | 3 |
| old loop | 33.3 | 30.2 | 0.3 | 8.8 | 1.4 | 3 |
| night | 35.2 | 30.9 | 10.0 | 7.8 | 2.1 | 4 |
| rain | 36.7 | 33.5 | 15.2 | 8.6 | 1.1 | 3 |
| car lod | 32.8 | 30.0 | 15.1 | 6.8 | 0.8 | 2 |
| far 120 | 32.8 | 30.0 | 14.7 | 6.9 | 0.8 | 1 |
| no HUD | 31.6 | 28.7 | 17.5 | 6.8 | 0.6 | 2 |
| 60fps | 24.6 | 22.5 | 15.4 | 3.5 | 1.0 | 1 |
| 60 noHUD | 23.5 | 21.3 | 16.4 | 3.4 | 1.0 | 1 |
| 60 s.6 | 22.1 | 18.8 | 12.9 | 3.4 | 1.1 | 1 |
| 60 noZ | 19.3 | 13.9 | 10.7 | 3.2 | 1.0 | 1 |
| 60 notex | 21.8 | 19.1 | 12.5 | 3.4 | 1.1 | 1 |
| car 1tex | 32.6 | 29.3 | 14.2 | 6.8 | 1.0 | 2 |

- **The race: 58.6 to 32.9 ms, 17 to 30 fps**, 98 dropped ticks to 1.
- **Row 71 is nearly all of it**: with it undone the race is 56.8 ms, and the stops are back at their old times.
- **Rows 68 and 70 give 0.4 ms of frame** (`old loop`): the CPU now waits in place of standing in the queue, and the frame
  is no shorter, because **the RDP sets the pace: 30.1 of 32.9 ms busy.** Kept: they leave the CPU about 14 ms a frame free.
- **So CPU savings no longer show in this race's frame**, the near AI tier (row 46) included. Only fewer or cheaper
  pixels do.
- `car lod` and `far 120` (0.1 ms) and `car 1tex` (0.3 ms) buy nothing: rows 61's first two and 67 are closed. The HUD
  costs 1.3 ms, night 2.3, rain 3.8.
- **The 60 fps mode: 40.0 to 24.6 ms (41 fps).** The z-buffer is its largest cost (5.3 ms), but no one cut reaches 16.7.

### 19 December 2026 (build `6f7358d`, the benchmark with the `60fps` line)

| Row | frame | RDP busy | CPU | wait |
|---|---|---|---|---|
| base | 37.3 42.2 37.6 34.3 40.9 | 24.9 30.4 23.3 23.9 28.8 | 20.6 20.2 15.0 17.2 19.3 | 15.5 20.7 18.5 15.1 20.3 |
| no objs | 27.9 28.1 26.0 25.7 22.1 | 21.5 20.9 17.2 18.2 16.7 | 6.0 8.0 5.3 5.7 5.1 | 20.6 18.4 19.1 18.6 16.1 |

Race stage: **race fr 58.6 sim 6.64 obj 19.9 snd 1.7 dry 0 dr 98**; rain fr 66.8 obj 23.3 snd 2.1 dr 288; car lod fr 57.2
obj 18.0 snd 1.7 dr 99; **60fps fr 40.0 obj 3.9 snd 1.9 dr 7** (25 fps, against the race's 17). `far 120` and `no HUD`
show zeros: their race starts failed on the console (they ran in ares): the stages now free every car instance and
strip first, and a failed start shows as such.

- **The 60 fps mode** (row 63): 40 ms, not 16.7. Its CPU is about 12 ms a frame (sim about 2.1 ms a tick in ares, the
  console's sim matches ares within 10%; objects 3.9; sound 1.9): the rest is the RSP and RDP. The next benchmark
  splits it: RDP busy and the CPU's wait per race line, and the mode without the HUD, at 60%, without the z-buffer
  and without textures.

### 18 December 2026, third photo and three race videos (build `9fbcac6`)

| Row | frame | RDP busy | CPU |
|---|---|---|---|
| base | 37.3 42.3 37.7 34.4 41.0 | 24.9 30.3 23.4 23.9 28.8 | 21.6 19.7 16.3 15.2 19.6 |
| no objs | 27.9 28.2 26.3 25.8 22.3 | | |

Race stage: **race fr 56.4 sim 6.88 obj 14.3 snd 1.8 dry 0 dr 74**; rain fr 64.3 obj 17.1 snd 2.1 dr 229; rain oldfog
fr 66.9 obj 18.3 dr 260; rain nofog fr 59.4 obj 13.5 dr 126.

- **The music** (row 58): sound 5.4 to 1.8 ms a frame, dry 0. Kept.
- **Rain's fog bands** (row 59) save 2.6 ms of frame over the whole sheets; fog still costs 4.9 ms. Kept.
- **The videos** (Beginner, Advanced, Expert with Z+START open): frames 40 to 68 ms (15 to 25 fps); the RDP's pipe busy
  95 to 98% of the frame (read then as "the RDP sets the pace": wrong, row 71: the RDP starved for part of it); the scenery's pass 22 to 52 ms, the cars' 8 to 21; the music's
  longest gap 25 to 59 ms, dry 0.
- **Expert** (row 60): heap free down to 208 KiB, `skipped` 26 to 48 a window from 1'51" to 2'05" (the course and
  the player's car gone), then a crash: an RSP timeout (`rspq_next_buffer`, 200 ms) in the sky's texture rectangles,
  its crash screen out of memory for its own frame buffers.

### 18 December 2026, second photo (the benchmark with the `tri list` row: build `4284c83` or later)

| Row | frame | RDP busy | CPU | wait |
|---|---|---|---|---|
| base | 37.4 42.6 37.8 34.4 41.3 | 25.0 30.7 23.5 23.9 29.0 | 20.7 35.1 16.3 16.0 32.6 | 15.5 6.1 19.6 16.5 7.2 |
| no objs | 27.7 28.2 26.1 25.6 22.5 | 21.1 21.2 17.2 18.3 16.7 | 6.4 6.9 5.5 6.6 5.1 | 19.7 20.4 18.4 17.9 16.1 |
| tri list | 37.9 42.7 37.7 35.5 41.6 | 25.0 29.7 23.5 24.4 28.9 | 22.2 30.8 17.1 16.5 33.2 | 14.2 6.0 19.1 16.9 6.9 |

Race stage: **race fr 54.7 sim 6.63 obj 13.6 snd 5.4 dry 0 dr 51**; snow fr 56.2 obj 11.4 snd 5.6 dry 0 dr 105; rain fr
64.6 obj 16.1 snd 6.3 dry 0 dr 213; sim: exact AI 8.05, near AI 6.08, tgp maths 6.90, `-Os` 7.43 ms a tick.

- **Strips** (row 57): `tri list` frames 0.1 to 1.1 ms above base at four stops of five, RDP the same: a small gain,
  and less memory. Kept.
- **Full-size textures** (row 47): base frames as with halved ones the first photo (37.7 42.9 37.9 35.4 41.3). Kept.
- **The simulation:** `-O3` 6.63 against `-Os` 7.43: `-Os` dropped (row 54). Native maths 6.63 against the tables'
  6.90: kept (row 53). Coasting the far cars saves 1.4 ms a tick (exact 8.05); the near tier would save 0.55 more
  (6.08): the user's call (the AI's fidelity, row 46).
- **Rain** costs 9.9 ms of frame over the clear race (objects' CPU 2.5 of it) and drops 213 ticks: the next weather
  item. Snow 1.5 ms.

### 18 December 2026 (build `f8236b4`, the user's photo of the benchmark)

Benchmark (ms; stops Bgrd Blap Egrd E700 Agrd). The photo ends at the snow line: the table had grown past the screen
(the `all anim` row's four lines), so the rain line and the `sim ex near tgp Os` line were not drawn. Fixed in the next
benchmark ROM (answered rows and stages dropped).

| Row | frame | RDP busy | CPU | wait |
|---|---|---|---|---|
| base | 37.7 42.9 37.9 35.4 41.3 | 24.4 29.6 22.8 24.1 28.3 | 19.9 33.1 16.3 16.1 18.8 | 16.5 8.3 19.5 17.3 21.2 |
| no submit | 27.9 28.8 26.4 25.7 22.4 | 20.8 20.6 16.9 17.7 16.1 | 7.4 9.5 6.3 6.7 6.0 | 19.2 18.0 18.1 17.6 15.2 |
| old sky | 37.8 42.7 37.8 34.7 41.6 | 24.6 29.7 22.6 24.3 28.6 | 28.4 35.8 23.3 18.2 33.1 | 8.3 5.6 12.3 15.4 6.8 |
| all anim | 37.7 42.6 37.9 34.6 44.4 | 24.3 29.3 22.6 23.5 29.1 | 22.1 20.6 16.6 17.1 32.5 | 14.2 20.6 18.9 15.4 10.0 |
| no objs | 28.0 28.1 25.9 25.6 21.7 | 21.0 19.6 16.7 17.9 15.7 | 6.1 6.8 5.2 6.0 5.2 | 20.6 19.1 18.9 18.0 15.2 |

Race stage (scripted Beginner, 2300 ticks): **frame 55.1 ms (18 fps), sim 6.49 ms a tick, objects 13.6, sound 5.8,
dry 0, 61 ticks dropped** (17 December: 66.6, 7.36, 8.6, 16.4, 184). Sound split: music 2.0, effects 2.4, engine 0.8.
ULC music: frame 61.4, sound 12.3, 160 dropped. Full textures: frame 55.2. Night: frame 58.2, objects 10.3, sound 7.8,
44 dropped. Snow (the line half cut off): about frame 55.4, sound 5.9, 95 dropped.

- **The race went from 15 to 18 fps**: the sound from 16.4 to 5.8 ms a frame (row 41: VADPCM music, resident effects;
  ULC costs 6.5 ms more: VADPCM stays), the simulation from 7.36 to 6.49 ms a tick (row 52's memset and row 53's
  maths together; the `tgp` line, cut off, splits them). Native maths drives the scripted replay differently, so the
  race stage is not the same race as the 17th's.
- **The objects' cost is drawing them, not preparing them** (row 45): `no submit` frames equal `no objs` (within 0.7
  ms). The CPU's own work on them is 0.7 to 2.7 ms (no submit less no objs); the rest of base's CPU time is the CPU
  blocked on the RSP's queue. They cost 9.7 to 18.9 ms of frame and 3.6 to 12.2 of RDP: the rest, about 6 ms, is the
  RSP's (tiny3d's vertices and triangles). Next for the objects: less RSP work a car.
- **The sky** (row 50): frame unchanged, CPU 3 to 14 ms lower (old sky less base): the stops are bound by the RSP and
  RDP, so the CPU it frees goes to waiting there; in a race it is CPU time for the simulation. Kept.
- **The moving scenery near only** (row 51): Advanced's grid 44.4 to 41.3 ms (3.1 ms); the rest unchanged. Kept.
- **Half-size scenery textures** (row 47): no change in the race (55.2 full, 55.1 half).
- **Night** (row 42) costs 3.1 ms of frame: the music's echo 2.0 of it.

### 17 December 2026 (build `47b9017`, the user's photo of the benchmark)

Benchmark (ms; stops Bgrd Blap Egrd E700 Agrd):

| Row | frame | RDP busy | CPU | wait |
|---|---|---|---|---|
| base | 37.6 42.3 38.0 34.7 41.4 | 25.0 30.4 23.9 24.5 29.4 | 28.8 35.1 24.6 23.2 30.5 | 7.6 5.7 12.2 7.8 8.3 |
| half scr | 32.7 37.9 34.0 31.0 36.9 | 19.5 25.3 19.5 18.6 22.6 | 24.0 31.0 20.7 19.7 27.0 | 6.9 5.7 11.7 10.3 8.7 |
| no anim | 37.6 42.3 36.1 34.6 34.5 | 25.0 30.4 21.7 24.5 24.9 | 29.4 35.2 22.3 26.8 26.0 | 7.1 5.8 11.2 6.7 5.5 |
| no objs | 27.5 28.2 25.7 26.1 22.4 | 21.4 21.3 16.9 18.7 16.5 | 10.3 14.2 10.1 14.2 9.2 | 16.4 12.7 13.9 10.5 11.2 |

Race stage (scripted Beginner, 2300 ticks, with its music): **frame 66.6 ms (15 fps), sim 7.36 ms a tick, objects 8.6,
sound 16.4, dry 0, 184 ticks dropped**; with row 38's changes off: 66.4, 7.38, 8.7, 16.3, 0, 183. FPU traps 1.1 a tick.
Lighting, ns a face: face by face 2466, once a distinct normal 2772 (2015 without specular). Sound split (ms a frame,
what leaving each out saves): **music 11.0, effects 8.7, engine 3.9** of 16.4.

- **The race is CPU-bound by the simulation and the sound.** At 57.5 ticks a second the simulation takes 7.36 x 57.5 =
  423 ms of every second (42% of the CPU) whatever the frame rate, and the sound 16.4 / 66.6 = 25%: a third is left to
  draw. The stops (no simulation, no sound) run at 35 to 42 ms.
- Row 38's per-normal lighting is slower on the console too: removed. Far cars relit every 4 frames: 0.1 ms, kept.
- The moving scenery costs Advanced 6.9 ms of frame at the grid (RDP 4.5, CPU 4.5) and Expert 1.9: worth drawing only
  near (§6).
- The objects at the frozen stops (no relighting) still cost 14 to 21 ms of CPU (base against no objs): not the lighting.
- The music is mono 32 kHz ULC: the CPU unpacks its bitstream and the RSP's IMDCT runs as a high-priority job the CPU
  waits for (libdragon `wav64_ulc.c`); the mixer also waits on high-priority syncs. The effects (VADPCM, streamed from
  the cartridge) cost almost as much.

### 16 December 2026 (build `43d06dd`, the user's photos)

Benchmark (ms; stops Bgrd Blap Egrd E700 Agrd):

| Row | frame | RDP busy | CPU | wait |
|---|---|---|---|---|
| base | 37.7 41.6 37.9 34.8 41.5 | 25.0 29.7 23.5 24.6 29.7 | 28.7 35.3 23.9 24.2 30.3 | 7.8 5.1 10.5 7.1 7.9 |
| cull all | 35.0 39.7 37.9 34.8 41.2 | 21.8 27.2 23.9 24.6 29.1 | 27.3 32.9 25.5 23.6 29.7 | 6.6 5.5 11.2 9.4 8.7 |
| half scr | 32.7 37.6 34.2 31.8 37.0 | 19.6 25.1 19.3 19.0 22.6 | 24.3 31.1 22.7 20.5 27.9 | 6.7 5.2 9.7 9.5 7.9 |
| one tex | 34.9 38.0 35.7 33.1 38.0 | 20.7 23.4 20.3 22.0 24.6 | 25.5 31.7 23.1 22.0 26.9 | 8.3 5.1 11.5 7.9 8.7 |
| no objs | 28.2 28.8 26.1 25.9 22.5 | 22.0 21.8 17.6 18.6 17.0 | 12.4 14.2 10.0 9.4 9.2 | 14.9 13.8 14.7 15.7 12.0 |

- "one tex" (every object on one texture) saves 2.8 to 3.6 ms of frame: grouping textures is worth doing.
- The objects are still the largest CPU cost (14 to 21 ms, base against no objs).

CPU profile (Beginner, 40 cars, lap 2): nm_race_movement_step 11.2%, nm_car_guided_motion 7.5%, race_tick 5.7%,
render_begin 5.5%, mixer_poll_async 4.8%, memset 3.7%, nm_race_traffic_step 3.1%, nm_intro_speed_step 2.7%,
nm_race_camera_pass 2.5%, nm_player_longitudinal_step 2.1%, dma_wait_and_disable_interrupts 2.0%.

One Z+START report (a start, 20 cars, before the line): frame 68.1 ms (15 fps); sim 29.9, draw 26.0, sound 11.3 ms;
draw: list 2.0, sky 9.6, scenery 2.0, cars 7.1, HUD 5.2; RDP busy 40.1, pipe 66.7; 6750 triangles, 17 objects;
ticks dropped 170.3/s. The sky's 9.6 ms of CPU is new to look at.

The user: "Performance is already improved a lot. Music quality needs to be higher though - I am hearing crackling
and it sounds too low quality." Cause and fix: docs/audio.md, Known differences (the MultiPCM clamp; 32 kHz again).

### 13 November 2026

15 photos of the report on a console (build `cd6f583`), default settings:

| Where | frame ms | sim | draw | sound | RDP pipe busy | scenery / cars pass | ticks dropped |
|---|---|---|---|---|---|---|---|
| Beginner start (40 cars) | 76.4 | 34.9 | 23.5 | 17.1 | 65.7 | 32.1 / 30.8 | 8.7/s |
| Beginner mid-lap | 67.5 | 34.3 | 25.8 | 4.3 | 66.5 | 52.2 / 9.8 | 0 |
| Advanced start (20 cars) | 75.9 | 22.7 | 18.7 | 33.2 | 70.1 | 25.1 / 37.4 | 6.3/s |
| Advanced mid-lap | 64.1 | 21.0 | 24.9 | 17.1 | 62.1 | 49.1 / 9.7 | 1.9/s |
| Expert start (30 cars) | 81.2 | 29.1 | 23.5 | 27.3 | 79.1 | 45.2 / 26.4 | 8.4/s |
| Expert mid-lap | 65.1 | 30.0 | 28.3 | 4.6 | 64.1 | 50.0 / 9.8 | 0 |

Expert's start area after the field has left (7 objects): far 400 and far 250
both 53.4 ms (draw distance is no lever there); textures OFF 43.9 ms (scenery
pass 38 to 31 ms: mostly fill, not texture loads); music OFF 51.3 ms (sound
4.4 to 2.4 ms: the music costs about 2 ms a frame); cars OFF near the grid
43.0 ms.

- The RDP is busy 86 to 98% of every frame; the CPU's parts (sim, draw,
  sound) add up to the frame time too, with its waits inside "draw" and
  "sound" ("waiting" read 0.0).
- "sound" at the start lines (17 to 33 ms against 4) is the mixer waiting for
  the RSP behind the grid's cars. Since then: mixed twice a frame.
- The grid's cars cost about 38 ms a frame. Since then: a culling toggle.
- The simulation is 7.5 to 8.7 ms a tick. A steady 20 fps is the realistic
  target; a vblank lock or a draw-distance governor would not get there.
- Memory: at least 1.58 MiB free (Expert), nothing skipped, 13.7 of 64 KiB
  of stack.
- Not measured yet: half screen, point filter, near, guard band.

## 1. Z-fighting

### 1.1 Depth precision (the root cause)

- tiny3d stores each vertex's screen depth as an s16 (`rsp_tiny3d.rspl`,
  vertex attribute "Depth", offset 0x04): 15 bits over NDC [-1, 1].
- The projection is hyperbolic (`arcade_projection`, `src/render/render.c:179`)
  with near = 1.0 (`RENDER_NEAR`, `render.c:49`) and far = 800.
- depth16(d) ~ 32767 * (1 - n/d), so one depth step is about
  **d^2 / (32767 * n)** world units:

  | distance | near 1 | near 4 | near 8 |
  | --- | --- | --- | --- |
  | 100 | 0.31 | 0.08 | 0.04 |
  | 200 | 1.2 | 0.31 | 0.15 |
  | 400 | 4.9 | 1.2 | 0.6 |
  | 800 | 19.5 | 4.9 | 2.4 |

  (A car body is 1.28 units tall.) Any two surfaces closer than a step
  flicker. The far plane hardly matters; the near plane is the lever.
- tiny3d does **not** clip at the near plane (it clips at w = 0), so geometry
  nearer than `near` gets NDC z < -1, a negative depth, which the RDP clamps
  to 0: it draws in front of everything, only its own mutual sorting is lost.
  Raising near is therefore benign *(to confirm: the player's car in the
  bumper/cockpit views, the transmission screen's cars)*.
- The report's `near` toggle (2, 4, 8: `game/main.c:64`) already exists to
  try this on a console.
- `t3d_viewport_set_w_normalize` is only called once at init with near 1,
  far 800 (`render.c:1036`); it is not updated when `opt_near`/`opt_far`
  change. Update it with the projection.

### 1.2 Decal detection misses most painted markings

`scenery_decals`, `tools/scene/convert_cells.py:195-249`:

- only compares faces of the **same mesh** (`key = (fc["mesh"], ...)`);
- needs the face to lie 90% on **one** earlier face (`convert_cells.py:246`).
  A painted line crossing two road quads is not a decal. Detection runs
  before `merge_faces`, so the road is still in its small original quads;
- buckets by `round(n * 50)` and `round(d * 20)` (`convert_cells.py:220`):
  coplanar faces straddling a rounding boundary are in different buckets and
  never compared;
- compares plane distances `abs(di - dj) > 0.05` with normals only required
  to agree to 0.995: far from the origin (coordinates reach 30000) a tiny
  normal difference changes d by far more than 0.05.

Faces missed here are drawn as ordinary z-buffered geometry on top of the
road: the visible texture z-fighting.

### 1.3 Decal mode fails far away

`ZMODE_DECAL` passes where |z - zmem| is within the polygons' dz. With the
vertex depth error of 1.1 that is larger than dz at distance, so even
correctly classified decals flicker or vanish far off.

### 1.4 Cars against the road

`RENDER_OBJECT_DEPTH 0.97` (`render.c:864`) pulls objects 3% nearer. 3% of d
is under one depth step beyond about 330 units (near 1): distant wheels and
shadows sink into the road. A constant depth offset
(`t3d_state_set_depth_offset`, tiny3d `t3d.c:367`) is a constant number of
steps at every distance.

## 2. Memory overflows

- **Out of heap is a crash.** libdragon asserts "Out of memory" when a block
  being recorded needs a buffer (`rspq.c:1371`, `rdpq.c:729`). Unchecked in
  the renderer: `instance_get` (`render.c:786-796`: realloc, two memaligns,
  then `fread` into the result), `load_actors` (`render.c:672-714`),
  `render_course` (`render.c:1150-1193`). `cell_load` checks only its vertex
  buffer (`render.c:1092-1097`), not the blocks it then records.
- **The budgets are soft.** `CELL_BUDGET` (1 MiB, `render.c:1047`) and
  `ACT_BUDGET` (1.28 MiB, `render.c:731`) cannot evict what was drawn this
  frame or what the RDP has not finished (`rdp_done_with`). On a console the
  RDP lags a frame or more, so more stays resident than in ares, where the
  RDP takes no time. `cells_evict` simply returns when nothing can go
  (`render.c:1073`).
- **Per-draw copies of shared meshes.** Every draw of a mesh in a frame owns
  2 vertex copies, 2 palette sets and 2 recorded blocks
  (`struct instance`, `render.c:721-728`). Wheels, windows and shadows are
  drawn tens of times a frame.
- **Each chunk is recorded twice** (full and far: `render.c:1103-1104`).
- **Results art at the finish.** About 1 MB is loaded while the course, cars
  and HUD are still in memory (`game/main.c:356`); Expert had about 1.7 MiB
  spare before fragmentation.
- **Fragmentation.** Blocks (64-word minimum chunks), vertex buffers,
  palettes and per-effect `wav64_load`/`wav64_close`
  (`game/sound.c:77-91`) of mixed sizes and lifetimes share one heap.
- **Stack**: 64 KiB (`STACK_SIZE`, libdragon `system.c:57`), no guard, shared
  with the FPU trap handler and SoftFloat. Depth of upstream's simulation at
  -O3 not checked *(to confirm with a high-water mark)*.
- **Fragile**: `block_cap` reaches into rdpq's private block state
  (`render.c:324-346`); guarded by a layout check, but a libdragon update
  silently uncaps it (blocks then grow to 16 KiB buffers).
- Checked and found sound: TMEM use (texture sets capped at 2048 bytes,
  `convert_cells.py:582`; HUD bands `4096 / pitch`), vertex cache (64 of 70),
  object and slot arrays, the frame/ring buffer reuse (with 3 frame buffers,
  `display_get` returning implies frames up to N-2 are finished).

## 3. Frame rate

Last console figures in the history (`ab63b76`): frames 69-86 ms; RDP scenery
pass 34-63 ms; cars 16-30 ms. The texture sets, sky and sound changes since
have no recorded console figures. The RDP is the bottleneck.

- **No back-face culling**: no draw sets `T3D_FLAG_CULL_BACK`
  (`use_material`, `render.c:378`). The hidden half of every car is set up
  and filled. Model 2 normals are not reliably outward
  (`convert_cells.py` docstring, "seen_side"), so winding must be fixed in
  the converters first; cars (closed meshes) are the safe first target.
- **Scenery drawn in cell-index order**, not front to back
  (`render.c:1297-1323`).
- **Guard band** left at tiny3d's default 2 (`t3d.h:191`): large road
  polygons near the camera go through the RSP clipper. Up to 15 is accepted
  at 320 wide.
- **HUD**: an `rdpq_tex_upload_sub` per sprite band per frame, 1-cycle mode,
  re-recorded into the frame block every frame (`game/hud.c:137-186`).
  Sprites drawn about 1:1 could be copy-mode blits from an atlas.
- **Simulation**: about 7 ms a tick at 57.5 Hz, roughly 40% of the CPU. Since
  16 December it need only be a close approximation in the game build (§6). Below about 14 fps the 4-tick cap drops ticks and
  the game slows (`game/main.c:327`, `387`).
- **Sound**: `mixer_try_play` waits on the RSP's high-priority queue behind
  drawing (10-26 ms a frame measured before `d8c43be` halved it). 44.1 kHz,
  16 channels (`game/sound.c:33-34`), ULC music at 11.5% of real time.
  Probable mechanism: the RSP spin-waits on the RDP at each static-buffer
  switch (one per block run) and is not preemptible there *(inference)*.
- **Pass timing** adds six `rdpq_sync_full` a frame while the report is up
  (`render.c:1276`): the report itself perturbs what it measures.
- Minor CPU: `chunk_visible` and the table decoders (`batch_at`, `mat_at`,
  `bef`) decode big-endian bytes on every use.
- Lever not yet used: horizontal resolution (e.g. 288 or 256 wide, VI
  scaled) cuts fill by 10-20%.

## 4. Stability

- Frames are unpaced: each carries 2-4 ticks, varying, which shows as judder;
  ticks are 57.5 Hz against a 59.94 Hz display.
- Starting an effect opens its file from the ROM mid-race
  (`play_effect`, `game/sound.c:77-91`): a possible hitch and heap churn.
- Nothing sheds load when a heavy view arrives; the only response is dropped
  ticks.
- Crash sources: section 2.

## 5. Plan

Order: measure, then z-fighting and memory (correctness), then speed.

1. **Measure (console).** With Z+START on each course, start line and
   mid-lap: the report as is; cars OFF; scenery OFF; z-buffer OFF; half
   screen; textures OFF; near 2, 4, 8. Add to the report: stack high-water
   mark, peak heap, largest free block.
2. **Z-fighting.**
   1. Near plane 4-8 (pick from 1.1's console check); keep W normalisation
      in step.
   2. Rewrite `scenery_decals`: candidates by true point-to-plane distance,
      across meshes of a cell (and neighbouring cells), coverage against the
      **union** of the faces underneath, layers (decal on decal) in order.
   3. Faces that overlap but are not covered: a depth offset instead of
      decal mode. In far blocks: decals by depth offset too, or left out
      when small.
   4. Cars and shadows: a constant depth offset in place of the 0.97 scale.
3. **Memory.**
   1. Hard budgets: when a cell or instance does not fit, skip it for the
      frame instead of asserting; null-check every renderer allocation.
   2. One vertex buffer and block per shared mesh where the colours match
      (wheels, shadows, windows); one block per chunk with a far cut
      instead of two.
   3. Fixed-size pools for blocks and vertex buffers.
   4. Free the cars and far cells before the results art loads.
   5. Open the effects' files once per race.
4. **Frame rate.**
   1. Winding fixed in `convert_actors.py`, then back-face culling for cars;
      scenery after, where `seen_side` is unanimous.
   2. Chunks sorted front to back.
   3. Guard band widened.
   4. HUD in copy mode from an atlas, its block recorded only when it
      changes.
   5. Mixer at 32 kHz, channels trimmed; mix when the RSP is idle.
5. **Stability.**
   1. Presentation locked to whole vblanks (30 fps, falling to 20).
   2. A governor: draw distance, the far-detail distance and the cars'
      level-of-detail thresholds follow the measured RDP time, so ticks are
      never dropped.

Each step: ares against the frozen start-line frame (test switch `freeze`) and the
race test (its hash only flags a gameplay change; see §6), then the console report.

## 6. Hand-off for a new session (updated 25 December 2026)

### Where things stand

- **Branches.** The work is on `dev` (renamed by the user from `claude/n64-performance-optimization-7z4ozu`, 16
  December). A local session works on `dev` and pushes `dev`. Cloud sessions also pushed to a session branch of their
  own (`claude/...`, the last one `claude/youthful-wright-ke633h`, the same commits as `dev`); the user deletes those
  on GitHub. `main` is the default branch: fast-forward it to `dev` only when the user asks (last done 24 December, late, with
  rows 130 to 153 and this update of the documentation).
- **The user's notes for Claude.** Cloud sessions keep seven notes in their own memory, which a local session may not
  see; all are rules here too: no benchmarks or timing comparisons in ares (CLAUDE.md); small changes are batched, the
  user told when to run a benchmark and test it all at once, no ROM sent for each; the near AI tier is on for two players and
  deferred for one (below, "What to do next"); the 60 fps mode was removed on 22 December, its results and ideas kept (§0, rows 63 and 77);
  the Saturn-adverts version was halted and undone on 23 December (docs/saturn-revision-notes.md); the game comes in two
  versions, with and without the Saturn's soundtrack, and every change goes into both (CLAUDE.md); ask for the
  release's name before a GitHub release.
- **Latest work (newest first):** 25 December, later: the user's seven last tasks (rows 155 to 159: the reset's hang, night's lines, the benchmark's settings, the menus, the rain). Before: the scenery by distance, for Beginner's avenue of trees (row 154). 24 December, night: the user's list of 20 (rows 144 to 152, the profile made again after it: 153): a full reset, engine rumble, RESIZE
  SCREEN, MIRROR MODE, head to head, the time trial's tables, Superspeed in the attract, the tornado, night's and autumn's pictures.
  Before: the game's own benchmark on the boot menu's L (row 140), the trees cheaper
  (row 141), and memory in one piece between races (row 143). Before: Potato at Low's size (row 139), a leak of row 133's fixed (row 138), the near AI
  tier for two players, and cars being lapped on the arcade's steps beside you in every mode (row 137). Before: the study of the caches and the microcode (§0, "The study"): the cars lit
  by the RSP, code compiled and placed by a profile, the cars' records in cache-line order, less sky, a quiet wait (rows 130 to
  136), and autumn's low light on the cars in a race, which row 114 had left out by mistake. Before: the ROM from 43 to 26 MB, all sound in mono (row 129). Before: Sky High and Pounding Pavement loop at half their length, the same music (6.8 MB less ROM, docs/audio.md), and a
  second version of the game with the Saturn's soundtrack (row 128).
  Before: the user's list of 13 (rows 119 to 127: two pages of options, Direct
  Boot, Change Controls, the sound test, filtering off, Superspeed eased, autumn's windows, sound effects off, Potato at
  208x156, both languages in one ROM, Disable Custom Content). **The user has the game and the Saturn version of `1fb1513`**
  (24 December, late: the list of 20, rows 144 to 153) and the benchmark ROM of `8fdd8a0`; the photo of `1fb1513`'s benchmark came the same night (§0), no other answer yet to them, to `9c5a3e7`, `da9a4cd` (it leaked, row 138), `13d7cfb` or `7a01c95`. Before: scenery without depth (row 117), cheaper ticks for two players and in
  slow frames (row 118), multiplayer (row 116). 23 December, late: autumn, nothing falling under cover (rows 114, 115). Evening: the user's second list (rows 102 to 109: small triangles, Potato, safe
  saves, all music off, night's lines, the attract's and the race's first sounds, Spectator). Before: the list of ten (rows 92 to 101: Beginner's intro camera and trees,
  engine volume, music through the load, the settings' four pieces, Superspeed's contacts, the car select's light, night
  lamps, the tunnel's light, the player's shadow); the simulation and night (row 91). 22 December: the scenery's light by the side seen (row 89); night's echo and headlights
  off the critical path (row 88); rain's fog by the RDP itself (row 87); the resolution on every screen but the settings (row 86); the cars' palettes
  kept (row 85); Expert's birds, horses and statue, the spin's smoke, the glass of Beginner's stands (row 84); the music
  of the settings and the pause, the weather in the attract (row 83); the victory lap, Pounding Pavement by a C button
  (row 82); the resolution setting, and the 60 fps mode removed (row 81); night's headlights (row 80); the nearest
  opponents in more detail (row 79); the arcade's full AI. The user has ROMs of these (docs/console-checklist.md). 21 December: the race's ticks run while the renderer waits for the RDP (row 68),
  scenery read ahead in those waits (row 69), the cars' texture loads measured (row 67; the benchmark's `car 1tex`).
  20 December: the course props (cones) knocked over and tumbling, in races and the
  attract (row 66); night's music through a room reverb (row 65: `game/room_reverb.c`, the
  benchmark's `night` line back to measure it). 19 December: the attract runs live (row 64: the ROM from 60.2 to 51.2 MB),
  with three heap fixes found on the way (the strips kept by `eb38c9a` leaked about 15 KiB a scene; a failed attract
  start left the cars and course loaded; the attract's music started after the large loads); `633223e` the benchmark splits the 60 fps mode (RDP busy and wait a
  race line; `60 noHUD`, `60 s.6`, `60 noZ`, `60 notex`) and clears the heap before each stage (two stages' starts
  failed on the console); `6f7358d` the 60 fps mode (row 63); `eb38c9a` the free camera's lag: the cars' strip tables
  kept when their instances go (the free camera rebuilt them 3 to 10 times as often); `878bdbd` night's echo louder
  and later (0.34 s, 0.32/0.55), the report on L, Z+START restarts at the settings screen from anywhere (`game_poll`,
  a `longjmp` to `main`; each screen frees what an interrupted run left before loading); `4a58730` the pit crew's
  wheels off the car (`nm_pit_drawn_player`); `acedec5` the windows' reflection runs down when driving straight (the
  phase on the first texture coordinate); `073aa35` the engine 3 dB quieter. 18 December: snow's Santa voices removed (row 48, the user, 18 December); the engine muted over
  the results and GAME OVER; the attract's car windows reflect (window glass flagged in AFR3, the reflection driven
  by the camera); the time trial (row 62: the player alone, a settings row, no "/40" on the HUD); Expert's vanishing
  course and car fixed (row 60). Before: large meshes drawn in parts, the batches out of view skipped (row 44); rain's
  sound; weather: snow and rain with rain's fog, the settings row WEATHER (row 43);
  the crash switching the music channel from ULC to VADPCM fixed; night (row 42: the settings screen, darkened colours, a night sky with a moon,
  headlight pools, the music's echo; the benchmark's `night` line); the race music as VADPCM, the race's frequent
  effects resident, the benchmark's `ULC music` line (row 41). Before: the cars lit once a distinct normal and far cars relit at most every 4 frames, the benchmark's lighting timer fixed and its race stage run new against old (row 38); opponents behind the player coasting from 5 profiles, the self-test and m2segment's checks relaxed inside patch 0007, a Makefile race under `-j4` fixed (row 39). Sent to the user: the game and benchmark ROMs with docs/console-checklist.md. Earlier: the start's signal sounds (row 36) and the select's cars drawn with
  perspective (row 37); the player's physics steps in place (row 35, upstream patch 0007, race-test hash
  unchanged); `1c5fd46` the cars' lighting maths and the benchmark's lighting row (row 34); `5cc5bf2` the start's
  tyre smoke and every kit note's velocity (row 33). Earlier: the benchmark's `no anim` row and race stage (dry count, sim per tick); `7807497`
  the crash on the third race in a row fixed (row 31) and the cars' instances no longer rebuilt every few seconds
  (row 32); `ce6e016` Expert's windows by bearing (row 8) and room for the whole pit crew (row 11). Sent to the user:
  the game and benchmark ROMs with docs/console-checklist.md. Earlier: `226f666` README rewritten for the playable state (also on `main`); `4088da4` scenery texture grouping measured and dropped (§7 row 30); `2efb1b6`
  runtime test switches; `3b0091b` the frame's parts in the ares log; `32939a9` sound without the MultiPCM clamp, 32
  kHz, ULC 85 (docs/audio.md); `43d06dd` moving scenery (row 20); `0e885d2` slot glass and checker faces; `0c2deca`
  the Advanced tunnel's window swap (row 12).
- **Console, 16 December** (§0 has the numbers). Confirmed fixed by the user: cars sinking (1), seams (2), stand
  windows (3), flickering signs (4), the Advanced tunnel's lighting (7), rumble (14), pause (15), start signal (18),
  the HUD (19, 21), the car-select and "start your engines" backgrounds. The user: "Performance is already improved
  a lot." **Decided: 32 kHz audio stays** (the user, 16 December; the 22,050 Hz build is not an option to offer
  again). Not yet answered (docs/console-checklist.md, sent with the last ROMs): the crackle at 32 kHz and the
  report's "dry" count, the moving scenery's cost, the tunnel windows, the near and far
  opponents, three races in a row.

### The user's list of 24 December, third (20 items)

All built, sent in `1fb1513`: rows 144 to 152 (their words are in git, `git show 1402ca5:docs/performance-plan.md`). Kept from it: "When I am ready to
create a release on github, ask me what I would like the name to be" (the label says Prerelease until then).

### What to do next, in order

**The game's own benchmark on the console** (§0, 24 December, night, build `1fb1513`): 35.5, 41.2 and 40.0 fps over whole laps of
Beginner, Advanced and Expert, 24 to 29 in the slowest two seconds. Beginner's avenue of trees (24 fps, the RDP 38 ms) has row 154, built
on 25 December: its photo against `1fb1513`'s says what it gave. **Next: the dips on the other two where RDP and CPU wait for each other.** Two players: 12 (older build). Still wanted: the photo with rows 117, 118 and
129 to 136 (the benchmark ROM of `8fdd8a0`):
- `race` against `cpu light` is row 133, `all sky` at the stops against `base` row 134. Rows 130, 131, 135 and 136 have no line
  of their own (they are the build itself): they show in every line's `t`, `o` and `s` against the photo of 24 December.
- `near AI` is back as a race line: what the deferred tier (row 46) would give now.
- `race` against `all depth`: `no depth` gained 7 ms of frame, so about half of that on Beginner is a fair guess (39% of its
  scenery; the courses with 66% have more to gain). If it is much less, look at the batches (some 5 to 20% more of them).
- `2 players` against 81.5, and `2p near AI` (since row 137 the game's own: a newer benchmark has it as `2 players`, and
  `2p old AI` for the one before). If two players stay under 20 fps, next is what `race_seat` copies twice a
  tick (about 2 KB each way): let the driver who went second go first in the next tick. **Four players** (the user asked,
  24 December) only once two are fast enough: two more drivers' ticks and views.
- **No line should be slower than on the last photo.** If `race`'s `o` (objects) or its worst frames are, suspect the cars'
  vertices, spread out as they are read (`vertices_read`, row 129); if the user finds loading slower, the packed files
  (`PACK` in the Makefile: leave out the large ones, the ROM has room).
- **The ROMs have room again:** 38 MB in the arcade version, 17.4 in the Saturn one. The Saturn's three songs without the
  voice would fit now (about 13 MB), but **stay out: the user's decision**, asked again on 24 December with the room there.
  Do not offer them again.
- **Open, small:** Potato on Advanced showed a line one row high across the road at 160x120, a sliver where two chunks meet;
  not seen since it is larger (rows 126, 139). The same for one picture in a two-player race (ares, 24 December): Beginner, the lower
  half, just past the start line on lap 2, the ground's colour through a crack one row high.
- **Waiting for the console:** rows 100, 104 to 109, 111 to 141 and 143 to 159; rows 80 to 84, 86, 89 and 92 to 101 by eye.
- Night's echo costs 1.8 ms. If the user wants it back: the cave made at build time, a second quiet 8 kHz piece beside each
  race piece, mixed by the RSP (about 6 MB of ROM for the four; the ROMs are 26.2 and 46.6 of 64 MB).
- **The resolution's Low** is the speed option now: 27.2 ms, 37 fps, against 30.8; Potato (row 103) at 18.0, 55 fps.
- Not worth more work: the cars' levels of detail, the far faces, the cars' textures (rows 61, 67), 2 x 2 chunks for the
  scenery's culling. The near AI tier (row 46) saves CPU, which a clear day's race no longer waits for; night and two players do.
- Still for the user to look at and listen to: docs/console-checklist.md, section 2.

1. **Speed work goes ahead without waiting** (the user, 16 December: "performance changes do not need to be based on
   z+start results. Instead make changes on your own, and when you need real-console results, give me a test rom that
   displays a results screen that I can send to you"). For console numbers, build the benchmark ROM (`GAME_BENCH`,
   docs/hardware.md §4) with a row per change to compare, send it, and ask for a photo of its table. (Expert's broken buildings: fixed, the
   user, 17 December.)
2. (Done: the pit worker without legs, row 11, `ce6e016`; the benchmark's dry count and moving-scenery rows.)
3. **Speed:** what the 16 to 18 December lists here proposed is built and measured (§0, §7). What is left is pixels, above.
   Known not to pay: grouping the scenery's textures across chunks (row 30), draw distance, a vblank lock, the sky
   (its "sky" time in the report is a wait: below), smaller scenery textures (row 47), fewer car texture loads (row 67).
4. **Recorded, not scheduled** (the user: performance over fine effects): nothing left. (Done
   since: the Beginner intro's camera (row 92), the spin smoke, the stands' glass, Expert's birds, horses and statue: row 84.)
   **Done (the user, 20 December): the cones the player knocks over** (row 66). Was: **paused (the user, 17 December): cones the cars knock over.** Cosmetic only, no effect on the race. Plan: a
   standing cone stays part of the course's scenery; when a car touches one, hide it in the scenery and draw it as
   an object (a few per course at most) tumbling with simple gravity and a bounce until it settles. The cost is
   one object a cone in motion; judge it against the next photo's "no submit" row, which shows what an object costs.
5. **Asked about: a version without the Expansion Pak.** Possible in principle, not advised now. The game uses about
   1.1 MB of code and data plus 5.2 (Advanced) to 6.3 MB (Expert) of heap while racing, of about 7 MB; without the
   Pak about 2 MB of heap would be left after code, frame buffers and stack. It would need the scenery streamed far
   more (cells kept: about 1 MB), fewer car models and catalogue (up to 1.3 MB with the colour cache), no moving
   scenery, and two frame buffers instead of three (slower). First step if the user wants it: measure what each
   course's heap holds.

### Things found that are easy to lose

- **After a change to much of the code a race runs, the profile and the code's order are made again** (docs/building.md, "The
  profile"): out of date they still build, a little slower. Trace only a build made whole with the profile in place: an order
  searched on a half-old build did not hold (24 December).
- **A loop that waits must not touch memory much**: the RDP waits for the same bus (row 136, `wait_step`).
- **`race_frame` always names its light** (`f->light`), so the renderer's own default never applies in a race: what a weather
  changes about the light goes into `race_light` (render.c).

- **A tick upstream refuses stops the race** (`GAME simulation stopped at tick N` in the log, the picture goes on without
  ticks). A negative speed index is one way (`nm_tunnel_light_step`, "scene light"): seen only in a test build that
  copied an opponent's speed into the player's car, never in a race. Expert's animals are apart: their refusal only
  hides them until the next race.
- **2D drawing goes through `screen2d_mode`, `screen2d_blit` and `screen2d_darken`** (`game/screen2d.h`), in 320x240
  coordinates: copy mode and fixed sizes are right at Normal only (row 86).
- **The audio test reads `pass=12 fail=4`** in ares (22 December): windows up to 1.75 dB from MAME, its limit 1.5. It
  checks the live MultiPCM engine, which the game does not use (docs/audio.md); not looked into.
- **`dma_read` leaves the data cache alone.** Write back and invalidate the destination's lines before it and
  invalidate them after (`data_cache_hit_writeback_invalidate`, `data_cache_hit_invalidate`, lengths a multiple of
  16, the buffer 16-aligned). Without it the moving scenery read stale frames and crashed (`anim_apply`, render.c).
- **Per-frame rdpq setup is expensive on the CPU; recorded blocks pay it once.** In ares a texture-set load set up
  immediately cost about 120 us, a palette load 30 us, a vertex load and draw 23 us; inside a chunk's recorded block
  they cost nothing a frame. Keep per-frame work in blocks (row 30's grouping failed on this).
- **The report's "sky" CPU time is mostly a wait** for the RDP: the sky's blits block on the full command queue
  while the RDP finishes the frame before (ares: attach, setup and depth clear 0.2 ms; the same blits 1.1 to 7.9
  ms). It shows the RDP is the bottleneck, not that the sky is slow.
- **The scenery's texture sets are full:** 85% of its textures are 64x64 CI4, exactly the 2 KiB of TMEM a palette
  texture may use, so one texture a set (row 30).
- **The sound crackle was in the recordings:** upstream's MultiPCM clamps each chip's sum to 16 bits (MAME's
  `put_int_clamp`); `tools/render_audio` now renders without it (docs/audio.md).
- **libdragon's `audio_init(rate, 4)`**: the 4 is a latency on a scale of 25 = 1 s, so 160 ms of buffers.
- **Compile flags:** `GAMEFLAGS` reaches `game/` only; `src/render/render.c` takes `RENDERFLAGS`. A render test
  built with `GAMEFLAGS` silently changes nothing (two texture measurements were lost to this). Test settings are
  runtime switches now (below).
- **Two kinds of object addresses in upstream's world export:** a clock group's frame pointers are *list*
  addresses (through `objects/lists.txt` to an instance, then `instances.txt` to its mesh: upstream's
  `export_lists` / `clock_frames` do it, `tools/scene/world_clock.py`), while the slot machine's reel pointers in the
  `sources` rows are *model* addresses (`instances.txt`'s second column, `tools/scene/world_actors.py`).
- **Where things are on the scripted Beginner race** (for frozen frames): the slot machine is nearest at ticks
  100 and 1240 (its reels and glass in view at 1235); the start line at 40; the stands' windows at 700. On
  Advanced the animated flags and banners are in view at ticks 400-408 (self-driving, `course=2 throttle=1`).
- **Before a build, no earlier one may still be running** (`pgrep -a make`). On 24 December a conversion that hung (a tool
  fed a file in a new layout) went on for half an hour after its build had been given up, then deleted a scenery file
  that later builds had made; they made it again, the same.
- **What the ROM holds packed is opened with `asset_fopen`** (forward only: no `fseek`), never `fopen`: a loader that finds
  "DCA" at the start of its file was missed. Upstream's loaders get it by a forced include
  (`src/platform/packed_fopen.h`).
- **To compare what the mixer plays with a decoded file**, read its output uncached (`UncachedShortAddr`): the RSP writes it
  behind the cache. The mixer is a sample ahead of the CPU's decoder; the console's 32 kHz is 31,995 Hz.
- **The upstream sources are a submodule:** change them through `patches/upstream/` or, for host tools, a build-time
  copy (as `tools/render_audio/Makefile` does for the MultiPCM).

### Building ROMs for the user

The user builds and tests **USA** only (`REGION=USA`) on a console with the Expansion Pak and a flash cart that takes
the 26 and 46.6 MB ROMs. Built ROMs go in `out/` (ignored), are sent with the checklist (`docs/console-checklist.md`, kept up to
date), and are never committed. Commands, with `N64_INST=/opt/libdragon`:

| ROM | How |
|---|---|
| `out/sloptona64-usa.z64`, the game | `make game REGION=USA` |
| `out/sloptona64-saturn-usa.z64`, the same with the Saturn's soundtrack | `make game-saturn REGION=USA` (always both: CLAUDE.md) |
| `out/sloptona64-bench-usa.z64`, the benchmark | `make game REGION=USA GAMEFLAGS=-DGAME_BENCH` (docs/hardware.md §4) |
| `out/sloptona64-profile-usa.z64`, the CPU profiler | `make game REGION=USA GAMEFLAGS="-DGAME_SAMPLE=2300 -DGAME_SAMPLE_ALL"` (hardware.md §5) |
| the race test | `make racetest`; run it in ares (`tools/run-ares.sh sloptona64-racetest.z64 --timeout 300`, about 100 s): `RACETEST hash=8619a63dc931b76e` |

- Make does not track `GAMEFLAGS`: run `touch game/*.c src/render/render.c` before each build with other flags, and
  build the plain game last so `sloptona64.z64` is the normal one.
- `cars.act` / `cars.vtx` / `cars.cat` (the catalogue, with the moving scenery's `cars.anm`) alone: `make build/game/filesystem/cars.act REGION=USA`.
- The demo ROM (`sloptona64-demo.z64`, `DEMOFLAGS` for the older checks not yet converted) rewrites
  `sloptona64-demo.eeprom`: `git checkout sloptona64-demo.eeprom` after building it.
- Send ROMs at milestones with a screenshot or two; say what to test and what to photograph.

### Testing in ares: the methods that work

- **Test switches, no rebuild** (docs/testing.md; the user's rule: new test settings are switches, not flags):
  `python3 -I tools/test_opts.py sloptona64.z64 OUT.z64 course=2 throttle=1 freeze=400 report=1 ...`; the names are in
  `game/testopt.h`. The scripted Beginner race (`course=0 script=1`) is the same every run: compare options on it.
- **Running:** `ARES_DISPLAY=:97 ARES=/home/user/ares/build/rundir/bin/ares tools/run-ares.sh ROM --timeout S
  [--until TEXT] [--shot PNG]`. ares runs at about a third of real speed on this 4-core machine with no GPU (240 s
  covers about 80 s of racing). Two runs at once work on separate displays (`:97`, `:98`), each at about two thirds
  speed.
- **Screenshots:** crop the ares window to the game with `(118, 82, 868, 657)` (750x575). Compare two with PIL
  (pixels differing by more than 24 in grey).
- **Frame rate:** the log's `GAME tick N: X fps` lines; compare the same tick windows, never whole runs of different
  length.
- **Where the frame's time goes:** the log's `GAME parts ms:` line (sim, draw, sound; list, sky, scenery, cars, HUD),
  each report window.
- **RDP work:** `ARES_RDP_COST=1` prints `RDPCOST c0 ... c9` a frame: pixels (1-cycle, 2-cycle, copy, fill), z
  pixels, read pixels, texture load bytes (c6), palette entries (c7), triangles (c8), rectangles (c9). Skip the first
  200 frames. The console pays per load (pipeline stalls), not per byte.
- **Crashes:** `/opt/libdragon/bin/mips64-elf-addr2line -f -i -e build/sloptona64.elf ADDR`.
- **Temporary measurement code:** mark each line `/* DBG */`, keep a copy of the file in the scratchpad, restore it
  and check `grep -c DBG` is 0 before committing. Do not edit sources while a background build or run uses them.
- **ares is a check, not the reference:** its RDP draws instantly, so RDP time comes only from the estimator
  (docs/testing.md, refit after each console bench) and the user's photos.

### Setting up a fresh machine (local or cloud)

Read `building.md` and `testing.md` first.
- **Toolchain.** Build libdragon preview `39d0d60`'s toolchain into `N64_INST` (cloud sessions used `/opt/libdragon`),
  then libdragon and `extern/tiny3d`. `git submodule update --init --recursive`, then apply
  `patches/upstream/*.patch` inside `extern/daytona-arcade-recomp` in two parts, with `m2segment` built between them
  (`building.md`, "Upstream's host build": it does not compile with all of them).
- **ROM set.** It is not in the repo: the user's `daytona93.zip` (since 23 December one that holds everything:
  `building.md`), and for the second version their image of the Saturn disc, in `~/roms/saturn`. Never
  committed, nor anything converted from it (`build/`, `assets/`, `*.z64` are ignored).
- **Host build.** Upstream's host build needs `-DM2_GEN_ROOT` (not `M2_GEN_DIR`).
- **Audio.** `make -C tools/render_audio`, create its output directories, render (building.md, Audio).
- **Python.** The scene tools need pyelftools and numpy; PIL for screenshot checks.
- **Emulator.** ares from source with the patches in `tools/ares/` (the RDP cost patch for `ARES_RDP_COST`); set
  `ARES` to its binary (cloud: `/home/user/ares/build/rundir/bin/ares`). `make check`, and the race test's hash
  `8619a63dc931b76e`.
- **A build folder from before 19 December** (the attract recorded): its `build/game/filesystem/intro*.{act,afr}`
  must go (moved or deleted by the user: the ROM packs that folder whole) and `intro*.cam` move to
  `build/romdata/export/attract/`; `build/game/main.d` names the removed `game/cinematic.h` (drop that name or the
  file). Then rebuild with `make game REGION=USA -W build/game/filesystem/test.opt` (make does not see files leave).
- **Before a build with other flags**, `touch game/*.c src/render/render.c` (Make does not track `GAMEFLAGS`: a game
  build once reused the benchmark's objects).

### Working with the user

- Speed first, then fine effects; music quality matters (the crackle was a top complaint).
- **Nothing needs to be bit-exact** (the user, 16 December: "I am ok with gameplay being a close approximation to
  the arcade instead of bit-exact", then "no race tests need to be bit exact - everything in this project does not
  need to be bit exact"). Approximations need no define and may go into the shared code; the race test's hash
  (`8619a63dc931b76e` until then) only flags that gameplay changed: update the expected hash in the same commit and
  say why. The race must still look, sound and feel the same: the same lines and speeds, lap times within a small
  margin (compare a lap in ares with the recorded arcade race). The self-test's bit-for-bit FPU and the audio test's
  reference renders may also be relaxed to "close". Candidates (measure with the benchmark ROM): the simulation
  without `STRICT_FP` (keep a trap layer so a NaN or denormal cannot stop the console, e.g. flush denormals to zero
  instead of SoftFloat), the far-opponent approximation for more of the field, fewer full ticks for the costly parts
  of the player's own physics.
- Commit and push when safe (a hook asks for it at each stop). Never commit ROM data, anything converted from it, or
  built ROMs.
- The user switches the "ponytail" plugin mode themselves (`/ponytail off`, `lite`, `full`); follow the level they
  last set.
- The user builds and tests USA only; 32 kHz audio stays (decided 16 December).
- The user tests on the console in sessions: batch what to check into the checklist, as few photos as possible.

## 7. Problems the user reported from the console (December 2026), and how to observe each

Observe first, then fix. The tools:
- **Frozen frames.** The test switches `course` and `freeze` (`tools/test_opts.py`) in ares, with `--shot`.
- **The arcade's own frame at the same tick.** Upstream `m2segment --dump-frames` (its `frame_NNNNN.rgb` bytes are blue, green, red, then a pad byte: read them as BGR, or the sky comes out red).
- **RDP cost.** `RENDER_RDPLOG` with `tools/scene/rdp_cost.py`.
- **Timing on the console.** The L report (on Z+START before 19 December).

Each finding goes in this table before any change.

| # | Problem | Likely cause (to confirm) | How to observe |
|---|---|---|---|
| 1 | Cars sink into the road | §1.4: `RENDER_OBJECT_DEPTH` 0.97 scales depth, so far wheels and shadows lose to the road | Freeze the start line (all cars on the grid). Screenshot with z on and with z off: if the cars are whole with z off, it is depth, not the pose. Compare against the arcade's frame. **Checked in ares** (Expert, frozen at tick 500, the free camera beside the player's car, `GAME_NO_ZBUF` for z off): close up on a level road the car is whole with z on (wheels round, nothing cut at the road), so the scaling and offset hold there. Still to find: where it shows on the console (a photo with the distance and the spot: bank, kerb, far cars), then the same check there. |
| 2 | Seams in the road. The user's console photo (Beginner, first turn) shows one straight hairline across the whole road, olive on the left and blue on the right: whatever was drawn before the road shows through | **Found** (second attempt): chunk borders. Each chunk has its own 16.16 matrix (`chunk_matrix`, `src/render/render.c`) and its vertices were stored at up to 64 times the arcade's units; the matrix's rounding error is multiplied by the scaled positions and differs from chunk to chunk, so a vertex two chunks share landed apart in each. Reproduced in ares at the photo's spot (Beginner frozen at tick 700, `GAME_NO_SKY`: black dashes across the grass and road); the far cut ruled out (`RENDER_NO_FAR_CUT`, the same dashes). The first attempt, welding T-junctions, closed almost nothing and re-mapped the texture of the curved road's faces (white streaks at tick 1000): removed | **Built**: `MAX_SCALE` 2 in `tools/scene/convert_cells.py` (half an arcade unit): the dashes are gone at tick 700, the road at tick 1000 is as before; scale 1 also closes them but coarsens the shapes. Lowering the scale only shrinks the matrix error, so no new wobble. To confirm on the console |
| 3 | The windows above the stands (Beginner) are missing. The user's photos: in the arcade the building over the stands has panes of light grey glass over clouds; on the N64 only the frame is drawn, the panes fully transparent | The panes are not in the scenery table: they are a world object of the course's actor table (one of 64 models by the camera's bearing, handler 223b08: the reflection), with cutout grey frames on exactly the same quads. The first attempt's half-coverage faces are 277 low panels around the oval (1-13 units high), still drawn as glass (kind 5) | **Fixed, all courses.** `make` runs upstream's `prepare_world_objects.py lists`/`sources` and `m2segment --export-native-objects` per course (`build/romdata/export/world*`); `convert_cells.py --world` bakes the static kinds: Beginner's glazing, sign towers, gantry board and 10 cones (+492 triangles), Advanced's 15 and Expert's 35 props (+862, +1642), each prop lifted onto the ground under it (`ground_height`: upstream leaves the ground to run time). The frames, the same size as their panes, are decals; so are 392 cutout overlays on Beginner's stands that exactly cover an earlier face (they z-fought: maybe part of #4). Checked in ares at Beginner tick 700 against the arcade photo; every prop's base within 0.1 of the ground. Since done: the glazing by the camera's bearing (row 84), the board (row 20), falling props (row 66), the actors (row 84); the kind-5 panels not yet checked against the arcade's frame |
| 4 | Signs and roadside objects flicker | §1.1 depth precision and §1.2 missed decals (coplanar faces drawn as ordinary geometry) | **Measured (converter, all courses).** Coplanar overlaps between different meshes: almost none (4, 2, 10 pairs, nearly zero area). Faces 0.05-0.6 units in front of a parallel face they overlap: about 400 a course, the arcade's sort keeps them on top, the N64's depth buffer cannot at a distance. Changed: an upright one wholly on the face behind it, every corner in front of it as the camera path sees it, and on the next layer only (no face between), is moved onto that face and drawn as its decal (`scenery_decals` near pass: Beginner 56, Advanced 8, Expert 18; a few batches more). Kept as they were: road markings (decal depth loses a far skid mark at a grazing angle, ares Expert tick 600) and faces that cross or tilt away from the face behind (a sign's picture panel at Beginner tick 715). Frames unchanged in ares at Beginner 700/715 and Expert 600. The equal-size decals of row 3 (392 on Beginner's stands) belong here too. Next: the user's console: where does it still flicker? |
| 5 | Lag while the high scores show | **Found** (ares, the attract from Beginner, fps every 2 s by phase): the ranking (phase 5) drops to 12.5-15 fps from 30-44 just before. Two parts: the 2D layer drew every run of characters as its own `rdpq_tex_blit` (a TMEM load each, hundreds a frame: each character is 3 runs), and the 3D behind it is itself slow there (about 20 fps with the layer off) | **Built** (`draw_layer`, `game/attract_layer.c`): the runs are gathered, each atlas row of 32 tiles (256x8 RGBA16, all of TMEM) is loaded once, and its runs drawn as rectangles, each through its own clamped tile (sharing the strip, bilinear filtering otherwise blended in the neighbouring tiles: stray lines seen in ares, now gone; the screenshot matches the old draw). Ranking frames: 15 / 12.5 fps to 17 / 17 (same scenery and sound). The 3D's part goes with the level geometry (§4 below). To confirm on the console |
| 6 | No engine sound | Not built yet: `game/sound.c` drops the engine and slip commands (`docs/audio.md`, Engine) | Log the dropped commands per race. Plan: a few looping recorded engine notes, with pitch and level from rpm once a frame (cheap). **Done (in ares; console check pending)**: the arcade's ten layers and tables (`docs/audio.md`, Engine; `tools/render_audio/engine_layers.cpp`, `game/sound.c`); level within 1 dB of the board at every rpm. Cost in ares: the race at 15 to 18 fps against 18 without (with the fast layers stored at reduced rates and silent layers stopped). On the console: the report's sound ms with and without (`GAMEFLAGS=-DSOUND_OFF`). |
| 7 | Odd lighting on the road (Advanced): in the console video (5:30-5:33, lap 1, 0'52"-0'55") the road through the canyon tunnel is nearly black, grey again after it | The light side (`seen_side`): it was voted by the attract's camera path only, which leaves parts of the course out and whose nearest views can lie below a raised road, so 2,069 of Advanced's 4,897 flat faces were taken as seen from below and got ambient light only | **Changed, waiting for the console.** `make` traces a scripted race per course (`build/romdata/export/race*.trace`: `games-A`, `inputs-advanced-finish`, `inputs-expert-finish`) and `convert_cells.py --race` adds every car's position, 3 units up, to the views `seen_side` votes with (`race_eyes`). Advanced's flat faces seen from below: 2,069 -> 953, of them 850 more than 4 units above the road beside them (tunnel roofs, overhangs). The side changes on 578 faces (Beginner), 4,056 (Advanced), 7,219 (Expert). ares at Advanced 0'48" unchanged; the demo car does not reach the tunnel in a frame I shot. Next: the user's console at that spot. |
| 8 | Broken buildings (Expert) | The far cut, the cells left out by visibility (`.dnv`), the slabs cut for texture coordinates, or faces nearer than the near plane | Freeze where they are visible, then screenshot with the far cut off and with visibility off. Compare against the arcade's frame. Not the static world objects: Expert has none but props (row 3); its animated actors (birds, figures, the statue, a model chosen by the camera angle) are #20. Since #22 the scenery's one-sided faces are culled from behind as the arcade's are: if the broken look was faces seen from behind, it is gone. **Found and fixed (16 December, second session)**: the user: the windows are dark and untextured about 20–30 s in, before the road goes under the buildings. They are the BEARING actor of Expert's actor table (handler 223bc0, cell 148): 64 frames of 168 faces, one chosen by the angle of (d, 220), d the player's x, z distance from the actor's first point (its second, angle negated, while running the wrong way; 0, 0 under a keyed camera: expert_actors.c `bearing`, props_scene.c). `world_clock.py` skipped every actor-driven group; it now keeps this one and writes the actor's points (CLK2 rows, 44 bytes); `race.c` `clock_bearing` picks the frame with float math (a close approximation). ares, Expert frozen at tick 1650: without it the frames are dark with the sky through them, with it blue panes (frame 11 at 441 units, 41 at 290). To confirm on the console. |
| 9 | Opponents should be as detailed as in the intro, above all when near the camera (the user's request, twice) | The race takes the arcade's level of detail (`presentation.detail_level`, as the intro does) and then lowers it (`game/race.c`, `car_parts`): level 1 under `GAME_LOD_LOW` 64 rows, at most level 2 under `GAME_LOD_MID` 150 rows (of the arcade's 384: a car nearly 40% of the screen tall is still capped), the level-1 body alone under `GAME_LOD_TINY` 24, left out under `GAME_LOD_SKIP` 2.5 | **Done (in ares; console check pending).** The arcade asks for its level 4 (the intro's models) for the cars near the camera; the race capped every opponent under 150 rows (of 384) at level 2 and under 64 at level 1, so a car a quarter of the screen tall was a flat slab. Now an opponent 30 rows tall or more (about 19 N64 pixels, `GAME_LOD_MID`) keeps the arcade's level; level 2 from 24, the level-1 body alone under 24 (`GAME_LOD_TINY`). Measured over the scripted Beginner race in ares (graphics time from the estimator): 0.4 ms of CPU and 0.4 of RDP a frame more; full detail everywhere would cost 4 to 11 ms of CPU and 3 to 5 of RDP (the bench's stops). The CPU half is paid back by #28's recolouring. |
| 10 | Does sound slow the game? | **Measured (ares, Expert demo, same ticks 300-2900, mean fps)**: all sound 27.8, music off 34.4, effects off 31.9, no sound at all 36.2 (`GAMEFLAGS=-DSOUND_OFF`, `-DSOUND_NO_MUSIC`): the music (ULC, stereo) costs most, the effects next. The recordings were stored at the MultiPCM's 44,643 Hz and resampled to 32 kHz by the mixer every frame | **Step 1, done**: `tools/soundtest_assets.py` resamples music and effects to 32 kHz at build time (`--wav-resample`, loop points moved by audioconv64): no resampling in the mixer, 28% fewer samples decoded, nothing audible lost (32 kHz output already); music 27 to 21 MB, effects 9.7 to 7.2 MB. Measured the same way: 27.8 to 30.9 fps, over a third of what sound cost. Next, measured each time: the music at a lower rate or mono, fewer effect pairs (`FX_PAIRS`). On the console: the report's sound time and fps before and after |
| 11 | No pit crew when the player enters the pit | **Drawn** (`crew_parts` in `game/race.c`): upstream's `nm_pit_crew_draws` (pit_crew.h: the six figures' 16 parts and held items, view space) on the ticks the crew rows draw, each model from the car catalogue, a manual twin missing there drawn as the automatic part (as practice.c). While the pit suspends the world actors, the course's chosen objects are left out too (practice.c). | Checked: every crew model (10 sets x 16 parts, both transmissions, the 3 items) is in the catalogue on all three courses. Not seen on screen: no pit recording here (upstream's `inputs-pit-P.txt` is not in the repository). To check on the console: pit on Beginner, the crew should work on the car. **The user (16 December): one worker without legs, then gone. Found**: the frame's object list held `RENDER_MAX_OBJECTS` 64; the crew alone draws up to 108 (6 figures x 16 parts, 12 items) after the cars, signal and world objects, and its parts 9–15 (each figure's legs, nm_pit_crew_tree) come last, so a figure lost its legs, then all of it. Now 256 (about 50 KB). Not seen in ares (no pit recording); to confirm on the console. |
| 12 | No sky reflection on the cars' windows or mirrors | Half done: `game/race.c` steps the reflection (`nm_reflection_step`) but throws away its update. Upstream keeps `reflection_u`/`reflection_v` from it (`code/practice.c`, `include/intro_scene.h`) and scrolls the windows' reflection texture by them (`code/render/scene/practice.c`). The N64 draws the glass as a fixed model (`nm_intro_window_models`), and Advanced's tunnel texture swap is also missing | Freeze in the cockpit view and the chase view; compare the glass against the arcade's frame at the same tick. To build: keep the offsets as upstream does, and shift the glass's texture coordinates by them each frame (a per-draw texture offset on the instance, not new vertices). Cheap: one small model a car. **Done (in ares; console check pending)**: `race.c` keeps the offsets (`NM_REFLECTION_UV`) and marks the windows (`render_object_t.scroll`: the player's glass, the opponents' window models); `draw_objects` moves those instances' texture coordinates by the change in offset (integers, in each instance's own vertex buffer; the material's reduction from `convert_actors.py`). The heading's offset goes on the first texture coordinate, the speed's phase on the second (the arcade's pairs are (V, U)): against the replayed run's arcade frames 3280 and 4080 the rear window is nearest that way (26 against 30 as named and 39 without, mean difference). Advanced's tunnel swap done too: `convert_actors.py --tunnel` writes each mesh with the windows' texture twice, the twin with the tunnel texture decoded from the Advanced race's texture RAM (header 47c9 0 0c0c 4680, wrapped and mirrored, as upstream's `tunnel_windows.py`); `cars.cat` lists the pairs and `race.c` draws the twins between NM_REFLECTION_TUNNEL and RESTORE (the player's glass and the shared windows apart, as upstream's two materials). Checked in ares with the swap forced on: the rear window turns from the sky to the dark tunnel texture. Not done: the attract's windows (a replayed trace: no car state to step the offsets from; they keep the fixed texture). |
| 13 | Japanese text: the country as a build setting (a menu row since row 127) | **Done**: `make game REGION=JPN|USA|EXPORT` (default JPN, the factory value; since row 127 `USA` or `EXPORT`, USA the default, with JPN always in). The select screens are captured from arcade runs with that COUNTRY in the board's EEPROM (upstream `tools/settings_eeprom.py`, `m2segment --nvram`) into `build/romdata/export/REGION`; `GAME_COUNTRY` picks the attract demo's text (`game/attract_layer.c`) and the race's two country voices (`game/race.c`). Checked: the title, results, name entry and GOAL art are the same in a USA run; a USA select screen shown in ares is English with mph | **HUD done**: a USA or EXPORT build makes its own HUD art (`tools/native/prepare_hud_region.py`, upstream's tool with the program's entries for bit 0 of 53e59a clear: the TRAFFIC label (a768: 2874dfe), the REVERSE message (table 236830 entry 0), and for USA the mph unit (b250: 2877a16)) from a race traced with that country's EEPROM; `game/hud.c` shows USA's speed as the arcade's b1e4 does: the speed (+34) x 230.4 / 1.6, rounded. Checked against the USA arcade's frames (TRAFFIC, mph). **Done since**: USA's warning screen after the title (attract phase 11, 320 ticks, the arcade's own frame from a USA board: `tools/scene/convert_warning.py`, `run_warning`); the time-attack hint shown whole (the select screens fitted, #19); the title taken from a board set to free play (`tools/native/freeplay_eeprom.py`: footer FREEPLAY, not CREDIT 0/3) and its INSERT COIN(S) no longer drawn (the user's request: the N64 is in free play). |
| 14 | Rumble pack support (the user's request) | **Built** (`game/rumble.c`): the player's own sound commands start pulses: a crash 9e0a7f (strength 8 of 8, 600 ms), the crash sequence's steps 9e1b7f / 9e087f, a wall hit 9e077f, the wall rub 9e0b7f / 9e0c7f and props 9e1d7f, the skids 9e257f / 9e135f / 9e247f (2-3 of 8). Opponents' quieter cues do not rumble, nor the watch mode. The motor is on n frames in 8 for strength n, set once a frame, off when the race ends | To confirm on the console: the feel of each strength, and that the arcade's recorded Beginner race (15 wall hits, 27 rubs, 56 skids, no crash) does not buzz too often. |
| 15 | Pause: START during a race pauses the game and shows a pause screen (the user's request) | **Built** (`run_pause`, `game/main.c`): START pauses only once the race is under way (phase 22, not watched); before that (menus, select, countdown) START is the arcade's as before. While racing the arcade's START is on D-pad left or right (press: recovery, slot machine; held: the CONDITION panel's zoom). Paused: no ticks, the clock rebased on resume, the frame drawn again dimmed with PAUSE in the arcade's characters (`attract_layer_text`), the audio paused, the rumble off; START resumes | `-DGAME_PAUSE_TEST=N` (with `GAME_FLOW_TEST`) pauses at tick N for 3 s without a pad: checked in ares (the screenshot of the paused frame). |
| 16 | Car damage modelled correctly (the user's request) | **Done for the player's car.** `player_parts` (`game/race.c`) picks the body `crash_model[transmission][nm_player_damage_body(damage)]` and the hood `nm_player_hood(damage)` from the damage word, as upstream's renderer does. The automatic car's 16 damaged bodies and all 8 hoods were already in the race-car export. The manual car's damaged bodies are not: `tools/scene/convert_start.py manual_crash_bodies` builds them from the automatic ones with the manual body's texture words (the same 325 faces in the same order, checked by asserts). Opponents: upstream draws only the crash overlay model at detail levels 1-2, as we already do. | Checked in ares with the damage word forced (5) on both transmissions at tick 700: the rear dents show and the manual car keeps its livery. Not checked against an arcade frame of a real crash (no scripted crash run yet); not checked: the hood view's damaged hoods. |
| 17 | Free camera on R (the user's request) | **Built** (`freecam_apply`, `game/main.c`): only the D-pad shifts (up, down); R toggles the free camera, and FREE CAMERA ON or OFF shows for 1.5 s under the HUD (`attract_layer_text`); C-left/C-right turn it about the player's car (about the world's vertical), C-up/C-down tilt it, L with C-up/C-down zoom (never inside the car); the C buttons are not the view buttons while it is on. Presentation only: one change of view applied to the view and the objects after `race_frame`, the arcade's camera running under it, so R returns to it exactly. Every cell is named and the renderer reads only those with a chunk in view (`frustum_cells`, `src/render/render.c`); the normal camera's path is unchanged | `-DGAME_FREECAM_TEST=deg` (with `GAME_FLOW_TEST`; `GAME_FREECAM_PITCH`) turns it on at tick 450: checked in ares at 0° (the arcade's view, unchanged), 90° and 150°. shortcut: the sky turns with the yaw, not the tilt. |
| 18 | No start signal (stoplight) or GO text on Advanced and Expert (the user's report) | **Done (in ares; console check pending).** The signal is 3D, drawn in view space like a HUD element (focus 280; the race's scenery uses 210), the same five ROM models on both courses, Expert one tick later: the bar `924b5f`, a prism turned about x to show its red, yellow or green lamps, and under it the number panel, one model per step: `924a8c` 3, `9249b9` 2, `9248e6` 1, `924813` GO. Beginner's rolling start has none. Upstream draws none of it | `tools/scene/convert_start.py`: `merge` adds the five meshes to `cars.act` (`cars.cat` maps their addresses); `table` writes `start1.sig` and `start2.sig`, every countdown frame's view-space matrices by race tick (Advanced ticks 5–515, Expert 6–516), cut from an arcade trace at build time. `race.c` `signal_parts` appends them after the cars, x and y scaled by 280 / the frame's focus, the whole draw scaled 0.4 toward the eye so it sits in front of the player's car as the arcade's does. Checked against arcade frames 2520, 2610 and 2700 (ticks 193, 283, 373): same place, colours and numbers. After GO one copy of the bar flies through the camera (the arcade's own 4-frame flash, frames 2725..2728): a copy that would cross the renderer's near plane is left out (its far faces drew over its near ones: red lamps, seen in a pause at tick 400). Not done: in the free camera it stays in view space. |
| 19 | The HUD more readable on a CRT TV and scaled right; nothing on any screen in the overscan (the user's request) | The HUD (`game/hud.c`, `hud_place`) puts each element's centre in a title-safe box (16..304 x 12..228) but keeps its size (the arcade's 496x384 scaled by 320/496 and averaged down once: thin strokes and small digits blur on a CRT), so wide elements can still reach the edge. The other screens (select, results, name entry, the attract's characters, the title, PAUSE and the free camera's note) take the arcade's frame scaled by 320/496 and cropped to 240 lines, with no safe area at all | **Done for the race HUD, the attract and the title** (in ares, with the 16/12-pixel box drawn over them). HUD: the whole arcade layout scaled by one factor (0.622) and moved so that everything it ever draws (arcade x 24..487, y 8..294, found by logging every sprite's extent over a race and reading upstream's layout for the lap rows) lies in the box: sizes and spacing kept (the old centre-only mapping squeezed spacing by 10%, so the 20TH/20 pieces overlapped). Attract layer: the whole 496x384 layer at exactly half size, 248x192 at (36, 24). Title: the whole screen at 216/384 into the box, its background filled out to the edges from its own bands. **Since**: the course and transmission select fitted the same way (art and the transmission screen's 3D cars: `render_frame_t.fit`, one projection for the race's crop or the fit); results, PAUSE and the free camera's note checked inside. Name entry fitted too (its art at 216/384 by `convert_results.Out(fit=True)`, its rank, times, countdown and 3D letters placed with `RENDER_FIT` in `game/name_screen.c`): every screen is now inside the box in ares. Then the console's CRT. Found on the way: name entry unpacked 29394 faces (2.5 MB) as one block, which a fragmented heap after a race could lack (a crash); now one block a model, the file freed after. |
| 20 | The courses' animated world objects | **Beginner's chosen objects done** (`tools/scene/world_actors.py`, `world_parts` in `game/race.c`): the gantry board (START/CHECK/GOAL from the laps), the five position boards above the start line (the race's order), the slot machine's three reels, the screen, the pit crew's poses, the spinning top and the turning sign, with upstream's rules (practice.c `practice_object_variants`, `practice_object_value`, `practice_object_place`), drawn when their cell is drawn. Their meshes join the car catalogue (`cars.act`); each course's rows are `worldN.obj`. Advanced's 4 crew rows too. **The frame-counter animations (`CLOCK`) done for the groups the frame counter alone drives**: Advanced's 10 (flags, banners, the two scrolling groups), Expert's 10. `tools/scene/world_clock.py` writes each group's frames (`mesh_N.anim`) and its rule (`clockN.clk`: condition, cells, window, shift, frames); `convert_actors.py` packs only what changes from frame to frame (moving points, moving uvs, the faces' normals and lit luma, materials when textures swap) into `cars.anm` (about 0.9 MB in the ROM, read with `dma_read` a frame at a time); `clock_parts` in `game/race.c` asks upstream's `nm_clock_frame` which frame each group shows; `render.c` patches the instance's vertices and re-records its block only when a texture changes. Cost in ares (not the reference), self-driving demo: Advanced mean 38.9 → 34.4 fps (the busiest windows 39.2 → 30.3, 36.3 → 30.9), Expert 0.3 to 1.9 fps lower. About three quarters of Advanced's cost is drawing the groups at all (held at frame 0: 35.5); measure on the console before tuning. Since done: Expert's groups driven by actors and the glazing by bearing (row 84), props falling (row 66). The slot machine's glass is drawn since: `world_actors.py` puts each reel list's screen-checker face (e401, which upstream's sources leave out and `slot_glass.c` draws apart) back on its reel mesh, turned as the sources turned the rest (Ry fitted from the other faces, exact to 1e-7); `convert_actors.py` keeps checker faces as glass (material flag 64: last in the mesh, alpha 1/2, depth not written, as the scenery's glass). Checked in ares at tick 1235: a translucent dark band over each reel. | Checked against the arcade's draw trace of the replayed Beginner run: the position boards show the same five cars and change on the same tick (frame 3140 = our tick 556), the reels hold the same three values every tick (frames 3632-3790 = ticks 1048-1206). In this stretch our tick n is the arcade's frame n + 2584. Picture at tick 557 against frame 3141: the boards in the same place and size. Cost in ares (not the reference): the objects part 5.5 to 8.0 ms in the busiest window, about 20% lower fps near the start; measure on the console before tuning. World objects are coloured once (`light = 3`); shortcut noted for a face seen from behind. |
| 21 | The HUD and the 2D screens at a whole-number scale: no stretching to odd sizes (the user's request) | Every 2D element is drawn from the arcade's 496x384 art stretched by 320/496 at run time (`HUD_K`, `game/hud.c`; `attract_layer.c`'s `rdpq_texture_rectangle_scaled`), so each sprite lands on fractional sizes and positions: uneven strokes, blur, shimmer as it moves | **Done for the race HUD, the attract and the title.** HUD: each sprite reduced once to its size on screen, then every upright sprite at its own size drawn texel for pixel at whole-pixel positions (only the stretched CONDITION panel and the turning needle and map markers stay scaled). Attract layer: its atlas halved at build time (each 8x8 character area-reduced to 4x4, an exact 2:1) and copied 1:1. Title: reduced at build time, copied 1:1, as before. The select, results and name screens were already converted at build time and copied 1:1; their places are #19's. |
| 22 | In the attract's Beginner intro the camera pans differently from the arcade's (the user's report) | The intro's camera is the arcade's own path, per frame, from an attract trace (`tools/scene/camera_path.py`, `attract9400.trace`, phases 3 to 7: the view matrix, the focus of each shot, the sky's scroll); `run_attract` (`game/main.c`) picks the frame by real time at the arcade's 57.5 Hz. Not yet known which part differs: the path itself, its timing (dropped or repeated frames when the N64 draws slower), the shot changes' focus (a frame late or early), or the sky's scroll against the camera | **Done**: the path, its timing and the sky matched the arcade at every 50th frame (`GAME_ATTRACT_SWEEP=50`: the cinematic held 2 s a sample; `tools/run-ares.sh --shots` shoots each; compared with `m2segment --dump-frames` at frame 181 + index) but one shot: the sideways dolly at arcade frames 1440 to 1530, whose camera runs behind the rock wall. The arcade culls a face without attribute bit 17 from behind (upstream `src/runtime/geo.cpp` check_culling) and looks through the wall; the N64 drew both sides and showed the wall's back. Now one-sided faces are their own batches, wound by their normal and culled (`convert_cells.py`, `BATCH_ONE_SIDED` in render.c; 3535 of Beginner's 5091 faces). The two things left then are done: the first 4 frames showed the recorded path's stale view (gone since the attract runs live, checked 22 December), the light in the low shot is row 89. |
| 23 | Measuring speed options needs a console photo each, which the user cannot give for every one (the user's report) | The Z+START report measures one setting at a time on whatever the player is doing, so comparing options takes a photo per option and per place | **Benchmark mode, first**: a ROM (or a menu entry) that replays the arcade's own race (the scripted fast race the race test uses: the same frames every time), measures each option below in turn over the same stretch of frames (start line, mid-lap, Expert's buildings), and ends on one table on screen: frame ms, RDP busy, scenery / cars / sound, per option. One photo then decides 24 to 28; ares checks the table is filled and the race stays bit-exact (`8619a63dc931b76e`). **Built** (`GAME_BENCH`, `run_bench` in `game/main.c`; how to run and read it: `docs/hardware.md` §4): five stops (Beginner grid and mid-lap replayed; Expert grid and tick 700; Advanced grid), seven rows (base, cull all, car cull, half screen, no world (the course's chosen objects and the pit crew; it replaced no textures, which the Z+START report's TMEM time covers), no objs, far 400), frame / RDP busy / CPU ms. Checked in ares: every cell filled, the table inside the safe area (RDP reads 0 there: ares has no RDP counters). Waiting for the console's photo. **Console photo (2026-12-15), ms, stops Bgrd Blap Egrd E700 Agrd:** frame base 37.9 41.0 38.3 38.0 39.0; RDP busy base 25.4 30.3 24.6 28.8 31.1; CPU base 29.6 33.5 24.1 26.4 26.0. no objs: frame 28.4 27.1 26.2 26.0 22.1, CPU 10.2 12.0 10.0 11.3 9.4 (the objects are the largest CPU cost: 14 to 21 ms). no world: frame 36.7 39.0 38.3 38.0 38.8 (the course objects and crew: up to 2 ms). cull all: frame 34.9 36.7 36.3 34.9 34.5; car cull: 37.7 38.2 36.3 35.6 34.9 (up to 4 ms on the grids). half scr: 32.8 35.2 34.7 33.1 34.0 (fill: about 5 ms). far 400: no change (draw distance is not the cost). Frame is 5 to 10 ms above both RDP and CPU: they wait on each other (#27). **Applied (perf 1-2)**: the cars' one-sided faces (no attribute bit 17) are now their own batches, culled from behind always, as the arcade does (`convert_actors.py` bit 14, `ACT_ONE_SIDED` in render.c); the picture is unchanged in ares. Leaving those faces unlit as well was tried and dropped: in ares it saved under 10% of the lighting (the colour cache must then also hold the view position, so moving cars recolour every frame). Next: #27. **Since (16 December, second session)**: `one tex` replaced by `no anim` (the moving scenery left out, `race_set_clock`; ares: Advanced's grid 27.0 to 21.8 ms frame, CPU 18.0 to 13.4; Beginner and Expert within 0.5); a race stage under the table (`bench_race`): the scripted Beginner race played as the game plays it for 2300 ticks, with sound and the HUD: frame, simulation per tick, sound per frame, dry (`sound_underruns`) and ticks dropped (ares: 40.4 ms, 7.72, 7.8, 0, 6). The table moved up to fit 26 lines in the safe area. |
| 24 | Hidden and back faces of the scenery are drawn (the user's question: the track's underside) | One-sided faces (the arcade's attribute bit 17 clear) are culled from behind since #22, as the arcade does; two-sided ones (about a third) are not; faces that are always covered (undersides, insides) still cost fill, and the RDP is the limit (busy 86 to 98% of a frame, scenery 49 to 52 ms mid-lap) | Count offline first (the race views of `tools/scene/convert_cells.py` give each face's seen side): faces never seen from the road dropped at build time, the rest oriented so the RDP can cull back faces; then measured in 23. |
| 25 | The 3D drawn at a lower resolution | Fill is the limit (textures off saved only about 9 ms), and the half-screen test was never measured | Options in 23: the 3D at fewer lines or a smaller window scaled up by the VI, the HUD and 2D kept at full resolution (#21). |
| 26 | Scenery drawn in cell-index order, not near to far | Far pixels drawn first are then drawn over; near first lets more of them fail the depth test | The frame's cells sorted by distance from the camera (cheap: 7 or 8 cells), measured in 23. **Already so**: `render_begin` sorts the frame's chunks by their nearest distance and runs them nearest first (render.c, `chunk_order`); nothing to switch. |
| 27 | The CPU waits for the RDP instead of working alongside it | In the photos sim, draw and sound add up to the frame time, with waits inside draw: the frame is about the sum of CPU and RDP work, not the longer of the two | Find where the CPU waits (the report's wait counters); draw frame N while simulating N+1 (the display lists already go to the RSP; the waits for a free buffer or for the RDP are what to remove). Potentially as large as 24 to 26 together; measured in 23. **First step done**: the console's benchmark showed frame 5 to 10 ms above both CPU and RDP. The objects' lighting and colouring (most of the CPU's frame) now run before the frame waits for a framebuffer (`prepare_objects`), their commands still queued after the scenery (`submit_objects`); the picture is unchanged. The benchmark gained a wait ms block (the CPU's waits for a framebuffer or a finished frame) and lost the settled car cull and far 400 rows. Console photo (2026-12-15, after it): frame base 38.0 38.7 37.5 36.8 36.0 (was 37.9 41.0 38.3 38.0 39.0), wait 6 to 13 ms; RDP busy 24 to 27, CPU 23 to 31. Gained 1 to 3 ms; the rest of the wait is the RDP side. The same day's videos of the race (Beginner, Z+START, scenery on and off) put the game's frame at 58 to 100 ms: sim 27 to 37, draw 12 to 29, sound 15 to 37, adding up. Sim and sound grow with the frame (the sim is 7.5 ms a tick at 57.5 ticks a second; sound mixes as much audio as the frame lasted): together about 70% of real time, so the frame cannot fall far by drawing faster alone. **Sound, done**: the engine's ten layers play resident (docs/audio.md): the mixer's CPU side 26% to 9% of the race's CPU time in ares, the same scripted race 9 to 14 fps before, 12 to 25 after. **The CPU profile** (docs/hardware.md §5, `game/sampler.c`) names the rest on the console. Console photos (Beginner, Advanced): mixer 8-9%, the simulation's steps about 40%, render_begin 5%, hud_draw 3%, memset 4%. Since: mono music; the HUD's reduced sprites built at the race's start (ares: HUD 4.3-13.9 ms a frame to 3.2-3.7). **The simulation** (`GAME_SIM_BENCH`: 7.86 ms a tick in ares, the console's 7.6): -O3 is its best (-O2 8.31, -Os 9.25, -O3 -funroll-loops 9.26; all bit-exact). Inclusive time per inlined function (`tools/native/sampler_tree.sh`, `FOCUS=` for call sites): movement 21%, guided motion 15%, struct copies 9.5% (the largest: nm_guided_step's 64-byte state in and out, 3.2%), finite checks 3.4%. The hot lines are the FPU's latency (a multiply's result waited for by the mfc1 of the next finite check), spread over all of its arithmetic, not overhead to remove: patching the copies would gain 2 to 3% at a risk to bit-exactness. The simulation stays about 44% of real time at 57.5 ticks a second, so 25 fps is the target; 30 needs the simulation itself faster than this CPU allows. |
| 28 | The grid's cars cost about 38 ms a frame at the start lines | A culling toggle exists; all cars are drawn at full detail | Simpler meshes for distant cars (the arcade's own lower-detail models where it has them), measured in 23 at the start lines. **First step done**: far objects keep their colours through larger turns of the light (`RENDER_RECOLOUR_DEPTH`: the half-degree allowed grows with the distance past a car about 34 rows tall): 0.2 ms of CPU a frame over the scripted Beginner race in ares, the price of #9's detail. Far cars were already their level-1 body alone under 24 rows. |
| 29 | The simulation is about 44% of real time, the opponents about half of it | The user: the AI need not be bit-exact, only a close approximation of the arcade | **Done** (patches/upstream/0006, `FAR_OPPONENTS` in the Makefile, the game only: the race test keeps the exact path and its hash). An opponent more than 15 road profiles (about 130 m) from the player, not crashing or spinning, steps fully one tick in 4 and coasts between: resistance, speed and the road tail as normal, moving on its heading without guidance. Beginner, scripted, the first 1500 ticks in ares (cycle counter around the opponents' loop): 4.2 ms a tick to 2.4, the tick 8.9 to 6.9 (with the counters' own cost). 80% of the opponents' steps are far. Fidelity: far cars' distance from their lane no worse (mean 356 exact, 275 coasting); the field at tick 1500 a median 2 to 3 profiles (1 to 2%) behind the arcade's, the same at a period of 2 or 4. A second tier (cars beyond 40 or 60 profiles stepping one tick in 8) was tried and dropped: at most 1% off the tick (7.05 to 6.96 ms) and one car fell 174 profiles behind its exact position. Per-frame setup (`render_begin`, really the car lighting in `prepare_objects`, 8%) and the HUD (about 3.5% in all) were profiled in the same pass: nothing in either worth more than 1%, so left as is. Console check pending. **Measured again (16 December, second session; `GAME_SIM_BENCH=2000`, ares, ms a tick; the finish's `GAME result` line, new: ticks simulated, clock, rank, best lap)**: exact 8.64–8.77 (the replay finishes 2nd, clock 9252, best lap 1135: the arcade's own); coasting beyond 15 profiles (the game) 7.74; beyond 8: 7.21; beyond 5: 7.20. With any coasting the replayed player meets an opponent where the arcade's run had none and the replay falls apart later (time out, 40th): expected of a replay. Lap 1 is the fair test: 1131 at 15 (arcade 1135), **1831 at 8** (a car 70–130 m from the player, coasting, stood in the player's line): 8 not adopted. **Relaxed floating point** for the simulation (`-ffast-math -fno-finite-math-only`, which keeps upstream's 180 finite checks): 7.88 against 7.74 strict, slower: not adopted (the time is the FPU's latency, as above). The profile of the ticks (sampler without `GAME_SAMPLE_ALL`): movement 17%, guided motion 15%, struct copies 6.4% (the largest site 1.2%, guided.h:164: not worth a patch), traffic 6%, the player 5.5%, collisions 4.6%, the camera pass 4.5%, the detail step 2.7%, the HUD tick 2% (these three per tick, stateful: left). |
| 30 | Texture loads and switches (the RDP estimator's palette term, 2 to 8 ms) | Per frame the RDP loads 150 to 400 KiB of texture and 70 to 320 palettes (ares, `ARES_RDP_COST`, the bench's stops); the estimator cannot split this from the rest (its texture-byte weight fits to 0, moving with the palette count) | **Not changed.** The scenery is already grouped: `use_set` loads a cell's whole texture set (up to 16 palettes, the textures packed in TMEM) with one stall. Grouping across cells would give up the near-to-far order (#26), and the console's textures-off test (§0: Expert's scenery pass 38 to 31 ms) caps all texture work at about 7 ms. **To measure on the console**: the bench's `one tex` row (it replaced `no world`, which measured 0.1 to 0.8 ms): textured as usual, no 3D texels loaded after the first (`render_options_t.one_texture`). In ares it takes the frame's texture loads from 220-420 KiB to 62-76 KiB (what is left: the sky and the HUD) and 1.5 to 2.9 ms off the CPU; the console's RDP difference is the most grouping could save. **Grouping the scenery, tried and dropped (16 December 2026).** Console bench: one texture everywhere saves 2.8 to 3.6 ms a frame. ares, scripted Beginner race (test switch `one_texture`: 2 scenery only, 3 objects only): loads 475 KiB a frame, 237 with the scenery on one texture, 336 with the objects. The scenery loads 2.5 to 4 times the texels it uses (Beginner 74-122 loads, 128-213 KiB, of 36-46 distinct textures, 63-80 KiB; Expert and Advanced alike), but each set already holds the most it can: 85% of the scenery's textures are 64x64 CI4, exactly the 2 KiB of TMEM a palette texture may use, so 58-70% of sets hold one material and 97% one texture (the 7-tile cap never binds). The repeats are the same texture in different chunks. Sorting the frame's set batches by texture across chunks (`draw_grouped_sets`, built behind a switch) cut the loads 21-29% (Beginner 483 to 379 KiB) with the picture unchanged (0 to 824 pixels of 431,250 differ, equal-depth faces), but cost 12 to 13 ms of CPU a frame (Beginner 22.8 to 14.4 fps): each set load set up 120 us, each palette switch 30 us, each batch 23 us, the sort 0.9 ms, all paid once at recording before. Even with those recorded once, about 2.5 to 3 ms of CPU against about 1 ms of RDP: removed. Left: smaller textures (32x64 halves the loads and the detail), or cars (139 KiB a frame). |
| 31 | The third race in a row crashed (found in ares, 16 December, second session: the scripted Beginner race looped, `course=0 script=1`) | `load_actors`: the cars' faces (470 KiB) came back NULL from `malloc` and were written through. Not a leak (the heap at each race's start steady); fragmentation: `run_race` freed and loaded the cars while the previous course's cells were still in memory | **Fixed** (`7807497`): `run_race`, the attract and the benchmark free the last course (`render_course(NULL, NULL)`) before the cars load. Before: four runs of five crashed on the third race; since: two runs of five races each, the heap 3680 KiB at every start. To confirm on the console (the checklist's races in a row). |
| 32 | The objects' CPU time (the cars' lighting and colouring), the largest single cost on the console (bench: 14 to 21 ms with waits) | `RENDER_STATS` and counters over the scripted Beginner race in ares: per frame 6–16 objects recoloured, 170–700 faces at about 3.4 us a face (the light's arithmetic: 0.6–2.4 ms), colouring 1–3.7 ms; and `instance_get` 0.5–4.5 ms: 10–140 instances rebuilt every 2 s (each a `fseek`+`fread` of its vertices, 450 us, and two blocks recorded, 110 us a batch), because a mesh idle for 60 frames was freed with the instances far under their budget (300–770 of 1280 KiB) | **Done** (`7807497`): idle meshes go only past half the budget; a new instance's vertices are one DMA. Lighting part 4.1 to 3.8 ms a frame (mean, ares). Not yet: the face loop itself (about 80 instructions a face, stalls between dependent float multiplies; at most about 1–2 ms a frame in ares). |
| 33 | The standing start's tyre smoke and screech on Advanced and Expert were missing (the user, 16 December) | The player's contact effects (upstream `car_effects.h`: wheelspin smoke, off-road dust, sparks) were never drawn; their 82 models were already in the race-car export. The screech: the arcade's own sound log of Advanced's start (`m2segment ... --trace-sound`) sends `9e247f` (tyre skid, low) every 20 ticks while the rear wheels spin, and the port sent the same; but kit notes sent below velocity 127 (the mid-grip skid `9e135f`) missed the sound index (it lists `9exx7f`) and played nothing | **Done** (`5cc5bf2`): `player_parts` emits `nm_car_effects` in the body's frame (`nm_car_effect_frame` / `nm_car_effect_matrix`), the smoke on the glass path (translucent); ares, Advanced with the throttle held: smoke at both rear wheels from GO (tick about 430) to about 470. Kit notes `9exxvv` play `9exx7f` at vv/127. To confirm on the console (checklist). |
| 34 | The cars' lighting maths (the user, 16 December: "cars lighting maths") | `face_luma`: 138 instructions a face, 6 int-to-float conversions and 27 `nop`s (the VR4300 multiply fix); FPU traps: 44 in 1.77 million faces (none to win). Float copies of the faces would cost 0.5 MB of heap (31,088 faces) | **Done** (`1c5fd46`): the faces' bytes as floats from two 1 KiB tables; no specular beyond `RENDER_SPECULAR_DEPTH` 30 (a car under 6 rows tall). ares, ns a face: old 2943, tables 2898 (ares charges little for conversions), no specular 2047. The benchmark's last line shows the three (`light ns old/spec/none`): the console's numbers decide whether the tables pay. |
| 35 | The player's own physics (the user, 16 December) | Sampled (GAME_SAMPLE, scripted Beginner): the player's step 5% of the simulation; its own cost mostly whole-struct copies (`nm_player_t`, 608 bytes): every step copies the player, works on the copy and copies it back, about 8 copies a tick, 1.8% of the simulation. A further 2.3% sampled on one delay slot in `nm_player_speed_index_step` is the sampler, not work (a four-instruction clamp) | **Done** (upstream patch `0007-player-steps-in-place.patch`): the 20 copy-and-publish steps in `player.h` work on the player in place (a rejected step ends the race, so nothing reads the state after a failure). Race test hash unchanged (`8619a63dc931b76e`), 32.38 to 31.10 ms a tick in ares (its strict-FP build). |
| 36 | The standing start's 3, 2, 1, GO sounds on Advanced and Expert were missing (the user, 16 December) | The signal's sounds come from its own routine (arcade `c594`: `9e29xx` as the bar falls in, `ae216e` at 3, 2, 1, `ae216f` and the GO voice `ae210c` at GO), which upstream never ported (HANDOFF.md, "Standing-start lamps"); `ae216e`/`ae216f` were also left out of the sound index (on neither upstream's bank list nor the front end's) | **Done**: `race.c` sends them by the signal timer (`race.start_timer`), as the arcade's sound logs of Advanced and Expert give them (the same 14 commands on both, counted back from GO at timer 0); `tools/soundtest_assets.py` indexes the two beeps. ares, Expert: all 14 play. |
| 37 | The car-select screen's cars looked skewed (the user, 16 December) | Checked against the arcade's own frame (`m2segment --dump-frames`, frame 1715): the decals and door number were warped. Meshes and texels were right (identical to the race's export; rebuilt from the race's texture dump, no change; the race's cars side-on are right). Cause: after the select's 2D background `render_begin` called `rdpq_set_mode_standard`, which drops `t3d_frame_start`'s perspective correction and depth: the cars were drawn affine | **Fixed**: the background (and the report's no-sky fill) inside `rdpq_mode_push`/`pop`, as the sky already was. ares: the select's cars match the arcade's frame. |
| 38 | The cars' lighting CPU time (hand-off order, 17 December). **Console (§0, 17 December): per-normal slower (2772 against 2466 ns a face), removed; far relighting 0.1 ms, kept; the light row and the `old` race removed from the bench** | `RENDER_STATS`, scripted Beginner race, ares: the lighting phase 3.5–7.5 ms a frame (about 2,500 faces at 2.9 us), colouring 2.3–3.3, submission under 1. The benchmark's `light ns` row read 739,772 ns a face: `render_light_bench` kept `get_ticks()` (64 bits) in 32 bits, so after 91 s of uptime (the console reaches the row after about 3 minutes) its numbers were nonsense, the last batch's included | **Done, console to decide.** (1) A mesh's distinct normals at load (`index_normals`: the race cars' 31,002 faces have 17,175, 55%), each face's index in its spare `pad`; per frame `light_mesh` works out the light, view and specular dot products once a normal, the face loop only adds `nc`, tests the side and raises the specular. Animated meshes (their normals change, `pad` holds their light) stay face by face. ares: **slower**, 3470 ns a face against 3055 face by face (2492 against 2046 without specular): ares charges little for the FPU multiplies' latency (row 29: on the console the simulation's time is that latency), which is what this saves; the console's `light ns` row decides, and `render_options_t.face_light` 1 goes back. (2) Beyond `RENDER_SPECULAR_DEPTH` a car is relit at most once in `RENDER_FAR_RECOLOUR` (4) frames: its colours lag its turning by up to 4 frames at under 6 rows tall. ares, race stage: objects 7.06 ms a frame against 7.43 with both off (`far_recolour` 1, `face_light` 1), frame 32.2 against 32.6. (3) The timer fixed. The benchmark's race stage now runs twice after a 600-tick warm-up (the first race after the stops paid 5 ms more sound and 7 ms more frame: it was the only one with music, as each stage's end switched the music off; fixed with the sound split, row 40): `new` (as built) and `old` (both switched off), each with the objects' CPU time, and the FPU instructions emulated a tick. |
| 39 | The simulation (hand-off order: relaxed floating point, a cheaper opponent model for more of the field, fewer full updates of the player's costly parts) | FPU traps in the game: about 1 a tick (the bench's `fpu/tick`; the race test, all 40 cars on the exact path, 7 a tick): flushing denormals to zero (FCR31.FS) has nothing to win, and relaxed compile flags were slower in ares (row 29). The player's costly parts: the camera pass (4.5% of the tick), the detail step and the HUD tick are stateful and feed the next tick's opponents (`nm_car_detail_guided_mode`): left. Coasting beyond 8 profiles put a coasting car in the player's line on lap 1 (row 29), but only ahead of the player | **Done:** opponents **behind** the player coast from 5 profiles (`NM_FAR_OPPONENT_BEHIND`, patch 0006; ahead still 15). `GAME_SIM_BENCH=2000`, ares: 6.70 to 6.60 ms a tick (1.5%); lap 1 unchanged (1131, the arcade's 1135). Race test unchanged (its exact path). Also found: patch 0007 broke the self-test's contact test (11 rollback checks, 11/12) and m2segment's startup check of `nm_player_finish_tick` (it refused to run, so a fresh container could not export); both relaxed inside 0007 (a rejected step is not rolled back by design). The audio test reads `pass=12 fail=4` in ares (the four retrigger cases, 1.75–2.1 dB against a 1.5 dB limit, varying between runs; the audio code is unchanged since `main`). |
| 40 | Would music built from the samples be lighter than playing it from the cartridge? (the user, 17 December). **Console (§0): the race's sound 16.4 ms a frame, music 11.0, effects 8.7, engine 3.9** | No: one decoded stream costs the same whatever the arcade played; the chips' 10 to 20 voices at once would each be resampled and mixed, and the arcade updates them 868 times a second (docs/audio.md: 16 voices live took 73 to 87% of real time in ares). It would save space, not time | **Measure first**: the benchmark's last line splits the race's sound time into music, effects and engine (the race stage again without each, against the `new` race; `sound_mute`, `sound_music_enable`). ares: the race's sound 10.4 ms a frame with its music against 3.0 without (frame 42.4 against 32.2); the first 600 ticks alone: everything 5.6, without music 1.3, effects 4.5, engine 3.6 (the start's music costs half the race's). The music is the sound's largest part; the console's line decides. It replaced the `cull all` row (answered, §0). Found on the way: each race stage's end switched the music off, so the 17 December ROM's `new`/`old` lines ran without music (fair to each other, not to the game); every stage now starts with it. If the music is the cost, the lever is its codec (VADPCM decodes faster than ULC, 7.9 against 11.5% of the mixer, but about 30 MB against 19). |
| 41 | The sound's cost (§0, 17 December: music 11.0 ms a frame, effects 8.7, engine 3.9). The user, 17 December: "Yes 64 MB works" | The music streamed as ULC (the CPU unpacks its bitstream, the RSP's IMDCT waited for); the effects streamed from the cartridge on every play | **Done, console to decide.** (1) The four race pieces (t03–t06) as VADPCM (the RSP mixer decodes it; `tools/soundtest_assets.py`, `--wav-compress 1`), the rest stays ULC: the ROM 59.9 MB. (2) The race's eleven most frequent kit notes (the arcade's sound log of the scripted Beginner race: skids, scrapes, bumps, 3 to 34 plays each) resident in RAM, about 210 KB (`WAV64_STREAMING_NONE`: VADPCM decoded in place; one file plays on several channels). (3) The benchmark's `ULC music` line: the race stage with t03's first minute as ULC (`music/u03.wav64`, `sound_music_ulc`) against VADPCM, so the console shows what the codec change gave. Not timed in ares (the user, 17 December: no benchmarks in ares; console numbers only). |
| 42 | Night (the user, 17 December: a settings screen at startup like the select screens, a night switch with room for other weather; the cars' headlights lighting the road, Beginner's overhead lamps lighting things; an echo on the music at night; a darker sky with a moon and no clouds) | | **Night done; Beginner's lamps not yet.** (1) `game/game_settings.c`: the screen at boot (the course select's art darkened, the arcade's characters), one row a setting from a table (`NIGHT OFF/ON`; up and down choose a row, left, right or A change it, START leaves), kept in the 16 kbit EEPROM's last 4 bytes ("SET" and the flags; the records end at 1744). Test switch `night=1`. (2) Colours darkened where they are made, nothing a frame: the scenery's vertex colours at cell load and the objects' face colours to a moonlit blue (`NIGHT`: 72, 84, 122 of 256), the palettes untouched (textured faces are texel x vertex colour). (3) The sky: its rows (the clouds) replaced by a gradient by the arcade's row (it follows the pitch), its ground rows darkened, a moon (fill-mode spans with a faint blended halo) at bearing `MOON_U` 700 of 2048, over the trees left of Beginner's start. The cars' windows (the user, 17 December: reflections true to the night sky): a window reflecting the open sky (`render_object_t.scroll` 2) gets one night-sky colour for its palette, no clouds; in Advanced's tunnel (scroll 1) it keeps the tunnel's. (4) Headlights: per car within 120 units (`GAME_POOL_DEPTH`, at most 16) a 10-corner fan in its shadow's frame, from the bumper to 20 units ahead, blended towards warm white by shade alpha (lerp: the RDP's blender wraps instead of clamping, so no adding); drawn after the scenery without the depth test (the road's own depth hid most of a flat pool: banking, the rise) and before the cars, which cover theirs. (5) The music's echo: the same piece again on the music's free channel (it is mono), 0.28 s behind, at 0.18/0.32 (leaning right), one tap: a second VADPCM stream, decoded by the RSP. Race test unchanged. The benchmark's `night` line: the race stage at night. |
| 43 | Weather (the user, 17 December: the boot menu's options Normal, Night, Snow and Rain, Normal by default; snow covering the course, "whatever is least expensive", falling by the camera, a grey snowy sky the cars' windows reflect; rain with distant fog) | | **Done.** The settings row is WEATHER (`settings.weather`, `render_set_weather`: `RENDER_CLEAR`, `_NIGHT`, `_SNOW`, `_RAIN`; test switch `weather=N`, which replaces `night=1`; the EEPROM byte keeps night as 1). Colours made at load, nothing a frame: snow whitens the warm and green colours (ground, grass, trees, earth) nearly to white and frosts greys a quarter (`snow_rgb`), in the scenery's palettes (white needs whiter texels) and vertex colours and the panorama's ground rows; rain darkens the scenery (`RAIN`). The sky rows give way to a grey gradient per weather (`SKY_TOP`, `SKY_HORIZON`), which the windows reflect (`SKY_WINDOW`, scroll 2). Falling: 320 points in a 20-unit box about and ahead of the camera, wrapped, falling along the view's down, projected as the scenery is and drawn after the cars, before the HUD: snow as 1 to 3 pixel white fill rectangles, rain as see-through streaks. Rain's fog: two sheets across the view at 90 and 200 units in the rain horizon's colour, depth-tested without writing (`submit_fog`): what lies beyond fades into the sky, about three quarters beyond 200; the RDP's own fog would need two-cycle mode in every scenery block. Rain's sound (the user, 17 December): a 4-second loop synthesized from noise at build time (`tools/rain_sound.py`: band-limited hiss with slow swells and scattered droplets, crossfaded seamless; no recording), VADPCM resident in RAM (65 KB), on a channel of its own at 0.3 under the music (`sound_rain`). The benchmark's `snow` and `rain` lines measure them (the rain line with its sound). |
| 44 | The moving scenery (§0, 17 December: Advanced's grid 6.9 ms of frame, RDP 4.5, CPU 4.5; Expert 1.9) | Its meshes are world-wide (Advanced: strips 280 units long, a band 340 long, an area 600 wide; 737 faces in 10 groups), each drawn whole when its cell shows: every batch's palette and texture loaded, every face transformed, for 2.4% of the screen at Advanced's grid (ares screenshots with and without, `no_anim=1`). Nothing re-animates at a frozen stop, so the CPU half is likely the CPU blocked on a full RSP queue, not work of its own | **Done, console to decide.** A mesh whose box's longest side passes 60 units (`RENDER_SPLIT_SIZE`) is recorded a block per batch (`record_parts`: each sets its modes and puts them back), with a sphere per batch from the vertices its buffer holds (again after an animation frame moves them); `prepare_objects` keeps the batches whose sphere reaches the view (`parts_in_view`, the arcade's screen and a margin) and skips the object, colouring included, when none does. ares: the picture identical to the pixel at Advanced's grid and at ticks 900 and 1500. The benchmark's `no anim` row against `base` at Agrd and E700 shows what is left. |
| 45 | Where the objects' cost at the stops goes (§0: 14 to 21 ms of CPU at frozen stops, nothing relit; the user, 17 December: "Split objects cost") | The bench's CPU time counts the CPU blocked while the RSP's queue is full: if the RSP (tiny3d's transform and clipping) is behind, sending the cars' blocks stalls the CPU, which would read as the objects' CPU cost | **Measuring.** Render option `no_submit`: the objects prepared (instances, matrices, the recolour test) but not sent. The benchmark's `half scr` row (answered: 4 to 5 ms) is now `no submit`. base less no submit: sending them (RSP, RDP, the CPU's stalls); no submit less no objs: the CPU's own work. If sending dominates with the RDP not busier, the RSP is the cost: fewer vertices and loads (the cars' batches, near opponents' detail) or tiny3d's clipping (the guard band) are the levers; if the CPU's own work dominates, prepare_objects is. |
| 46 | The near opponents' full steps (§6 0(d); the user, 17 December: "work on the simulation") | Patch 0006 coasts the cars beyond 15 profiles ahead or 5 behind 3 ticks in 4; the rest of the field (the cars around the player) steps fully every tick, and the coasting itself was never measured on the console (row 29's numbers are ares) | **Console to decide.** Patch 0006's tiers are now a run-time table (`nm_opponent_tiers`, `race_set_coasting`; the test switch `coast=`): the far tier as before, and a near tier: cars from 6 profiles ahead (about 50 m) or 3 behind step fully one tick in 2 and coast between. Within those distances every car steps every tick, so contacts with the player are the arcade's. The benchmark's race stage gains two runs and a line, `sim: exact AI X near AI Y`: every opponent every tick (what row 29 saves on the console) and the near tier (what it adds), against the `race` line's `sim`. The game stays on the far tier alone until the photo. Fidelity, ares (the arcade's replay, lap 1): see §6. Found on the way: a stereo sound effect could stop the game (the mixer's "cannot play stereo waveform on channel 4 because channel 5 is active", scripted Beginner, tick 700): libdragon's mixer stops a channel at its waveform's end, dropping the second channel's stereo flag, and a replay of the same stereo effect (same uuid) skipped the set-up that raises it again; `fx_play` clears a stereo effect's uuid so the pair is set up afresh. And an out-of-memory stop at tick 4062 (rdpq's block for a mesh drawn in parts, row 44): `instance_get` now counts about 1 KiB a batch for meshes in parts. ares, scripted Beginner, the game: past tick 5600 (lap 2) with neither. |
| 47 | Smaller scenery textures (the user, 17 December: "start with smaller scenery textures") | The RDP loads 150 to 400 KiB of texture a frame (row 30); the scenery's 64-texel textures are most of it | **Measured on the console: no gain** (§0, 18 December: race 55.1 ms halved, 55.2 full), **so off again** (18 December): the textures are drawn whole; the test switch `small_tex=1` halves them. At load (`halve_textures` in render.c, `render_set_small_textures`), each scenery texture 64 texels on a side is halved along one axis, in place in the scene file: each new texel the palette index nearest the pair's mean light level (a material's indices are levels of one colour ramp), a cutout's see-through texel kept. The axis is the one whose pairs differ least: halving every texture across first erased the road's lane marks (one texel wide); per texture they survive. The tile's shift (MAT_HALF_S or MAT_HALF_T) keeps the texture coordinates. ares screenshots, Beginner tick 900, Advanced and Expert grids: the lane marks, signs and banners as before, walls and rock slightly blurrier. The objects (cars, props) keep their textures. The benchmark's race stage 10 (`half tex`, no longer run) holds the comparison. |
| 48 | Snow's Santa voices | Not a speed item | **Removed** (the user, 18 December): the code, `tools/santa_sounds.py` and the build rule are gone; snow keeps the announcer. |
| 49 | Beginner's floodlights at night (the user, 17 December, with photos of the two towers: "make them shine light during the night race") | Not a speed item: at most 6 glows and 4 pools a frame | **Done.** The lamp panels are scenery batches of materials 18 and 83 (found by leaving a material out of a frame: `RENDERFLAGS=-DRENDER_DEBUG_HIDE=N`; `RENDER_DEBUG_MAT=N` paints one magenta, which missed them: the texture sets keep their own palettes). Their centres and facing (the faces' normals) are a table in race.c (`floodlights`). At night each panel seen from in front glows (a new pool kind, `RENDER_POOL_GLOW`: a soft warm-white billboard disc, radius 9, depth-tested against the scenery), and each tower lights two warm pools on the ground ahead of it (the lamp kind, radius 28, at 32 and 64 units). ares: the glows from tick 560 (far) to 760; the pools light the track and the grass in front of the stands, 760 to 880. Replaces the earlier plan of lamps on Beginner's overhead poles: the user's photos named these towers. |
| 50 | The frame's start and sky: about 10 ms of CPU a frame (the console's Z+START report, "sky 9.6"; ares 7 to 10) | The panorama went out as `rdpq_tex_blit` calls: libdragon splits each run into TMEM-sized strips and works each out afresh (set-up, about seven commands a strip) | **Done, console to measure.** `sky_run` loads each strip straight from its page (`rdpq_load_tile`) and draws it with one rectangle: one texture image and tile a piece, then two commands a strip. ares: pixel-identical to the old path (Beginner tick 640, day and night). The benchmark's stops row `no anim` (answered, §0) is now `old sky` (render option `old_sky`, test switch `old_sky=1`): base against it is the saving. |
| 51 | The moving scenery (Advanced's flags, banners and boards; Expert's): drawn at every distance, a few pixels across far off (held at frame 0, Advanced 35.5 fps against 34.4 moving and 38.9 without) | Its parts farther than 120 units of view depth (`RENDER_ANIM_FAR`, render.c) are not drawn; nearer ones as before | **Done, console to measure**: the benchmark's "all anim" row draws them at every distance (base less all anim is the saving) |
| 52 | `memset` 3.7% of the race's CPU (the console's profile, 17 December) | libdragon's n64.mk builds with `-ftrivial-auto-var-init=pattern`: every uninitialised local is filled on each call, the gameplay's per-car arrays several times a tick (the traffic step 1.7 KiB, the collision window 1.9 KiB) and smaller ones in stores everywhere | **Done**: the Makefile turns it off (`=uninitialized`); the race test's hash is unchanged |
| 53 | The simulation's maths (the upstream review, 17 December): the arcade TGP's divide, length, angle and sine are four 64 KiB tables (`force_math.h`, `drive.h`), against the VR4300's 8 KiB data cache; about 390 lookups a tick (counted on the host: divide 125, length 48, arctangent 42, sine 177) | Each lookup likely a cache miss: 30 to 60 cycles idle, more while the RDP and RSP share the bus, and a line of car data evicted | **Done, console to measure** (patch 0008, `NM_NATIVE_MATH`, the game only: the race test keeps the tables): divide and length on the FPU (`div.s`, `sqrt.s`) for normal operands, the reference's path for the rest; the sine interpolated between every 16th entry of the table's quarter (4 KiB, within about 3e-7). Runtime switch `tgp_math=1`; the benchmark's `tgp` column. Fidelity (host, 40 cars, about 5800 ticks, the far tier on): the opponents' laps a mean 1441.6 ticks against 1446.7 with the tables, lap 1 a mean 33.9 ticks from the arcade's against 34.6: no change beyond the far tier's |
| 54 | The simulation's code against the 16 KiB instruction cache (the upstream review): `-O3` inlines everything; the per-tick simulation is 115 KiB (the movement step 15, the player's longitudinal step 17) and is run once per car | Relaxed builds were judged in ares only (row 39), which does not model the console's caches | **Measured on the console (§0, 18 December, second photo): `-Os` 7.43 ms a tick against `-O3`'s 6.63, so `-O3` alone stays** and the `-Os` build, its switch and its benchmark stage are gone (56 KiB of heap back). Before: the per-tick simulation (`nm_race_scene_step`) moved to `game/race_sim.c`, built twice (`-O3` 115 KiB, `-Os` 56) and picked at run time (`race_set_sim_build`, `sim_build=1`); the benchmark's `Os` column. `-O2` (105 KiB) was dropped: hardly smaller, and the heap is short (row 56). Keep the faster and drop the other (56 to 115 KiB of code back to the heap) |
| 55 | Copying and checking in the car steps (the upstream review) | Most of the opponents' steps already work in place (patches 0007, upstream's `_inplace` forms); what is left is small: the guided step's two staging structs zeroed per full opponent step, a copy of its 72-byte state, and range checks (a few branches each) | **Done where safe** (patch 0009): the guided step's staging structs are no longer zeroed (every field is set; the scripted race's trace byte-identical on the host). Left: the guided state's working copy (its code reads the old values while writing the new) and the checks: tens of cycles each, against a risk to the results |
| 56 | Out-of-memory asserts in libdragon's block recording (ares, the benchmark's race stages, 17 December, after rows 53 and 54 took 79 KiB of heap; the same assert as at tick 4062 in row 46) | The renderer's memory check (`heap_has`: a trial `malloc` of the need plus a reserve, freed at once) was compiled away: GCC removes a `malloc` that is only freed and takes the test as passed, so nothing ever skipped a draw for want of memory, and a recording that ran out asserted. Found by logging the heap at each instance (`RENDER_DEBUG_HEAP`): 128 KiB free in pieces where the check had passed for 168 KiB in one | **Fixed**: the trial pointer is `volatile`, so the check runs (instance_get, cell_load); a vertex or palette buffer whose `memalign` fails is no longer used. Where memory is short an object or cell is now skipped for the frame instead of the console stopping |
| 57 | The objects' RSP time (§0, 18 December: of the 10 to 19 ms the objects add to a frame, about 6 are the RSP's) | Each object triangle was an RSP command of its own (`t3d_tri_draw`, 8 bytes in each of an instance's blocks): the RSP fetched and dispatched a command a triangle. The faces are mostly quads with their own vertices | **Done, console to measure.** At a mesh's first instance its batches are made into tiny3d triangle strips (`mesh_strips` in render.c): one `t3d_tri_draw_strip` command a batch, 2 bytes an index, about 2.1 indices a triangle over the five actor files (a quad's two triangles as four indices), shared by the mesh's instances and freed with them. A batch's indices are read into the end of tiny3d's 70-vertex buffer: every batch fits (at most 64 vertices and 32 triangles); one that did not would be drawn a triangle at a time. Checked on the host (every batch's strips decode to its triangles, winding included) and in ares: Beginner's grid pixel-identical to the old path; tick 900 and Advanced's grid differ in 59 and 9 pixels on shared edges (the triangles drawn in another order). The benchmark's `tri list` row draws them the old way (`render_options_t.tri_list`) |
| 58 | The music breaking up in busy stretches (the user, 18 December: "in intense areas with lots of cars/complex environments") | The audio's four 40 ms buffers were refilled twice a frame, after the ticks and after the frame; a frame that also read scenery cells from the ROM and made new cars' instances could outlast them | **Done, console to check.** `sound_top_up` (sound.c) refills the buffers alone, without the rest of the sound's update: after each race tick, and from the renderer after each cell read and each instance made (`render_set_idle`), never inside a block being recorded. No added delay to the sounds (the buffers are as many as before). The Z+START report's sound line gains `gap`: the longest ms between two refills in the last two seconds (dry past about 160). ares: Advanced and Beginner, 5000 ticks each, no fault |
| 59 | Rain: 9.9 ms of frame over the clear race, 213 ticks dropped (§0, 18 December, second photo); the objects' CPU up 2.5 ms though rain's streaks cost what snow's flakes do: the CPU waiting on a busier RDP | Rain's two fog sheets were blended, depth-read rectangles from well under the horizon to the top of the screen: about 1.5 screens of read-modify-write pixels a frame, most of it open sky (which they only tinted towards the horizon's grey) and near road in front of them | **Done, console to measure.** Each sheet is now a band about the horizon, worked out each frame from the world's up in view space (`submit_fog`): from 0.12 of its depth under the horizon to 0.6 (the near sheet) or 0.4 (the far) over it, about 60% fewer pixels; whole as before when the camera is far off level. The sky's tint is baked into rain's sky colours instead (`SKY_TOP`). ares, the three courses in rain: about 3% of pixels change by more than 12 levels, none visibly. The benchmark's rain lines: `rain` (bands), `rain oldfog` (whole sheets), `rain nofog` (`render_options_t.rain_fog`) |
| 60 | Expert: the course and the player's car vanishing for seconds, then a crash (the user's video, 18 December: the report's `skipped` 26 to 48 a window, heap free down to 208 KiB) | Memory was there but broken up: ares, Expert, at the skips: 1.07 MB free, the largest piece 60 to 170 KiB. The renderer's check asked for one piece the size of everything an instance or cell would allocate plus the 64 KiB reserve (a car needing 136 KiB asked for 200 in one piece; a 2 KiB one for 66), so it skipped with plenty free. Instances never freed idle cells, nor cells idle instances. The report's `block` probe was compiled away like row 56's (always 4096) | **Fixed.** `heap_fits` (render.c): the heap's free total for everything, one piece for the largest allocation and a block chunk after it (32 KiB); `heap_room` frees idle instances, then the cells drawn longest ago, until it fits. 256 KiB kept free (was 64). The report's `block` probe is `volatile`. The results' art no longer asserts when it does not fit: everything the scene holds is freed and the art read again (`render_trim(1)`; Expert needed it in ares). ares, Expert to the finish and the next race: skipped 0 throughout (was 84 to 119 a window), the heap's low 251 KiB. The crash (an RSP timeout in the sky's first commands, the crash screen itself out of memory) was not reproduced: console to check |
| 61 | 30 fps: what is left to buy (the user, 18 December: "closer to 30 fps") | §0's videos: the RDP's pipe busy 95 to 98% of every frame in the race, so the RDP sets the pace; the race's frames 40 to 68 ms | **The benchmark measures three candidates against `race`** (frame ms, console to decide): `car lod`, the opponents a level lower from twice the distance (`race_set_lod_scale`, test switch `car_lod=200`); `far 120`, the scenery's small faces (under about 2 pixels at 200 units, convert_cells.py) left out from 120 units (`render_options_t.far_from`, test switch `far_from=120`); `no HUD`, what the HUD costs. Each is a visible compromise to weigh against its gain; none is on in the game. **Console (21 December): `car lod` and `far 120` 0.1 ms, `no HUD` 1.3 ms: none taken; row 71 brought the race to 30 fps** |
| 62 | A time trial without the other cars (the user, 18 December: "add a time trial toggle to the boot options screen and implement this new mode. Save as many N64 system resources as possible") | The opponents are about a third of the simulation's tick and most of the objects' CPU, RSP and RDP time; the race's frame is bound by both | **Done, console to check.** Settings row `TIME TRIAL OFF/ON` (saved in the settings byte's bit 2; the weather in bits 0-1). Patch 0010 (`NM_RACE_SOLO_EXTERN`, the game only; the race test's hash unchanged): with `nm_race_solo` set no opponent is stepped and the interactions pass (traffic order, passing, car contacts) is left out. `race.c`: off Beginner the scene starts with 3 cars, the fewest upstream takes, so every per-car pass runs over 3 in place of 20 (Beginner keeps its grid: its rolling-start camera is keyed on the whole field); the player ranked first; no opponent drawn or given headlight pools, so their instances never take memory. The arcade's replay (watch) keeps its field. Test switch `time_trial=1`. ares, all three courses to the results: no fault, skipped 0. Left as the arcade has them: the checkpoint timer, the records (a time trial's time goes into them), the HUD's `/40` |
| 63 | A 60 fps mode (the user, 19 December: "Make a 60 fps mode for the game, that can be toggled in the boot menu - make as many cuts to gameplay, Ai, and graphics as needed. Do not modify the main game.") | The console's stops without any car still take 16 to 21 ms of RDP (§0): 60 fps needs more than the AI gone | **Built, console to measure.** Settings row `60 FPS MODE` (EEPROM bit 3; test switch `fps60=1`). In the race only (`apply_options`, `run_race`; all undone after): the player alone (the time trial's path), clear weather, no moving scenery, props or pit crew (`race_set_world(0)`, `race_set_clock(0)`); the 3D at 80% about the centre in a black frame (render option `view_scale`: 64% of the pixels, the same field of view), a flat sky colour (`no_sky`, `sky_fill`), draw distance 500, the scenery's small faces left out from 80 (`far_from`), the cars' back faces culled. The benchmark's race stage `60fps` measures it (frame against 16.7 ms). **Console (19 December): 40 ms a frame (25 fps; the race 58.6).** The next benchmark's `60 noHUD`, `60 s.6`, `60 noZ`, `60 notex` lines (with RDP busy and wait) choose the next cut. **Console (21 December): 24.6 ms (41 fps); less the HUD 23.5, at 60% 22.1, no textures 21.8, no z-buffer 19.3.** Not cut yet: the z-buffer (needs a back-to-front order), textures, a lower resolution for the race. **Removed 22 December (the user) for row 81, at 18.8 ms (53 fps): results and ideas in §0.** |
| 64 | The attract live, to save space (the user, 19 December: "make the attract run live to save space") | The attract was a recording of the arcade's: per course a camera path, every object's matrix every frame and a model set of its own, about 9 MB of the ROM | **Done.** `race_attract_start` / `race_attract_tick` (`game/race.c`) run upstream's attract as its `practice.c` does: `nm_intro_scene_start_attract` with the course's stages (`nm_attract_courses`), `nm_attract_carry_into_cinematic` from the entity pool (`nm_frontend_pool_reset` at power-on), `nm_intro_scene_step` and `_detail` for 1922 ticks (cinematic and ranking), then the V.R. demo (`nm_demo_start`, `nm_demo_view_start`, `nm_demo_step` for 834 ticks). Drawn by `race_frame` from the race's catalogue: car 0 with the player's parts and the keyed cameras' show bits, the special actors (spawn kind 2), the world objects and moving scenery from the intro scene's ranks, reels and clock. Not run: upstream's props (`nm_props_intro_step`; the race does not run them either). The ROM 60.2 to 51.2 MB. ares: the camera matches the arcade's recorded path (eye within 0.01, the same focus); the loop over the three courses, twice. Console: its frame rate (it simulates the field, as a race). |
| 65 | Night's music in an echoing room (the user, 20 December: "adjust the music during night mode to sound like it's playing in an echoy room (using n64 audio hardware)") | libdragon's mixer has no effect stage, and it decodes VADPCM on the RSP into its mix, so the music never reaches the CPU alone | **Done; the user to listen.** Console (21 December): night 2.3 ms a frame over the clear race, its light included. `game/room_reverb.c`: the race piece decoded again on the CPU (WAV64 VADPCM with Huffman), in step with the mixer's playback, through a stereo room (pre-delay, four damped combs and two all-passes a side) at 16 kHz; two mono PCM channels play it, resampled and mixed by the RSP. It replaced the single delayed copy (a second RSP stream, 2.0 ms a frame on the console). Host check: the decoder 0.995 against the source; the room unclipped. The benchmark's `night` line is back: its `fr` against `race` is the cost (made cheaper: row 72). **A cave since 22 December** (the user: "make the night music noticably echoy, sounding like its playing in a giant cave"): repeating echoes and a tail of over four seconds, the direct music at 0.7; docs/audio.md. The work a sample is about the same, over longer lines in memory. |
| 66 | The course props (cones) the player knocks over (paused 17 December; the user, 20 December: "yes") | The props were baked into the scenery's faces at rest (`convert_cells.py`): upstream's props code (`props.c`, `props_scene.c`, already built) never ran | **Done, console to see.** The props are world-object rows now (`world_actors.py` kind 14: Beginner 10, Advanced 15, Expert 35), no longer baked. `race.c` steps upstream's props each tick (`nm_props_race_step`, its hit sound through the race's gate; `nm_props_intro_step` in the attract's cinematic, the V.R. demo silent) and `world_parts` draws each prop where its last tick drew it (`practice_cones`), at rest by its cell when no props run. ares: the props run on Beginner and Expert, drawn as they come into view, no refusal; the attract unchanged. Not seen in ares: a hit (the replayed and throttle runs touched none). |
| 67 | The cars' texture loads (the user, 21 December: "work on 1, 3, and 5") | Each car part's recorded block loads every texture it uses (`use_material`: consecutive batches with the same texels share a load): 5.5 loads a mesh on average, 1010 of 1142 meshes more than one; and one palette upload each (its own lighting) | **Dropped: `car 1tex` saves 0.3 ms (console, 21 December).** A mesh's textures as one TMEM set (one stall, as the scenery's sets) fits only 34 meshes: CI4 under a TLUT has 2 KiB of TMEM. The liveries are each car's own; only wheels and windows are shared meshes; loads made per frame instead of recorded cost about 120 us of CPU each. What is left is an atlas per mesh at the lower levels of detail (textures halved to fit 2 KiB, one palette or CI8), which changes how they look and repeat: the benchmark's `car 1tex` line (the cars' first texture only, the picture wrong on purpose) is the most it could save: 1 to 2 ms expected. Worth building only if `car 1tex` is well under `race`. |
| 68 | The CPU idle while the RDP draws (§0: the CPU waits 15 to 20 ms a frame at the stops; the race's simulation 6.6 ms a tick, about 15 ms a frame) | `render_begin` waits for the RDP to finish an older frame (`wait_rdp_frame`) and for a free framebuffer (`display_get`), doing nothing | **Done.** Console (21 December): 0.4 ms of frame with row 70; the RDP sets the pace, the CPU has the time free. `render_set_wait`: the waits call back, and the race's ticks already due run there (`overlap_tick`, `game/main.c`) through the loop's own tick code (`race_loop_tick`), at most 4 a frame with the loop's; a tick that ends the race is left to the loop (`overlap.pending`). The report's sim counts them, its wait does not. Off in the builds that count ticks themselves (`GAME_SIM_BENCH`, `GAME_SAMPLE`, `GAME_RESULTS_TEST`). ares: the arcade's replayed Beginner race to its result, the same as before tick for tick. The benchmark's `old loop` is the race without this and without row 70. |
| 69 | Stutter when new scenery comes into view (the user, 21 December) | A cell is read from the ROM and its blocks recorded when first drawn, in the frame that first needs it | **Done, console to see.** The arcade's visibility rows are indexed by the place along the course: the rows a little further on are the cells about to be drawn (`render_frame_t.ahead_cells`, from `game/race.c`). One such cell a frame is read (`prefetch_plan`, `prefetch_step`), more in the waits of row 68, only when it fits without evicting anything wanted; cells go out by when they were last wanted. (The first version read the visibility's second eight words, taken for cells near by: they are a subset of the cells already drawn, so it found 4 of 41.) ares: Expert, its whole race: 43 of 51 cells read ahead; Advanced 54 of 62; nothing skipped. |
| 70 | The CPU held to the RSP's pace (21 December, a fresh look at §0: base's CPU time less `no submit`'s, and the race's 12 to 17 ms a frame that neither the simulation, the sound nor the drawing explain) | libdragon's own RSP queue holds 2 x 512 words, a frame's commands several times that: the CPU stood in `rspq_next_buffer` until the RSP had drawn most of the frame. That also left row 68's waits nearly empty: the time went where no tick could run | **Done.** Console (21 December): 0.5 ms of frame; the prediction below was wrong, row 71 was the cause. A frame's commands go into a queue of their own in memory (`frame_queue`, `queue_open`, `queue_submit` in render.c: libdragon's `rspq_queue_create`), handed to the RSP as one call after the scenery and one after the objects. The benchmark's `no queue` is the race without it. A prediction from the numbers, not a measurement: the race's 58.6 ms falls by most of those 12 to 17. |
| 71 | The RSP and the RDP taking turns (21 December, the same look: at the stops the frame is 10 to 15 ms longer than the RDP's busy time, with the CPU waiting) | The counter this plan read as "the RDP is 95 to 98% busy" (`pipe`) only runs from a frame's first command to its last; `busy` is the RDP's work, and it starved about a third of each frame. Two causes in the recorded blocks: (1) rdpq puts mode changes and texture loads into a block's own static buffer, the triangles go to the dynamic one, and at each switch between the two the RSP waits until the RDP has caught up; (2) a texture's or palette's address goes through rdpq's own RSP program: tiny3d's and rdpq's code and data swapped, twice a load | **Done. Console (21 December): the race 56.8 ms without it, 32.9 with it; 11 to 18 ms a frame at the stops.** A batch's render mode, palettes, textures and tiles are raw RDP commands sent by one new tiny3d command (`patches/tiny3d/0001-rdp-send.patch`, `t3d_rdp_send`; `setup_t` and `setup_*` in render.c), in line with its triangles: the scenery's and the objects' blocks have no static buffer and never leave tiny3d's program. The mode words are what rdpq computes (all 16 combinations compared with its own, once); the frames frozen on each course are the same pixels as through rdpq, but for one step of colour on the car at night. `next_rdp_buffer` starts the RDP on the frame after the sky. The benchmark's `rdpq cmds` (a race line, and a row at the stops) is the old way (`render_options_t.rdpq_loads`, test switch `rdpq_loads=1`). |
| 72 | Night's music costs the CPU (row 65) | The sampling profiler (`GAME_SAMPLE`), night against clear, 21 December: the room's filter and second decoding 16% of the CPU (instruction counts had said far less: multiplies and cache misses), and the mixer 11% in place of 4: its two streamed channels held 128 samples each, which cut every mixing round of every channel to 240 samples from 512 | **Done.** Console (21 December): night 35.2 ms against 32.9; the sound 2.1 ms a frame. The room runs at 8 kHz over blocks, four combs heard at two points each in place of four a side, gains as shifts and adds; the decoder runs the order-2 predictor a sample at a time (two multiplies, not five and a half) from 32-bit reads; the result is one looping stereo ring in memory that the RSP plays by itself. Same profile after: 6.7% and 4.4%. The sound: docs/audio.md. Baking the echo into a night copy of the music would cost no CPU but about 12 MB of ROM. |
| 73 | The HUD's drawing (21 December; the `HUD` part of the report read 5.2 ms on the console on 16 December) | Rebuilt every frame: 60 to 80 sprites, each through rdpq's texture upload and texture rectangle (libdragon's general loader, two or three commands through rdpq's own RSP program) and four corners of placement maths; and `hud_draw` was 16 KiB of straight code at `-O3`, the whole instruction cache | **Done.** Console (21 December): what is left of it is 1.3 ms a frame. An unturned sprite is 14 words of RDP commands, four sprites in one tiny3d command (`sprite_rects` in hud.c, `t3d_rdp_send`), placed by its corner alone (upstream's `nm_hud_place` without corners); only the needle and the map's markers go through rdpq. hud.c is built `-Os`: 4 KiB drawn, a quarter as before. Frozen frames, old against new: the same pixels. |
| 74 | The heap counted over and over (21 December, found by the profiler while looking at row 72) | `heap_fits` asked for the heap's free bytes with every car part made and every cell loaded, 2 to 3 times each: a walk of the whole free list, about 0.5 ms. Beginner's race makes 1,300 instances in 2,000 ticks, in bursts: 7% of the CPU over the first 1,100 ticks. Half of those had been made before: past their 1.28 MB budget every instance not drawn for two frames went at once, with 1.3 MB still free | **Done** (part of `race`; no line of its own). The free bytes are counted once a second or when the known ones do not suffice, and what is asked for is taken off in between (`heap_known`); the budget holds only when less than 1 MB is free (`heap_roomy`), and then the meshes drawn longest ago go first, one at a time; a cell that found no room ahead is not tried again for 15 frames. An instance's size is now counted right (a mesh's first one counted 17 KB for the 5 it takes); that and the 1 MB in place of 768 KB leave the number of instances made in Beginner's race about the same. Same profile after: 0.4%. |
| 75 | The frame buffers' memory bank (21 December: §0's `60 noZ`, the z-buffer 8.6 ms of RDP time, more than its pixels alone explain) | RDRAM keeps one row open per 1 MB bank. libdragon puts the z-buffer in the last bank, but the three frame buffers were allocated first, at 0x190000: in the bank of `.data`, `.bss`, the RSP's queues and the RDP's two 64 KiB command buffers. The CPU, the RSP and the RDP's own command reads kept closing the row the RDP was drawing on | **Done, console to measure** (`base` and `race` against §0's table, with row 76). `render_init` holds the heap to the next 1 MB boundary while `display_init` runs, then frees it: the frame buffers at 0x200000, nothing lost. ares does not model banks: the picture is the same. |
| 76 | Pixels drawn, then covered by a car (§0, 21 December: the RDP sets the pace) | The scenery was drawn nearest first, the objects after it in the race's order: the road under every car was textured and written, and on a grid the far cars before the near ones | **Done, console to measure** (`objs last`, a row at the stops and a race line, is the old order). `submit_objects(frame, 1)` before the scenery: the objects without glass (`act.opaque`), nearest first; the windows, shadows and the rest after it, as before. Not at night, whose light pools are laid on the ground without a depth test. Frozen frames, old order against new: Beginner tick 700, Expert 700, Advanced's grid by day and night the same pixels; Beginner's grid 51 of the screenshot's 431,250 (about ten on the N64). Test switch `objects_last=1`. |
| 77 | The 60 fps mode's picture small in a black frame (the user, 21 December: "I would like 60fps mode to still cover the whole screen", and "would [it] benefit from rendering at half the resolution [...] and then scaling it up") | 80% of the screen still cost full-screen clears and a black fill, and showed smaller | **Done, console to measure.** `render_resolution`: the frame buffer itself is 160x120 (half each way) and the video hardware stretches it over the screen, at no cost (`display_change`). The HUD's sprites are made for that size (`hud_resolution`), the GOAL scales with it. The pause, the results and the L report switch back to 320x240 (the report without the HUD, so its fps is not the mode's). Test switch `res60=192144` (width x 1000 + height). The benchmark's `60 192`, `60 256` and `60 d300` choose the size. `60 noZ` had 19.3 ms of frame for 13.9 of RDP: past a point the RSP is the limit, and fewer triangles (`60 d300`) are what is left. |
| 78 | The free camera slow (the user, 21 December: "the free camera seems to increase distant render distance, causing performance issues") | It names every cell, as it can look where the arcade's visibility lists (made for the race's own view) hold nothing: every one in view out to 800 units was drawn. ares, tick 1200, turned: 18,552 triangles on Expert and 20,840 on Advanced, against 2,500 to 6,200 in the race | **Done, console to see** (`freecam`, a race line). `far_cells`: the cells the race would draw go as far as ever; the others stop at `RENDER_FREE_FAR`, 200 units. The same views: at most 5,700 triangles; what goes missing is a far tower and the canyon's far end. Beginner's run-up camera gains too. |
| 79 | Opponents close by drawn as plain blocks (the user, 21 December: "would it make sense to increase nearby federlity of opponent cars?") | Counted over the start of a race on each course: the arcade gave every opponent within 20 units its best model (249 triangles) and every one within 35 its second (168), none demoted for the budget; the port's own cut (row 9, `GAME_LOD_TINY`, 24 of the arcade's 384 rows) then drew them past about 11 units as the bare 30-triangle body: no wheels, windows, shadow or markings on a car still 15 N64 rows tall | **Done; the console to measure.** The nearest six opponents at least 10 rows tall (`GAME_LOD_NEAR`, about 27 units) keep the arcade's level with its parts (`car_parts`, `race_set_near_cars`, `near_cars=`); the rest as before, so a full grid stays cheap. The race waits for the RDP, so the CPU has the time; the cost is the cars' extra textures and triangles: the benchmark's `race` less `cars old`. |
| 80 | Night's headlights glitching (the user, 22 December: "the headlights during night mode glitch when during on freecam or going up a slope") | The free camera moved the view and the objects but not the light pools, made for the race's own view. And a pool was a flat sheet 20 units long in the car's shadow frame, whose pitch holds the suspension's: its far end hung over a unit above the road on Expert's bridge and swung by nearly two on Advanced's flat road (logged a tick at a time), drawn without a depth test | **Done.** The pools are made again for the camera drawn (`race_frame_lights`). A pool is one mesh bent to the road's height at 7 and 20 units (`headlight_pool`: three queries of the contact pack a car), level otherwise, its sides faded, depth-tested 15% nearer the eye (`POOL_NEARER`): a wall or a brow hides it, the road under it does not. |
| 81 | A picture's size to choose (the user, 22 December: "Delete the 60 fps mode but remember its results", "Create a new option called \"Resolution\" with the settings Low, Normal, and High", then "add another option [...] labeled \"Arcade\" with a resolution of 496×384. This option does not have to perform well") | The RDP sets the pace, by the pixel | **Done** (SETTINGS, `RESOLUTION`; `resolution=0..3` in tests): Low 256x192 (64% of the pixels: about 6 ms less, estimated from §0), Normal 320x240 (as before, pixel for pixel), High 384x240 (120%: about 4 ms more), Arcade 496x384 (248%, interlaced: a TV shows 240 lines a field, so more lines flicker). (Every screen but the settings since row 86.) Every 2D part of a race frame scales (sky, rain, snow, HUD, GOAL). High and Arcade have larger buffers only while chosen (`render_room`; Arcade two buffers, not three: 530 KB more, Expert at night then runs at the 256 KB reserve). At Low the HUD's small characters are sampled at the pixel's middle: averaged, the lap times were unreadable. Low draws the L report at 320x240, so its fps there is not Low's |
| 82 | The victory lap and the choice of music (the user, 22 December: "Add both") | After a top-three finish the port went straight to the staff photo; Pounding Pavement was on the cartridge but never played | **Done**: upstream's podium stages through the live intro scene (`race_victory_start`, 1214 ticks, about 21 s, START skips), the banner over it; any C button pressed or held from the transmission screen to the race's start (read at vblank while it loads) makes the race's music Pounding Pavement on any course, its finish and podium pieces with it (the user's choice, after the arcade's view buttons and Z) |
| 83 | Music for the settings and the pause, the weather in the attract (the user, 22 December) | The settings and the pause were silent; the attract was always clear | **Done**: docs/audio.md (`SOUND_MUSIC_SETTINGS`, `sound_pause`); `run_attract` takes the settings' weather as a race does (colours, sky, rain and snow, headlights, the rain's sound). The select screen's cars stay in clear light. Fixed on the way: the race pieces looped from their very start, not from their loop point (`wav64_set_loop` overwrote the file's loop), so after five minutes the intro came back and the night's cave ran out of step |
| 84 | Expert's moving scenery, the spin's smoke, the glass of Beginner's stands (the user, 22 December: "work on expert moving scenery, smoke when a car spins, and grandstand glass on beginner") | Left over from rows 3, 20 and 33 | **Done, console to see.** Expert: upstream's `expert_actors.h` ticks with the props (`nm_props_world_actors`): the birds, the big bird, the horses that run from a car near them, the statue, the victory lap's two horses, and its windows by bearing in place of the port's own copy. `world_clock.py` writes them (`CLK3`: a row a group, then upstream's actor table); placed meshes are lit as they turn (`anim_luma`), and left out off the screen or past 100 times their radius (`RENDER_PLACED_FAR`). If upstream's tick refuses (a horse off the ground data) they go away until the next race; the race goes on. Smoke: `nm_spin_smoke_t` in `race.c`, drawn as the other effects. Glass: the arcade's 64 models differ by one texel of the texture each, so the panes stay in the scenery and their texture moves in place (`MAT_GLAZING`, `glaze_move`): no object, no extra draw. |
| 85 | The cars' palettes made anew every frame (22 December, a look for what is left) | A car part's 16-colour palettes were rebuilt at each recolouring, though its light had hardly changed | **Done** (part of `race`, the objects' CPU time; no line of its own). The light a palette is made at goes up in steps of 8, the faces' shade takes the difference off again, and a palette already made at that light stands (`tops` in `struct instance`). Counted in ares: about 70% of them are no longer made. It saves CPU, and the race at Normal waits for the RDP: it can show at Low and in the heaviest scenes only. |
| 86 | The resolution on every screen (the user, 22 December: "make the resolution changes apply to all screens in the game except for the options menu. Also make sure bringing up the debug menu doesn't affect resolution") | Only the race took the chosen size; the menus, the attract, the pause, the victory lap and the results went back to 320x240, and so did a race at Low with the report open, without its HUD | **Done.** `resolution_set` once after the settings screen, nothing switches after it but Z+START (to the settings). The 2D screens go through `screen2d_mode` and `screen2d_blit` (`game/screen2d.c`): at 320x240 the 1:1 copy as before, at other sizes stretched and filtered, edges on whole pixels. The art itself is still the 320x240 art. |
| 87 | Rain 4.2 ms a frame over the clear race, 3.6 of them the RDP's (§0, 22 December) | Its two fog sheets, over a screen of blended, depth-read pixels (4.9 ms whole on 18 December, 2.6 less in bands: row 59); and 320 streaks, a call and a command of rdpq's each | **Done, console to measure** (`rain` against `rain sheets`, the old way). The fog is the RDP's own (`fogged`, `RENDER_FOG_NEAR` 30, `RENDER_FOG_FAR` 280: 28% at 100 units, 68% at 200, as the sheets gave). Row 43 ruled this out as needing two-cycle mode and the alpha the texture sets use: neither holds. Fog without blending runs in one cycle and reads no frame buffer, tiny3d works the fog out for every vertex anyway, and it takes the tile out of the alpha before the fog overwrites it. Glass keeps its alpha (no fog on it). The panorama's ground rows, which the sheets tinted, get that colour at load (`sky5551`). Snow and streaks are raw rectangles, some 30 a command. Test switch `rain_fog=1` (sheets), `2` (none) |
| 88 | Night 3.7 ms a frame over the clear race, 2.4 of them not the RDP's (§0, 22 December) | The cave's echo (about 1.4 ms of sound a frame), made when a refill needed it; each car's headlights three road queries a frame (row 80, since that photo) | **Done, console to measure** (`night`). The echo is made ahead while the CPU waits for the RDP (`room_reverb_idle`, from the race's wait), as far as its ring allows: the same samples (ares, a light scene: all but 25 of 3,300 blocks in the waits; a heavy one has no waits there, and it is made as before). Headlights out of the view are skipped before the road is asked; cars beyond 30 units ask every third frame. The picture is the same pixels (Beginner, tick 420) |
| 89 | Beginner's attract: the guard rail in front of the camera nearly white, the arcade's grey (what row 22 had left as "the road lighter") | A static face's light was that of the side most camera and car positions lie on. For a one-sided face those behind it voted too, though it cannot be seen from there: 542 faces of Beginner's, 5,157 of Expert's and 3,617 of Advanced's had the wrong side's light (by 8 levels or more). And the rail is flat and two-sided: two lights, one from the road, one from this shot | **Done** (`convert_cells.py`: `seen_side`, `BOTH_SIDES_NEAR`). One-sided faces take their one side; a two-sided face the attract passes close on its other side becomes two one-sided ones (481, 85 and 53 faces). Triangles: Beginner 11,026 to 10,926, the others within 0.3%. Against the arcade's frames at four ticks: closer or the same |
| 90 | Superspeed (the user, 22 December: "Add a new option to the settings menu - "Superspeed" with an off setting (default) a x1 and a x2 setting", X1 doubling every car's "max speed and acceleration", X2 twice that, "make crashes wilder and funnier to watch") | Running the simulation 2 or 4 times a tick would cost 8 ms a time. The physics keeps the arcade's speeds instead (grip, gears, engine sound, the opponents' decisions), and each tick moves and turns the cars 2 or 4 times as far (`nm_race_pace`, patch 0011) | **Done** (`race_set_superspeed`, settings row, EEPROM bits 5-6, `superspeed=N`). The player's way is taken in 2 or 4 stretches, each with the ground, walls, road and checkpoints, so it passes through none; that is the only added work. The pit stop and the rolling start keep the arcade's pace, the speed then built up over a second. In Chaos (23 December, the user: X1 and X2 to "substantially decrease the likelihood of flipping of just the player's car", Chaos "the current functionality of x2") the player's impacts count at the real speed, so more hits flip the car; at X1 and X2 they count at the arcade's pace (simulated, 36 races each: 105 flips to 13 at X1, 199 to 38 at X2); a flip is 2.5 (X1) or 4 (X2) times as high and turns 2 or 3 times as often, the opponents' with the attract's longer tumble; the crash camera follows the player's car up. Such times take no place in the records. The attract, the watched run and the benchmark stay at the arcade's pace. Off: the race test's hash and a frozen frame unchanged. A host simulation (90 races of random driving at 2, 3 and 4 times on the three courses, up to 12,000 ticks) never stopped; the opponents' laps are 2 and about 4 times as fast. Cost on the console: to be seen |
| 91 | The simulation 10.38 ms a tick and night 45.2 ms a frame (§0, 23 December; the user: "Switch distant opponents back to the simpler AI and work on the rest of the slowdown") | Every car on the arcade's full AI since 22 December. And a tick went over all 40 cars about seven times after moving them (order, neighbours, passing, collision window): 28 KiB through an 8 KiB data cache each time | **Built; the console to measure.** (a) The far tier is the default again (`coast=0`: the full AI; the recorded race of watch mode keeps it, its inputs were made with it). (b) `patches/upstream/0012-field-passes.patch`: one pass over the field, writing only what changed, then the 14 cars of the collision window alone; the drawn cells as bits in the cars' detail step; the coasting cars stepped together after the full steps, so the two do not push each other's code out of the instruction cache. Results unchanged (race-test hash; a host replay to its end). A host model of the VR4300's caches (cachegrind, x86 code: a guide only) puts the simulation's step about a third under the last build's, the tier most of it, (b) an eighth. (c) Night: a face's colour from a table instead of three multiplies (`tint`). The echo is not touched: its loops are tight already; `night dry` measures it. (d) The benchmark: `sim` without the ticks' sound (now in `s`), `w` without the ticks and the echo made in the waits, `t` (sim ms a tick) on every line |
| 92 | Beginner's intro camera not the arcade's (the user, 23 December, with a video) | The port had a circling camera of its own there; the arcade's keys for it name cars 3, 7, 4 and 2 as what the camera moves about, and in the arcade's picture it moves about the player's | **Done**: the arcade's keys, all about the player's car (`start_track_on_player`); the made-up camera (`intro_orbit`, the test option `orbit`) deleted. Nine moments compared with the video: the same picture |
| 93 | Attract: some of Beginner's trees with 2 sides in place of 4 (the user) | The scenery converter (row 89's split) dropped the back one of two faces lying back to back: 462 of Beginner's | **Done** (`merge_faces`: the way a one-sided face looks is part of what makes it a double). Beginner 10,926 to 11,242 triangles |
| 94 | The intro's shadow, crash parts and special cars drawn with other meshes | Its model numbers above 173 are places in upstream's list, not in this port's catalogue | **Done** (`intro_entries`: looked up by ROM address) |
| 95 | Settings row ENGINE VOL: NORMAL, LOW, OFF (the user, 23 December) | | **Done** (`sound_engine_volume`, `engine_vol=N`; EEPROM byte `ENGINE_AT`). OFF saves the mixing of up to 8 sounds |
| 96 | The transmission screen's music to play on while the course loads (the user) | The output ran dry: nothing refilled it during the load | **Done** (`render_idle` in every long piece of the load, patch 0013 for the collision data). Longest wait between refills 75 ms of the 160 the buffers hold (Advanced and Expert); on the console, the reads may differ |
| 97 | The settings screen's music once, another of the four each time (the user) | | **Done** (docs/audio.md) |
| 98 | Superspeed: any touch of an opponent flips and crashes it (the user) | | **Done** (`nm_race_pace.knocks`, patch 0013), at X1, X2 and CHAOS. Off: nothing changes (race-test hash) |
| 99 | Car select: the car under the cursor lit, the stray "CAR" by the manual sign gone (the user) | The highlight's ring was cut from a capture with that text over it | **Done** (`cars_objects`: the select screen's bright and dim lights; `convert_select.py`: the ring's clean half mirrored) |
| 100 | Night: the cars' own headlights bright (the user: "whatever method is least costly") | | **Built; the console to measure.** Two glowing hexagons on each of the nearest 10 cars that face the camera (`submit_lamps`): one matrix, one mode, no texture for all of them |
| 101 | Lighting closer to the arcade's at no cost; a shadow under the player's car only (the user) | In the open the port was already within a few percent. Missing: Advanced's tunnel, where the arcade turns its light as the car passes each lamp | **Done**. The scenery's part is worked out by the converter (`tunnel_light`, 473 faces, 10 lamps): free at run time; the cars take the race's own light direction (`render_frame_t.light`), also free. Compared with the arcade's attract, light and dark places the same. The player's shadow half see-through, the others' not drawn |
| 102 | Triangles too small to see cost as much as large ones (§0, 23 December, second photo) | Half of the scenery's triangles cover 4 pixels or fewer | **Done** (0.8 ms on the race, §0). tiny3d's RSP program drops a triangle under one pixel's area before its setup (`patches/tiny3d/0002-small-triangles.patch`, `t3d_state_set_small_triangles`; its unused point lights made room), objects at a quarter pixel (far cars vanished at one). In ares 0.07 to 0.12% of the pixels change, none that show. `small_tri=1` draws them all |
| 103 | A "Potato" resolution like the old 60 fps mode, with the opponents (the user, 23 December) | | **Done**: 18.0 ms, 55 fps on the console (`potato`). Races at 160x120, the other screens at 256x192. In a race: one sky colour, all fading into it from 110 to 300 units and nothing beyond, faces small or seen from behind left out, no props, moving scenery, pit crew, headlights, echo, flakes or streaks, the scenery's textures halved, the nearest 14 opponents at the lowest detail, the near AI tier (row 46). Nothing of it outside a Potato race (`potato_set`) |
| 104 | Saves that cannot be corrupted; settings and records cleared from the menu (the user) | A save cut by the power left a mix of old and new blocks | **Done** (`game/save.c`). Each block has two copies with a number and a CRC-32, written in turn: a cut save leaves the last one whole. A bad copy is never read. Older saves are taken over. `tools/save_test.c` cuts the power at every point of 6,240 saves on the PC. Only the cartridge's save chip (EEPROM) is ever written, never its ROM or firmware. Row CLEAR SAVED DATA (pressed twice) |
| 105 | Music off (the user) | | **Done.** The row MUSIC: ON, NOT IN MENU (the old MENU MUSIC OFF), OFF everywhere; effects and voices stay |
| 106 | Night: horizontal lines through the lights at some resolutions (the user) | Shapes with an edge along the picture's rows overshoot at that edge, a bright line; the lights' dither fell on the ground's own; far lights a row or two high came and went between an interlaced picture's fields | **Done** (`submit_pools`: no level edges, `DITHER_NOISE_NONE`, far headlights fade out, the lamps two rows at least), checked in ares |
| 107 | The attract's music from its first picture; the settings' music stuttering at power-on (the user) | The music started before the load; the settings screen drew faster than the sound was refilled | **Done** (`sound_music_hold`, `sound_music_release`; the sound's refill loop). `sound_underruns` now counts real gaps (it read 0 whatever happened: the tables' old `dry` meant nothing) |
| 108 | "Rolling start" and the other courses' first sounds only once the race shows (the user) | The race's clock ran while its first picture was still loading | **Done** (the first picture is drawn and shown before the first tick) |
| 109 | Spectator mode (the user, 23 December) | | **Done** (`game/autopilot.h`, `race_watch`, the row SPECTATOR). The computer drives your car on the opponents' eight lines at 1.04 to 1.09 times their speed, another each race, and changes line to pass; views and the free camera as usual. D-pad left and right: the car behind or ahead, with the free camera only, its place and speed on the HUD, no lap times. No record, no initials. The arcade's engine, contacts and crashes stay; the car's place across the road is set, as steering its physics by the wheel lost whole races on Expert. The clock gets ten seconds where it would run out. `tools/native/autopilot_race.c`: 17 of 18 whole races finished inside the arcade's clock, places 1 to 12 |
| 110 | What the RDP's time per pixel is made of (§0, 23 December, third photo) | | **Answered (24 December, §0): 11.5 ms of the race's 28.6 go to the depth buffer**, by the benchmark's `no depth` (the picture is wrong with it: a measurement only). Row 117 |
| 111 | A BOOT MENU (solo, multiplayer: row 116, time trial, spectator, options) and an OPTIONS MENU for the rest; A or START choose, and save and go back (the user, 23 December) | The modes were rows among the settings | **Done** (`game_settings.c`). The mode is not saved. Time trial and spectator exclude each other now. CLEAR SAVED DATA is right twice, as A leaves the menu |
| 112 | An FPS counter in the bottom left corner, off by default (the user) | | **Done** (`fps_draw`, row FPS COUNTER, `fps=1`): the last second's frames, in races, the attract and the victory lap |
| 113 | The debug screen behind a switch, off by default (the user) | | **Done** (row DEBUG MODE, `debug=1`): L does nothing in a race without it |
| 114 | Autumn, a fifth weather (the user, 23 December: orange and brown trees and grass, falling leaves, a vivid sunset, harsher shadows on the cars) | Colours are made as the course loads, so only the sky (the gradient and the clouds over it, where snow and rain draw the gradient alone) and the leaves (320 at most, few in view) cost a frame anything | **Done** (`RENDER_AUTUMN`, `weather=4`; the clouds stay, `sky_cut`; the cars' light low and with more contrast, `harsh`; the player's shadow darker). Not measured on the console |
| 115 | No rain, snow or leaves in tunnels and under bridges (the user, 23 December) | They fell round the camera wherever it was | **Done**: a table of roofs per course (`tools/scene/convert_overhead.py`, 3 to 17 KB in memory, 22 to 52 KB with autumn's trees), looked up once a flake; rain's sound stops there too |
| 116 | Multiplayer, an experiment (the user, 23 December): two players in one race, the top and the bottom half of the screen | The race, the HUD and the renderer know one player | **Done** (START MULTIPLAYER GAME, `multiplayer=1`; `autopilot=1`: both cars the computer's). *The race:* `race_seat` puts either driver in the player's place (their car as car 0, with the scene about it), so all of the arcade's one-player code serves both; a tick steps the first driver with the opponents, then the second alone (`patches/upstream/0014-two-drivers.patch`: pairs of cars collide once, an opponent races the nearer driver, one in the pit does not touch the other). The second starts beside the first in the place of the opponent nearest on the grid. Who is done coasts until the other is. *The picture:* a half is a frame to the renderer's rings (`render_frame_t.half`), its view 0.85 by 0.75 of the whole one's and cut above the horizon. *The HUD:* the same art moved, no traffic panel, map and tachometer smaller, the last four lap times. *Sound:* one engine (the faster), one voice at a time. Left out: records, name entry, victory lap, free camera. Two views fragment Expert's memory: a car or a building's second buffer now frees scenery out of view before it is given up. Console (24 December): 81.5 ms, 12 fps (`2 players`), most of it the simulation: row 118 |
| 117 | The depth buffer: 11.5 ms of the race's RDP time (§0, 24 December) | Every pixel of the scenery is tested and written, though most faces hide nothing drawn after them | **Built; the console to measure** (`race` against `all depth`, at the stops too). *When the game is built*, `tools/native/autopilot_race.c` drives four whole races a course, one a view, and keeps some 5,000 to 7,500 cameras; `tools/scene/draw_order.c` draws the scenery from each and finds which face hides which, puts every chunk's faces in the order that leaves least hidden wrongly, and picks the faces that keep depth (a minimum cut: a pixel with depth against a wrong one). Without depth: 39% of the scenery's pixels on Beginner, 66% on Expert, 67% on Advanced; wrong in a picture, 18, 78 and 47 of 76,800 pixels on average, about 800 at most. *In the game* (`SCNB` files): the chunks' faces without depth from far to near, then the opaque cars, the faces with depth from near to far, the rest as before. Everything with depth as before in the attract, the pit stop and the free camera, whose cameras the tool has not seen (`all_depth`; the scenery is read again when that changes: a short hitch). Better than before: skid marks, Expert's start line and the shadow under the car, which the road's depth partly hid, are whole |
| 118 | Two players at 12 fps (§0, 24 December) | The second driver's pass went over the whole field again: order and neighbours, the sounds, the HUD's radar, how detailed each opponent is to be drawn; the last two in every one of the 4 or 5 ticks a frame, though one is shown | **Built; the console to measure** (`2 players`). `patches/upstream/0015`: the pass over all cars (order, neighbours) by turns, a driver's one tick in two, contacts still every tick; the scenery's cells, the opponents' detail and the HUD's other cars only in the tick a frame shows (`race_input_t.unseen`), in every mode. Checked with the computer driving both cars at one pace: places and speeds as before on all three courses. Tried and dropped: the far cars stepping one tick in eight, not four (the field got slow, the players 10 places better after a lap); the contacts by turns too (a touch slowed the car half as much). The near AI tier (row 46) for two players only: row 137 |
| 119 | Menus (the user, 24 December): two pages of options, Direct Boot, the Z+START line, Disable Custom Content | | **Done** (`game/game_settings.c`). DIRECT BOOT skips the boot menu at power-on only; Z+START always comes back to it. DISABLE CUSTOM CONTENT asks first; it hides the port's own rows and modes, and they do not apply while it is on (what they were set to is kept). In the options menu A now changes a row; START or B go back |
| 120 | Change Controls (the user, 24 December): both players', kept apart | | **Done** (`game/controls.c`, the picture `tools/menu_art.py`, redrawn from the user's reference): every button to any action, the D-pad to steer with, a player's defaults. Z+START stays. The menus keep their own buttons. The mapping was tested on a PC with a made-up pad; ares has none |
| 121 | A sound test with a spinning cube (the user, 24 December) | | **Done** (`game/sound_test.c`): the arcade's own names for its sounds (`tools/sound_names.py`, from the program's test menu). The cube wears the user's cat, by their wish: `game/art/cat.png`, 81x81, the one picture of theirs in the repository |
| 122 | Filtering off as one setting (the user, 24 December) | | **Done** (`render_sharp`, `settings.unfiltered`): nearest texels, no anti-aliasing, and the video chip's own smoothing off where it can be: below 320 pixels a line (Low, Potato) the chip must resample |
| 123 | Superspeed: X1 and X2 crash a little easier, never land backwards (the user, 24 December) | | **Done** (`game/superspeed.h`, patch 0016). Simulated on a PC: X1 from 0.8 to 3.0 flips a minute, X2 from 3.3 to 4.0, Chaos as it was (7.5); no landing backwards in any |
| 124 | Autumn's windows: scrolling clouds on an orange sky (the user, 24 December) | They were one plain colour | **Done** (`sky_window_palette`) |
| 125 | Sound effects off, engines and rain too; the engine volume for every car noise (the user, 24 December) | | **Done** (`sound_effects_enable`, `car_notes` in `game/sound.c`). The Rumble Pak and the music go on |
| 126 | Potato too coarse (the user, 24 December) | 160x120 | **Done, console to measure** (`potato` in the benchmark, 18.0 ms before): 208x156, 1.7 times the pixels, two thirds of Low's. The line across Advanced's road did not show at tick 1100 any more |
| 127 | Both countries in one ROM, a language row (the user, 24 December) | `REGION` chose one at build time | **Done** (`game_country`, `docs/building.md`): select screens, HUD, its unit, the attract's text, two voices; 1 MB. The USA warning screen shows for INTERNATIONAL only |
| 128 | The Saturn's soundtrack, in a second version of the game (the user, 24 December) | | **Done** (`make game-saturn`, `sound_saturn`, docs/audio.md and building.md): one program, the row SOUNDTRACK where the ROM holds `saturn/`. 63.5 of 64 MB (46.5 since row 129) |
| 129 | The ROM smaller, everything in mono, a race no heavier (the user, 24 December) | 43.2 and 63.5 MB | **Done** (docs/building.md, "What the ROM holds"): 26.2 and 46.5 MB. The race songs' repeats stored once (docs/audio.md), effects mono and shared, the cars' equal parts once and their vertices 20 bytes a pair, equal pictures once, what loads behind a loading screen packed. In a race: one mixer channel an effect instead of two, one engine gain, night's echo with one tail instead of two, 126 KB more heap; a car part read for the first time is 37% less to read and then spread out by the CPU, about even. **Not measured on the console:** loading times (less to read, then unpacked) |

| 130 | The race's code does not fit the instruction cache (§0, the study) | GCC placed code that never runs in a race between code that does | **Done, console to measure**: hot files compiled with the branch counts of seven races (`tools/native/profile.py`, `PROFILE=` in the Makefile; docs/building.md, "The profile") |
| 131 | Functions a frame goes between evict each other | Where the linker puts them is luck | **Done, console to measure**: 420 functions placed by a search over traces of three races (`tools/native/layout.c`, `layout.txt`). Rows 130, 131 and 133 together: 38 to 55% fewer instruction misses |
| 132 | Small look-ups that miss the cache or call the library | `catalog_entry` searched 1,145 models; `lrintf` and `sqrtf` were calls | **Done**: a hash table; one instruction each (`src/platform/rint.h`, `-fno-math-errno`) |
| 133 | Colouring the cars' faces was the largest single part of the CPU's drawing (16 to 27% of its code, a third of its data misses in Beginner's pack) | Some 700 faces a frame lit and written anew into each car's own copy of its mesh | **Done, console to measure** (`cpu light` in the benchmark, `cpu_light=1`): tiny3d's program lights them (`patches/tiny3d/0003-face-light.patch`: the arcade's formula, highlight and brightness included), one copy of a mesh for every car, its palettes loaded once a pass. Day, night, snow, rain and autumn compared with the CPU's: 0.1 to 0.4% of the picture differs noticeably, but for falling rain and snow. Window glass that slides and one odd material stay on the CPU |
| 134 | The panorama's ground was drawn under the road | Most of the 129 to 160 rows below the horizon are covered | **Done, console to measure** (`all sky`, `whole_ground=1`): in a race its first 32 rows, then their colour as a fill: 21,000 pixels and 25 KB of texture a frame less, about 0.6 ms of RDP. Three courses looked at with the fill in magenta: at most 0.2% of the screen shows it, at Expert's start |
| 135 | 30% of the data misses were on the 40 cars' records | A tick used 28 cache lines a car, its fields spread over 704 bytes | **Done, console to measure** (patch 0017): the members reordered by a search over every access of three races: about 45% fewer misses there, 13 to 19% of all. The race test's hash is unchanged. Patch 0019: the self-test's layout checks and digests follow the new order (it had not built since) |
| 136 | Waiting for a frame buffer, the CPU took the memory from the RDP | The polling loop's data and the interrupts' evicted each other: 3,000 lines fetched a frame, by the luck of row 131's order | **Done** (`wait_step`): 10 us between two looks, touching nothing |
| 137 | Two players wait for the CPU (row 118; the user, 24 December: "turn on simpler AI for nearby cars on 2 player mode. Make sure it still feels like the arcade though") | In two-player races the opponents 6 to 15 profiles ahead of a driver (50 to 120 m) and 3 to 5 behind stepped fully every tick. Found on the way, in every mode: a car's distance was counted with its laps (`rank_key`), so one being lapped was a lap away from the player it was beside, and coasted 3 ticks in 4 there; with two players it could also drive against the wrong one | **Done, console to measure** (`2 players` against `2p old AI`; `coast=1` is the old way). The near tier (row 46) on when two play, one full step in 2; off with Superspeed (too far between steps). Patch 0018: distances by the road, whatever the laps; and every car within 32 units of a driver, the distance at which the arcade's opponents start to block, dodge and pass, takes all its steps, in both tiers. `tools/native/two_drivers.c`, 24 races a course (full steps a tick; place, ticks a lap and passes as with the arcade's steps, well inside their spread): Beginner 17.2 to 15.7 of 37, Expert 12.1 to 10.8 of 28, Advanced 8.5 to 7.3 of 18; the cars ahead turn up to 0.3 to 0.7 degrees more unevenly between two pictures. No coasting car within 23 units of a driver (before the patch they could touch: 8,413 ticks under 12 units in 36 races). The race test unchanged |
| 138 | Two players on Expert: scenery missing from about lap 2, in the end the road too (found in ares, 24 December, in a whole race) | A leak of row 133's: `instance_get` left `in->shared` as `realloc` found it, and an instance taken for a shared one had only the first of its two copies freed. 13 KB every 460 ticks with one player, 22 to 29 with two, in every mode and from one race to the next | **Done**: one line. What is left after `render_trim(1)` no longer grows (three races, to the byte on Expert). ROMs of `1034088` to `7b9c505` have it: not to be judged by, least of all the benchmark's last race lines |
| 139 | Potato at Low's resolution (the user, 24 December) | 208x156 | **Done, console to measure** (`potato`): 256x192, 1.5 times the pixels; the cuts as they were. About 5 ms of RDP more than at 160x120 (18.2 ms a frame then) by the cost of Normal's pixels, less since row 117. **Why the resolutions run alike** (the user asked): of the RDP's 29 ms at Normal only about 12 go with the pixels; the triangles, the texture and palette loads and the depth buffer's upkeep are the same at every size, and at Low the CPU is the next limit (1.5 ms of wait left). Potato is faster for its cuts, not its size |
| 140 | "the benchmark races look like they run noticably better than how they do in the actual game … Would implementing a temporary benchmark mode into the main game rom be better?"; "I want to just push 1 button and for the game to do the rest" (the user, 24 December) | The benchmark ROM's race stage is one scripted run of 40 s that misses Beginner's slowest stretch (§0, evening) | **Done**: L on the boot menu, or its row START BENCHMARK (`run_benchmark`, `recorder_*` in `game/main.c`; docs/hardware.md §4). The game's own `run_race` with Spectator's driver and the settings as they are: three laps of Beginner, one of Advanced, one of Expert, then one screen. In ares: whole runs to the screen |
| 141 | Trees: Beginner's last bend and start straight draw 150,000 pixels of cutouts a frame, nearly all with depth (§0, evening) | Row 117's tool took a cutout for a solid quad, so everything seen through its holes looked hidden, and it kept its depth. The clear edges of a tree's texture cost as much as the tree | **Built; the console to measure** (the game's benchmark; `race` against `all depth`). *`draw_order.c`* reads the cutouts' texels: a hole hides nothing. Its pictures also hold the race's own fixed objects (once missed: white shapes showed through Beginner's trees) and boards for cars across and along each lane. Scenery's pixels without depth: Beginner 39% to 68%, Expert 66% to 76%, Advanced 67% to 66%. Wrong in a picture, of 76,800: 61, 69 and 35 on average (18, 78 and 47 before), 1,120 at most, on Beginner mostly a tree over a tree, which counts half (`LEAVES`); where a car would show through, 50, 56 and 46. *`convert_cells.py` `crop_cutout`*: a cutout's empty edges cut off, as one quad or two with a shared edge: Beginner 5,607 to 5,906 faces, 8% fewer cutout pixels; the other courses have next to none. An object or a car seen through a face weighs more on Beginner (`strict`), where the trees stand between them |
| 142 | The player's car: 31,000 pixels and 360 triangles a frame | Parts behind other parts (§0, evening, guessed 1 to 2 ms) | **Measured, not built**: 90 of its body's 327 faces are never seen from the race cameras, but they are 0.2% of its pixels (they face away or lie edge on) and 4 KB of its textures. What it costs is what is seen: the body, its liveries painted over it in layers, the shadow (8,700 pixels), glass and wheels. Smaller copies of its textures: about 0.2 ms, not worth it |
| 143 | After a race on Advanced the race on Expert did not start ("race start failed"; found by row 140's benchmark in ares) | Not memory in all but in one piece: Expert's contact pack takes 598 KB at once. After a race the heap was in some 17 pieces, held apart by 800 KB of small blocks made while it ran: the HUD's sprites at the race's size, the silent effects' open files and mixer buffers, the frames' command queues. The same could happen in the normal game | **Done**: the HUD's sprites are made before the course is loaded (`hud_resolution`), the others let go between races (`sound_trim`, `unload_course`), the cars out before the next course. 17 to 39 KB are left scattered (ares), and the largest free block before a course is 1.9 MB or more. Expert starts after the other two |
| 144 | The version on the screen; quicker, scrolling menus; the TIME EXTENSION banner; Superspeed X.5 (the third list's 1, 2, 6, 12, 13) | | **Done**: "Prerelease" at the bottom right of the boot menu (when the user is ready for a GitHub release, ask them for its name); the menus' backs scroll to the right without a join; the banner drawn for each resolution's own size; X.5 between OFF and X1 |
| 145 | Night, autumn and the windows in each weather (14 to 19) | Pictures laid over others; headlights drawn ahead of the car | **Done**: all of autumn's grass brown; night's sky with clouds and stars in autumn's style; the windows' own scrolling clouds by another palette in each weather; a car's headlights begin at its lamps, and headlights and floodlights light the cars they reach. Its cost by the console's `night` line |
| 146 | Z+START crashed at times (10) | It jumped back to `main` in whatever state the game was | **Done**: a full reset through the cartridge's own boot code (`game/reset.c`); in ares over and over with `reset=N`, also as a race loads. Real hardware is the test |
| 147 | Rumble like an engine (7) | It rumbled for hits only | **Done** (`game/rumble.c`): each pad follows its own driver's revs, driven at every vertical blank; a big jolt in a crash and smaller ones as the car lands; the menus' choices, the engines' start and idle; RUMBLE: normal, high, off, low. ares has no motor to feel it with |
| 148 | RESIZE SCREEN; MIRROR MODE; Spectator without map and traffic panel (9, 11, 20) | | **Done**: the size and place are the video output's alone (`game/resize.c`): the pixels drawn stay the same, and so does the frame's time. Mirror turns the projection's x round and the steering with it: about nothing a frame. Signs read backwards; the voices and the course's arrows are not changed |
| 149 | Head to head (8) | | **Done** (upstream patch 0020): the time trial for two, places shown, no records, no name entry, no victory lane; the two cars still collide |
| 150 | The time trial's own tables (3) | Its times went into the arcade's ranking | **Done**: 16 places a course in a block of their own in the EEPROM (two copies, as the others; `tools/save_test.c`); no place on the HUD, no calls about other cars; the finish compares the time: a place gets the results and the initials, none gets GAME OVER alone. Superspeed's times take no place. With Time Trial as the last mode the attract's ranking shows its table |
| 151 | Superspeed in the attract, its cars crashing into each other (5) | | **Done** (patch 0021): the cinematic and the demo at the setting's pace from the first tick, any two cars that touch crash; the victory lap stays at the arcade's |
| 152 | Rain's tornado (4) | | **Done** (`game/tornado.h`, `submit_tornado`, patch 0021): one race in 5 in the rain, 10 to 45 s after GO, for 75 to 120 s; it wanders along the course from side to side, lifts and hurries through tunnels, throws every car it touches and is heard within 170 units. `tornado=2` for one at once. Its cost only while it is seen: some 140 triangles, close up a lot of see-through pixels; no benchmark line |
| 153 | The profile made again after the list (rows 130, 131) | A race runs new code: rumble, night's lights, the tornado | **Done**: seven races' counts and three traces anew; the new order misses the instruction cache 8% less often in them than the old one (counted, not a speed) |
| 154 | The trees again: Beginner's avenue, the slowest place in the game (§0: 23.6 fps, the RDP 38 ms) | Seen from down the road most trees stand behind others: in the dearest pictures half the scenery faces drawn show nothing at all, and most of the textures loaded are for trees with more texels than pixels | **Built; the console to measure** (the game's benchmark against `1fb1513`'s). (1) *What is drawn from how far*: `draw_order.c` `choose_steps` draws whole races' pictures (row 117's cameras, moved 4 units to either side too, and turned round as in a crash) and for each of four distance steps of a chunk (its nearest point up to 30 units, 80, 150, beyond) leaves out every face no picture would change by more than 10 pixels without; a tree with a like tree behind counts a 20th. Nor may a square of 16 by 16 pixels miss more than about 15 in all: without that limit a far hillside went missing on Advanced and parts of a bridge on Expert, each face small, all of them gone. Drawn past 30 units: Beginner 2,583 of 5,920 quads, Expert 8,859 of 26,067, Advanced 8,160 of 15,547. Changed in a picture: 70 of its 76,800 pixels on average, 250 to 490 at most. (2) *Far textures at half size* (`convert_cells.py` `small_axes`, `render.c` `mat_smaller`): at the last two steps, along the axes where a texture has at least 1.5 texels a pixel; 20 to 40 KB a course; not at a resolution over 320 across. The chunks' blocks hold a step each (`record_cell`), chosen by distance as they were near and far before. Counted in ares, whole frames of the same stretches, cars and HUD included (before, after): triangles the scenery sends 3,370 to 2,062 Beginner, 4,726 to 2,625 Expert, 3,196 to 1,727 Advanced; textures 497 to 422 KB, 390 to 306, 384 to 341; the RDP's work by row 88's model 9, 11 and 6% less, by the trees 12 to 14%. The attract, the pit stop and the free camera draw everything, as before |
| 155 | Z+START crashes on the console (the user, 25 December) | Row 146's reset wrote the video chip's `VI_H_VIDEO` wherever the picture was: written while a picture is drawn it can hang the chip for good (n64brew's wiki, Video Interface), which no emulator does. It also left the chip on through the restart, read the boot code by `io_read`'s old addresses (a warning over USB for each of 1,008 words, interrupts off) and left the FPU's traps on with their handler wiped | **Done, the console to test** (`game/reset.c`): the sound's last buffers played out, the video chip turned off in the vertical blank as libdragon's `vi_close` does, the traps off, the CPU's status as the console's own start leaves it. In ares it comes back as before |
| 156 | Night's lights as horizontal lines, on the console only (the user's two photos, 25 December) | `submit_pools` tested the headlights and glows against the depth buffer, but its triangles were sent without depths (`T3D_FLAG_DEPTH` missing). The RDP then tests what an earlier triangle left behind: the light fights the road in rows of equal depth. The emulators take 0, always in front, so the pictures there were whole (row 106 looked for it in the edges) | **Done, the console to see** (the flag). Every other place that draws with the test was checked: they have it. The light now also stops at walls and brows, as the test was meant to do |
| 157 | The benchmark at the default settings, and in the options menu (the user, 25 December) | It ran at the settings chosen, so photos could not be compared | **Done** (`settings_benchmark`; the settings chosen stay saved). START BENCHMARK is on the options' last page, L on the boot menu does nothing. Going from Arcade back to Normal crashed at first: `render_room` set the picture's size without the viewport's, so the race drew past the smaller buffers; `picture` now sets both |
| 158 | The menus: scrolling to the left, smoothly, and laid out to be read (the user, 25 December) | The back moved whole pixels, one every four frames | **Done** (`menu_back`): a quarter of a pixel every frame, between the pixels too (bilinear), darkened as it is drawn in place of a second pass over the screen. The boot menu: the modes, then the options apart; Z+START's note in small letters at the foot. The options: four pages by subject (game, picture, sound, system), rows farther apart, `>` where a row opens something, CUSTOM CONTENT ON or OFF in place of DISABLE and ENABLE |
| 159 | Rain "a bit more realistic … more impressive for the n64 hardware" (the user, 25 December) | The drops were upright lines of one brightness, at 200 mph too | **Done, the console to measure** (no number yet; potato has none of it). Each drop a thin triangle along its way past the camera in a fiftieth of a second, from its fall and the camera's speed: they stream out of the road ahead at speed, upright when standing; brighter near (`streak_words`, 8 words each to the RDP). 56 splashes on the plane of the road at the player's car. Spray: three soft clouds behind each of up to 8 fast cars, by their speed (`frame_rain`, `submit_spray`) |
| 160 | Expert's palms: leaves floating over nothing (the user, 25 December) | Row 154's distance steps leave a face out where it covers under a pixel or two in every picture the cameras took. A palm's trunk is thin and its crown is not, so beyond 30 units 50 to 99 of the 145 to 202 crowns drawn had lost pieces of their trunk | **Done** (`draw_order.c keep_posts`): a tall, narrow face whose top is at another face's foot takes over that one's steps, from the crown down. All three courses: every trunk piece under something drawn is drawn too. Expert draws some 9% more faces past 30 units (9,645 for 8,859) and 21% more past 150 (3,350 for 2,778): thin ones |
| 161 | Rain, snow and leaves: where they stop, and when (the user, 25 December) | A roof was any surface 3.5 units over another one: 409 places on Beginner, which has none; under it the rain's sound stopped dead. The weather went on behind the pause menu and the results | **Done**. Roofs come from the arcade's own mark for its tunnels (road flag 256, `convert_overhead.py`): none on Beginner, one stretch each on Advanced and Expert. Under them the rain is heard from outside (`sound_rain`, 0.08 for 0.30). `render_set_fall`: the pause holds every drop, flake and leaf where it is; the portrait, the results and the name entry have none, nor the rain's sound; the victory lap has both |
| 162 | The options menu: C left and C right turn its pages, R puts its rows at their defaults (the user, 25 December) | | **Done**; the line at the foot says so. Controls, screen size and the saved times keep their own screens and stay as they are |
| 163 | The same files on every computer | Sums that end on a tie came out one way or the other by the processor's arithmetic, so a ROM made elsewhere differed in a few bytes | **Done**: the converters round what they compare or write to a fixed number of digits; all scenery, cars and HUD pictures the same under two kinds of arithmetic. `draw_order`'s answers are kept in `build/orders`: only new scenery takes its minutes |

### Execution order

The first plan's order (one console session, then the cars, the engine sound, the per-frame world) is done; its steps are in
git before 22 December.

- **Confirmed on the console by the user:** 1 (cars sinking), 2 (seams), 3 (stand windows), 4 (flickering signs), 7 (the
  Advanced tunnel's lighting), 8 (Expert's buildings, 17 December), 14 (rumble), 15 (pause), 18 (start signal), 19 and 21
  (the HUD), the car-select and "start your engines" backgrounds, the start's tyre smoke.
- **Done, not yet confirmed there:** docs/console-checklist.md is the list, newest first.
- **Open:** nothing in the table but what the console has yet to show.

The rules for what comes next: what is half done is finished first; the user checks on the console in one session, with
one ROM and as few photos as possible; speed comes before the features that cost speed, and each of those is measured by
the benchmark when it lands; items that share code are done together.
