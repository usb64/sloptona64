# Console checklist

## This batch (built from `dev`, December 16, third session): two ROMs

| ROM | What |
|---|---|
| `sloptona64-bench-usa.z64` | The benchmark: boots straight into it, about three minutes, ends on one table |
| `sloptona64-usa.z64` | The game |

## 1. Benchmark: one photo
- [ ] Run `sloptona64-bench-usa.z64` and leave it until the table appears (no pad needed).
- [ ] **One photo of the whole table**, the two lines at the bottom included.

What is new (docs/hardware.md §4): the last line ends with `light ns A/B/C`, the cars' lighting maths
timed on the console, in ns a face: A the old maths, B the new (with the shine), C without the shine
(far cars now skip it). The `race:` line's `sim/tick` also shows the player's physics change.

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
- [ ] **Cars far away.** They now skip the lighting's shine (the glint on the paint). Do distant cars
      look any different to you?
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
