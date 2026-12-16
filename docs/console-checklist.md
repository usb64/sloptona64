# Wednesday console checklist

## Sound (December 16)

Two builds of the game, both with the crackle fix (the recordings were clipped flat
by the sound chip's model; now they keep their peaks):

| ROM | Sound |
|---|---|
| `sloptona64-usa.z64` | 32 kHz, music at higher quality. In ares about 13% slower than 22 kHz |
| `sloptona64-usa-22khz.z64` | 22,050 Hz as before, same quality setting |

- [ ] Does the crackle go in both? Which sounds good enough?
- [ ] Z+START: the sound line now reads `sound N (dry D)`. D counts the times the
      audio ran out (each one a click). A photo after a race, with D.
- [ ] The fps difference between the two, if you can see it.

Earlier ROMs (benchmark and profile, from `43d06dd`): done on December 16.

## 1. Benchmark (most important)
- [ ] Run `sloptona64-bench-usa.z64` and leave it until the table appears.
- [ ] **One photo of the final table.** It recalibrates my ares estimate, and its
      "one tex" row tells me whether grouping textures is worth doing.

## 2. Profile
- [ ] `sloptona64-profile-usa.z64`, **Beginner**: drive normally until the profile
      screen comes up (about 40 s). **Photo.**
- [ ] The same on **Advanced**. **Photo.**

## 3. Speed in the game (`sloptona64-usa.z64`)
Z+START shows the report; Z+START again hides it.
- [ ] Beginner: report photos at the start line and mid-lap.
- [ ] Advanced: the same two photos.
- [ ] Expert: the same two photos.
- [ ] Your impression of a full race: does it feel like a steady 25–30 fps?
      Where does it drop (a timestamp or the spot on the course)?
- [ ] Note the "ticks dropped" line at the end of a race, if you can.

## 4. Things that changed: do they look and sound right?
- [ ] **Sound.** Music, engine and effects: anything dull, crackly,
      or lagging? (A slight loss of the very top treble is expected.)
- [ ] **Near opponents' cars** now use the intro models: do they look right
      close up? Any popping as cars change detail with distance?
- [ ] **Far opponents.** Do cars far ahead or behind ever move oddly (sliding,
      jumping) when you catch up to them?
- [ ] **Moving scenery (new).** Advanced and Expert: flags, banners and other
      animated objects now move. Do they look right? This costs frame rate in
      ares (Advanced about 4 fps on average): Z+START photos where they're on
      screen, e.g. the Advanced start line.
- [ ] **Tunnel reflections (new).** Advanced: car windows go dark in the tunnel.
- [ ] **Glass (new).** Beginner: the slot machine's glass is see-through over
      the reels.
- [ ] **Back-to-back races.** Run 3 or more races in a row without resetting,
      through the results screen each time. Any crash or missing art?

## 5. Earlier fixes still waiting for a console look
- [x] Seams in the road (confirmed 16 December)
- [x] Beginner: stand windows (lights over the audience) (confirmed 16 December)
- [x] Flickering signs and roadside objects (confirmed 16 December)
- [x] Advanced: tunnel and road lighting (confirmed 16 December)
- [ ] Engine rumble (sound)
- [ ] Mirror sky reflections
- [x] Rumble Pak in controller 1 (crashes, wall hits, skids) (confirmed 16 December)
- [x] START pauses mid-race, START resumes (confirmed 16 December)
- [x] Car-select and "start your engines" backgrounds fill the screen (no border) (confirmed 16 December)
- [x] Start signal and GO on Advanced and Expert (confirmed 16 December)
- [x] Cars no longer sink into the road (confirmed 16 December)
- [x] Beginner: take a pit stop. Is the crew there? (16 December: mostly; one worker's legs are missing, then the worker disappears)

## 6. Still open
- [ ] **Expert: broken buildings.** A photo of the spot, or a timestamp in a
      video, so I can match it against the arcade.

## Also useful
- Console region (NTSC or PAL) and cartridge model.
- A photo of any crash screen.
