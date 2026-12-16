# Console checklist

## This batch (built from `dev`, December 16): two ROMs

| ROM | What |
|---|---|
| `sloptona64-bench-usa.z64` | The benchmark: boots straight into it, about three minutes, ends on one table |
| `sloptona64-usa.z64` | The game |

## 1. Benchmark: one photo
- [ ] Run `sloptona64-bench-usa.z64` and leave it until the table appears (no pad needed).
- [ ] **One photo of the whole table**, the two `race:` / `sound` lines at the bottom included.

What it measures (docs/hardware.md §4):
- the rows at the five stops: `no anim` is new (the moving scenery left out: what the flags and banners
  cost; in ares about 5 ms at Advanced's grid, nothing on Beginner); `one tex` is gone (texture grouping
  was settled on December 16).
- the last two lines are new: about 40 s of the Beginner race played as the game plays it, with sound
  and the HUD: the average frame, the simulation's time per tick, the sound's time per frame, **dry** (the
  times the audio ran out, a click each) and the ticks dropped.

## 2. In the game (`sloptona64-usa.z64`)
- [ ] **Expert's buildings (fixed, your report).** About 20–30 s into the race, before the road goes under
      the buildings: the windows should now be blue reflective glass, the reflection changing as you
      drive. Do they look right? Anything else still broken there (a photo of it)?
- [ ] **Beginner pit stop (fixed).** The crew: does every worker keep their legs, and nobody disappear?
- [ ] **Races in a row (fixed).** In ares the third race in a row crashed while loading (a memory
      problem; four runs of five). Run 3 or more races in a row without resetting, through the
      results each time. Any crash?
- [ ] Your impression of the frame rate in a full race, compared with the last ROM.

## 3. Still waiting for a console look (earlier ROMs)
- [ ] Engine rumble (sound)
- [ ] Mirror sky reflections
- [ ] Advanced: car windows go dark in the tunnel
- [ ] Near opponents' cars (the intro models close up); far opponents never move oddly when you catch up

## Also useful
- A photo of any crash screen.
