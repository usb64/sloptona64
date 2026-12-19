# Console checklist

## This batch (built from `dev`, December 17, sixth session): two ROMs

| ROM | What |
|---|---|
| `sloptona64-bench-usa.z64` | The benchmark: boots straight into it, about eight minutes, ends on one table |
| `sloptona64-usa.z64` | The game: now opens on a settings screen (WEATHER: normal, night, snow, rain) |

## 1. Benchmark: one photo
- [ ] **New (18 December, third photo's answer): `car lod`, `far 120` and `no HUD` lines** under `race` and `rain`
      (the `rain oldfog` and `rain nofog` lines are gone: answered). Each is the race with one thing changed: the
      opponents drawn a level lower from twice the distance, the scenery's small faces left out nearer (from 120 units in
      place of 200), and no HUD. Their `fr` against `race`'s says what each would buy towards 30 fps.
- [ ] **New (18 December, later): three `rain` lines** under `race`: rain as the game draws it now (its fog only in a
      band about the horizon), `rain oldfog` (the fog as before) and `rain nofog`. Their `fr` against each other says
      what the change saved and what fog still costs.
- [ ] **New (18 December): a `tri list` row** under `base` and `no objs`: the cars and props drawn the old way, one
      RSP command a triangle. The game now draws them as triangle strips (plan row 57); `tri list` frames above
      `base` mean the strips are faster.
- [ ] **One photo of the final table.** New since the last one: the race music is VADPCM and the frequent effects
      play from RAM (the `race` and `sound` lines should drop), a `ULC music` line (the old codec, to compare) and a
      `night` line (the race with headlights and the music's echo), and `snow` and `rain` lines. The `half scr` row is now
      `no submit` (the cars prepared but not drawn: it splits their cost).

- [ ] New on the table's last line: `sim exact X near Y; full tex fr Z`: the simulation's time a tick with every
      car stepped every tick, and with nearer cars taking turns (plan row 46), against the `race` line's `sim`; and the
      race's frame with the scenery's textures at full size (the game now halves them), against the `race` line's `fr`.

## 2. In the game (`sloptona64-usa.z64`)
- [ ] **60 fps mode (new, 19 December).** SETTINGS, `60 FPS MODE ON`: each course with your car alone, the picture
      smaller in a black frame, a plain sky. With the L report open, its fps on each course; and the benchmark ROM's
      `60fps` line (its `fr` against 16.7 ms). Does anything else look broken, and is the normal game (mode off) as before?
- [ ] **Time trial (new, 18 December).** SETTINGS, `TIME TRIAL ON`: each course with your car alone. With the L report open,
      the fps on each course, against a normal race at the same spots. Say if anything looks or sounds wrong (the
      start, the finish, the results).
- [ ] **Expert (fixed, 18 December).** The course and your car should no longer vanish, and the L report's
      `skipped` should stay 0. `block` is now the true largest free piece (it always read 4096 before). Say if it
      still crashes, with a photo of the crash screen if one shows.
- [ ] **Rain's fog (changed).** It should look as before: the distance fading into grey. Say if a tall building, hill or
      tree shows a line where the fog stops, or the sky looks different.
- [ ] **Music in busy stretches (new, 18 December).** Where it used to break up (many cars, complex scenery), does it
      still? With the L report open, the sound line's `gap` is the longest wait between refills: under about 160 ms the
      music cannot run dry. A photo of the report at the worst spot says where it stands.
- [ ] **Beginner's start (new).** During the rolling start the camera circles your car once, rising and drawing
      back mid-turn, then settles behind it as the race starts. Does the car stay in view, and is the handover smooth?
- [ ] **Native maths (new, plan row 53).** Race a lap or two: the cars should drive, crash and spin as before (the
  maths is now the console's own, not the arcade's tables). Say if anything handles differently.
- [ ] **Moving scenery only near (new, plan row 51).** Advanced: the flags, banners and boards far down the track
  are left out and appear as you close in (about 120 units). Say if one pops in where you'd notice it.
- [ ] **Floodlights (new).** Night on Beginner: the two light towers by the grandstand glow, and the track and grass in
      front of the stands are lit. Too bright, too dim, or in the wrong place?
- [ ] **Beginner's start camera (back to the first version, 18 December).** The camera circles your car once,
      rising and drawing back mid-turn, then settles behind it as the race starts.
- [ ] **Scenery textures back to full size (18 December).** Halving them gained nothing on the console (plan row 47),
      so the road, walls, rock and trees are sharp again.
- [ ] **Cars drawn as triangle strips (new, plan row 57).** The cars, props and moving scenery should look exactly as
      before. Say if any face is missing, a hole shows, or a part flickers.
- [ ] **Two crashes fixed.** A sound effect could stop the game early in a race ("cannot play stereo waveform"), and a
      long race could run out of memory ("Out of memory" in rdpq). If you saw either, it should be gone.
- [ ] **Settings screen.** At power-on: SETTINGS, WEATHER NORMAL (blinking), PUSH START. Left and right (or A)
      step through NORMAL, NIGHT, SNOW, RAIN; START goes on to the attract. The choice is saved over a power cycle.
- [ ] **Snow.** The grass, trees and ground white, the road and walls frosted, a grey sky the windows reflect, flakes
      falling past the camera. Too much white, too little, or flakes too sparse or too thick?
- [ ] **Rain.** Darker wet scenery, a grey sky, rain streaks, and fog in the distance (far scenery and cars fade into
      the sky), and the sound of rain under the music. Is the fog too strong or too weak, the rain too loud or too quiet?
- [ ] Frame rate in snow and rain against normal.
- [ ] **Night race.** Darker scenery and cars with a blue tint, a dark sky with no clouds and a moon (on Beginner,
      ahead and left at the start). Each car's headlights light the road ahead of it.
- [ ] **Echo.** At night the race music has a quiet echo, leaning right. Too strong, too weak, or fine?
- [ ] **Sound.** Any crackle, missing or cut-off skids, scrapes or bumps (these now play from RAM)?
- [ ] Your impression of the frame rate at night against day.

## 2b. From the last batch, not yet answered
- [x] **Start smoke: works (the user, 17 December).** On Advanced and Expert, hold the accelerator through the countdown: at GO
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
