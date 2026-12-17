# Console checklist

## This batch (built from `dev`, December 17, fourth session): two ROMs

| ROM | What |
|---|---|
| `sloptona64-bench-usa.z64` | The benchmark: boots straight into it, about six minutes, ends on one table |
| `sloptona64-usa.z64` | The game |

## 1. Benchmark: one photo
- [ ] Run `sloptona64-bench-usa.z64` and leave it until the table appears (no pad needed, about 6 minutes).
- [ ] **One photo of the whole table**, the two lines at the bottom included.

What is new (docs/hardware.md §4): two `race` lines under the table, `new` (this batch as built) and `old`
(the same race with this batch's car-lighting changes switched off). Compare their `fr` (frame ms) and `obj`
(the cars' CPU ms). The last line: `fpu/tick` and `light ns A/B/C`, the cars' lighting maths in ns a face:
A the old way (face by face), B the new way (once per distinct normal), C the new way without the shine.
The very last line, `sound W: music X fx Y engine Z`, splits the race's sound time (ms a frame): W with
everything, X, Y, Z what the music, the effects and the engine each cost.
The emulator says B is slower than A; the console decides. (The last ROM's `light ns` numbers were wrong:
a timer bug, now fixed.)

## 2. In the game (`sloptona64-usa.z64`)
- [ ] **Start smoke (new).** On Advanced and Expert, hold the accelerator through the countdown: at GO
      the rear wheels should smoke for about a second. Does it look right (amount, how long, see-through)?
- [ ] **Start screech.** At the same moment: do you hear the tyres screech? The arcade sends the same
      skid sound every third of a second while the wheels spin, and the port now sends it as the arcade
      does (one quieter variant never played before). If it is still missing or too quiet, say which.
- [ ] **3, 2, 1, GO sounds (new).** On Advanced and Expert: the signal's sounds as it drops in, a beep at
      3, 2 and 1, and GO with its voice. Do they come at the right moments?
- [ ] **Sparks.** Scrape a wall with the left or right side: sparks at the front corner (the arcade's rule:
      side contacts, not head-on hits). Do you see them?
- [ ] **Car select (fixed).** The two turning cars: the door number and decals should now sit straight,
      as in the arcade. Do they?
- [ ] **Cars far away.** They skip the lighting's shine, and now update their shading at most every 4th frame.
      Do distant cars look any different to you (flicker, steps in their shading as they take a bend)?
- [ ] **Opponents behind you** now take a cheaper path once they are a short way back. Anything odd about
      cars behind you (in the mirror, or when they catch up)?
- [ ] Still open from the last ROMs: Expert's buildings (the windows about 20–30 s in), the Beginner pit
      crew (legs, nobody disappearing), and 3 or more races in a row without a crash.
- [ ] Your impression of the frame rate in a full race, compared with the last ROM.

## 3. Still waiting for a console look (earlier ROMs)
- [ ] Engine rumble (sound)
- [ ] Mirror sky reflections
- [ ] Advanced: car windows go dark in the tunnel
- [ ] Near opponents' cars (the intro models close up); far opponents never move oddly when you catch up

## Also useful
- A photo of any crash screen.
