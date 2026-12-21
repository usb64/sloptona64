# Console checklist

## This batch (built from `dev`, 21 December): two ROMs

They replace the 19 December pair, which had no answers yet: everything asked about those is still below.

| ROM | Built at | What |
|---|---|---|
| `sloptona64-bench-usa.z64` | `92360ca` | The benchmark: boots straight into it, about ten minutes, ends on one table (27 lines) |
| `sloptona64-usa.z64` | `92360ca` | The game: a settings screen at power-on (WEATHER, TIME TRIAL, 60 FPS MODE) |

## 1. Benchmark: one photo
- [ ] **One photo of the final table.** The race lines read `fr` (frame ms), `r` (the RDP busy, ms a frame),
      `w` (the CPU waiting on the RDP), `o` (objects), `s` (sound), `d` (ticks dropped).
- [ ] **The speed work of 21 December (plan rows 67 to 74).** `race` was 58.6 ms (17 fps) on the last photo. Three
      lines undo one part each: `rdpq cmds` (the graphics chips no longer take turns), `no queue` (the CPU no longer
      waits for the RSP) and `old loop` (that, and the race simulated while the RDP draws). `night` against `race` is
      the echo's cost, now cheaper; `no HUD` what the HUD still costs; `car 1tex` the most that fewer car textures could
      save (the picture is wrong on purpose).
- [ ] **The 60 fps mode, split (new, 19 December; plan row 63).** `60fps` is the mode as built (40.0 ms on the last
      photo). Four more lines, the mode with one more cut each: `60 noHUD` (no HUD), `60 s.6` (the picture at 60%
      in place of 80%), `60 noZ` (no z-buffer) and `60 notex` (no textures). The last two are measures only (the
      picture is wrong on purpose). Their `fr` and `r` against `60fps`'s say which cut the mode takes next.
- [ ] **`far 120` and `no HUD` (fixed).** Their race starts failed on the last photo (zeros); each stage now starts
      with the heap cleared. A line reading `start failed` means it happened again.

## 2. In the game (`sloptona64-usa.z64`)
- [ ] **Frame rate (new, 21 December).** With the L report open, the fps on each course against what you remember: the
      race, a busy pack, and Expert's bridge and buildings.
- [ ] **The picture should look exactly as before (new, 21 December).** The way every texture and render mode reaches the
      graphics chip changed, and the HUD's too. Say if anything flashes, has the wrong texture or colours, or is missing:
      cars, glass, road markings, HUD digits, the map, night, rain.
- [ ] **New scenery coming into view (new, 21 December).** It is now read from the cartridge ahead of time. Are the hitches
      gone on Expert and Advanced, and in the free camera?
- [ ] **Expert's results (fixed, 21 December).** The course now shows behind them.
- [ ] **Night's echo again (21 December).** It is computed a much cheaper way: as loud as before, a little duller. Is it
      still right, and does night run closer to day now?
- [ ] **Cones you can knock over (new, 20 December).** Drive into the traffic cones and props (Beginner's cones,
      Advanced's and Expert's props): they fly and tumble, with their sound, then lie where they land. Do they stand on the
      ground before you hit them, and does anything look wrong?
- [ ] **The attract runs live (new, 19 December).** Leave the game on the attract (no START): each course's
      cinematic, the ranking and the V.R. demo should look as before, now computed instead of played back (the ROM
      is 9 MB smaller). Let it loop a few times (Beginner, Advanced, Expert, again), then press START and race: no
      crash, no missing cars or scenery? With the L report open in the race, its numbers as before.
- [ ] **Z+START restarts (new, 19 December).** Hold Z and press START anywhere (a race, the pause, results, menus,
      the attract): the game goes back to the settings screen. Try it a few times in a row, then race: no crash, no
      missing sound or scenery?
- [ ] **The report is on L now (19 December)**, no longer Z+START. With the free camera on, L stays its zoom.
- [ ] **Pit stop wheels (new, 19 December).** In a pit stop the crew takes each wheel off (it disappears from the car)
      and puts the new one on. Does it look right?
- [ ] **Free camera (faster, 19 December).** It rebuilt the cars' strips over and over; that is fixed. Is it smoother?
- [ ] **Night's music in an echoing room (new, 20 December).** In a night race the music now sounds as if played in a
      large room (a reverb, in place of the single echo). Too much, too little, or fine? And the benchmark's `night` line:
      its `fr` against `race`. **The engine 3 dB quieter (18 December):** right now?
- [ ] **Window reflections (19 December).** Driving straight, they should run down the windows (they ran sideways),
      in races and in the attract's cars (which now reflect too).
- [ ] **Time trial: no "/40" (18 December)** next to your place on the HUD.
- [ ] **No engine over the results and GAME OVER (18 December).**
- [ ] **Snow's Santa voices are gone (18 December):** snow has the normal announcer.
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
