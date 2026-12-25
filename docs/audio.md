# Audio

Goal: sound as close to the arcade as the N64 allows, without costing the
game its frame rate.

The arcade's sound board (the Model 1 sound board, also in Model 2 Daytona)
runs a 68000 program that receives command bytes from the game and plays
samples on two MultiPCM chips (28 voices each, 8- and 12-bit samples, an
envelope generator and two LFOs per voice). Daytona uses no FM.

## The approach: the arcade's own output, recorded

Everything is rendered offline, at build time, from your ROM set, by
`tools/render_audio`: upstream's `SoundBoard`, which runs the sound program
**recompiled from your ROM** (the arcade's 68000 code) on **MAME's MultiPCM
emulation** at the board's clock (10 MHz / 224 = 44,642.86 Hz). What it
records is what the arcade board outputs. It needs no external download (the
Dreamcast port takes its music from vgmrips' logs, about 8 cents flat).

- **Music**: every piece the game can start (`ae 10 xx`, upstream's
  `include/audio/music_map.h`): 45 recordings, 32.4 minutes. The four race
  pieces loop. They repeat musically but not sample for sample (the driver's
  868 Hz tick does not divide the sample rate; the LFOs run free), so
  `tools/music_loops.py` finds the loop in the spectrum (96.2 to 98.3%
  spectral match) and blends the last 50 ms of the loop into what precedes
  its start, so the repeat has no click:

  | Piece | Intro | Loop |
  | --- | --- | --- |
  | t03 The King of Speed | 40.6 s | 253.3 s |
  | t04 Let's Go Away | 9.2 s | 201.8 s |
  | t05 Sky High | 26.7 s | 222.7 s |
  | t06 Pounding Pavement | 14.2 s | 213.6 s |

  Until 24 December the last two were 445.4 and 427.2 s: the same music twice. Their loops fall half way between two of the
  search's frames, so only the second repeat matched; it now looks in half frames too (6.8 MB less ROM).

  The two sides are mixed to one and raised 3 dB (Known differences, below); nothing else is changed.

- **The race songs' own repeats are stored once** (24 December, `tools/music_repeats.py`, in `make game`): the arcade's
  sequencer plays some passages twice inside the loop, the same music with the LFOs elsewhere. They are found in the
  spectrum, and one counts only where, second by second, it is as much like the earlier one (within 0.02) as the song is
  like itself its next time round, and as loud (0.5 dB). `tNN.jmp` holds where the player jumps; each join is 50 ms of
  crossfade between two copies of the same music, stored in the file, so a jump is only another place to read from.

  | Piece | Played a round | Stored | Jumps |
  | --- | --- | --- | --- |
  | t03 The King of Speed | 293.9 s | 144.3 s, 2.3 MB | 20 |
  | t04 Let's Go Away | 211.1 s | 112.2 s, 1.8 MB | 12 |
  | t05 Sky High | 249.3 s | 113.4 s, 1.8 MB | 28 |
  | t06 Pounding Pavement | 227.9 s | 155.6 s, 2.5 MB | 16 |

  In `game/sound.c` it is a layer over the piece's own reader (`cut_read`), in `game/room_reverb.c` the same jumps for
  night's echo. Checked in ares, all four a whole round and past the loop, through every jump: what the mixer plays is the
  song as cut on the PC, to the sample. 7.4 MB less ROM; nothing more to do in a frame.
- **Everything is mono** (the author, 24 December): music, effects, voices, engines, night's echo; the Saturn's music too. A
  sound the arcade plays on the left and again on the right is one recording for both commands (the fifth field of
  `index.txt`), as loud as the two sides together; the crowd in stereo is its two sides, played together. Nothing comes
  from the left or the right any more; each sound takes one mixer channel where it took two.
- **Effects and announcer**: every command the game sends (upstream's
  `recipes/sfx-banks.txt`): the countdown, crowd, slot machine and the race
  cues (`ae 20/21 xx`), the percussion kit's 45 notes (`9e xx`) and the
  announcer's phrases, both countries': 177 commands, 165 recordings, all mono (above). None loops: the crowd
  and the four kit notes that the arcade's chip loops are played once, as long as they were recorded.

- **The race's music is the course's own; any C button pressed or held between the transmission screen and the
  race's start makes it Pounding Pavement** on any course
  (the author, 22 December; the arcade picks among its four by the view buttons held at 30c0, upstream's
  `include/audio/music_select.h`). The finish's and the podium's pieces follow the choice.
- **The settings screen plays one of four "hidden" short versions, once, another one each time** (the author, 23 December):
  The King of Speed (`ae102c`, t44), Pounding Pavement (`ae102d`, t42), Let's Go Away (`ae102e`, t41) and Sky High
  (`ae102f`, t43), which the arcade's program holds but never plays. Chosen at random, never the one of the time before
  (the soft reset, Z+START, remembers it; a power cycle does not). Rendered from the ROM set like all the music, in the
  race pieces' format (VADPCM, 32 kHz mono), with a one-second fade at the end (`SETTINGS_TRACKS`); then silence. The
  row MUSIC turns it off: NOT IN MENU there only, OFF everywhere (effects and voices stay).
- **The transmission screen's music plays on while the course loads** (the author, 23 December): nothing stopped it, the
  output ran dry. The loads now refill the sound's buffers every few pieces (`render_idle`; the longest wait seen is
  75 ms, the buffers hold 160), until the race's own music starts.
- **Engine volume** (the row ENGINE VOL, `sound_engine_volume`): NORMAL, LOW (0.4 of it) and OFF, for every engine sound,
  yours and the other cars'. Since 24 December for every other car noise too: the tyres, squeals and crashes
  (`car_notes`). OFF does not mix the engines at all.
- **Sound effects off** (the row SOUND EFFECTS, `sound_effects_enable`): effects, voices, engines, rain and the tornado silent, the music
  goes on.
- **Rain and its tornado** are noise made at build time by `tools/rain_sound.py`, nothing of the arcade's: two short loops held in
  memory, each on a channel of its own. The tornado's (a roar and a howl, 11,025 Hz) is loaded when it first comes within hearing
  and grows with nearness (`sound_tornado`).
- **Alone on the course** (time trial) the announcer's calls about other cars are left out; head to head only those about a pack are.
- **The sound test** (OPTIONS MENU, `game/sound_test.c`) plays every piece in the ROM's `index.txt`, then the live engine, the
  rain and the pause's drums, at full volume whatever the settings say. `tools/sound_names.py` gives the index the names
  of the arcade's own sound test, read from its program at build time.
- **Two of the race's voices follow the LANGUAGE row** (`nm_race_intent_special`); both countries' are in the ROM.
- **The Saturn's soundtrack** (24 December; the row SOUNDTRACK, `sound_saturn`, in `sloptona64-saturn.z64`): 18 of the disc's
  21 tracks, each under the number of the arcade's piece it stands for (`tools/saturn_assets.py` TRACKS, matched by their
  notes): the attract, the select, the four race songs, the finishes, GAME OVER, the victory lane. What the disc lacks (the
  name entry's pieces, the options menu's short ones) stays the arcade's. Same format as the arcade's: 32 kHz mono, race
  songs VADPCM, the rest ULC 85; as loud as their counterparts by a plain change of volume (-3 to +4 dB), nothing limited.
  The songs are performances: no part repeats to the sample, so none was cut; each plays to its end and starts again.
  Left out (the author's choice, also since there is room): Let's Go Away, Sky High and Pounding Pavement without the voice.
- **The pause plays a drum loop** (`sound_pause`): the mixer stands still with the race's sound in it, and the output's
  buffers are filled from `pause.raw` (112 KB, one bar) instead; the race's sound goes on from the same sample. The loop
  is one of the MultiPCM's own samples (`pcm1.bin`, bank 2, sample 103: 8-bit, 24,750 Hz), resampled as a loop by
  `tools/pause_loop.py` in `make game`; until 23 December it was the author's MP3 of the same sample.
- **Splitting the race pieces into repeated chunks would not pay** (the author's question, 22 December): compared in two-second
  windows, 20 to 38% of The King of Speed, Sky High and Pounding Pavement sound nearly the same as an earlier place
  (7% of Let's Go Away), but 5% or less is close to identical, as the melody, the voices and the free-running LFOs differ
  over the repeated drums. At most about 6 MB of 23, each join a possible click and a seek. Compared again by their notes (24
  December): one long passage in each still repeats (62 to 88 s, about 5 MB in all), followed each time by other music, so
  playing it once more means a jump within the piece. The 41 short pieces, 4.8 MB together, have next to nothing to cut.
  **Done after all the same day**, with the search in half beats and each join a stored blend: above, twice what this
  guessed.
- **Night: the music in a giant cave** (`game/room_reverb.c`; a room from 20 December, a cave since the 22nd, both the
  author's wish). The mixer decodes VADPCM on the RSP straight into its mix, so the CPU decodes the race piece a second
  time (libdragon's WAV64 VADPCM with its Huffman layer, the predictor run a sample at a time), in step with the mixer's
  playback from sample 0, jumping and looping at the same skip points. Brought down to 8 kHz it goes into a line of echoes
  (after 216 ms and 424, each round half as loud and duller), heard as they are; the line, 56 ms
  late, feeds the tail: four damped feedback combs of 65 to 93 ms and two
  all-passes. The result fills a 256 ms ring in memory, which one looping mixer channel plays (mono since 24 December,
  as loud as the two sides were): the RSP
  reads it by itself, resamples and mixes it (`room_reverb_feed` fills it before each refill of the sound's
  buffers, `room_reverb_idle` ahead of that while the race waits for the RDP).
  The music itself plays at 0.7 meanwhile (`play_music`). Only the race pieces (VADPCM) get it; a ULC piece plays dry.
  Checked on the host: the decoder against libdragon's arithmetic (56 dB down, over 500 s and a loop); the cave's
  impulse response (10 dB down after 0.6 to 0.9 s, 40 after 2.8 to 3.0; the room's combs alone fell 60 in about 1), its
  level against the direct music about 8 dB over the room's, the mix of the two unclipped over three pieces' first 90 s
  but for one sample of the echo (both measured before it was mono). Its cost: the benchmark's `night` line.

- **Engine**: the ten engine layers (six rpm layers, the nearest opponent on
  each side, slip, skid) are looping samples whose pitch, level and pan the
  driver takes from tables in the sound program, indexed by the controller
  values the game sends every frame (be17 rpm, be19 slip, be37 skid, be34/be35
  the opponents). `tools/render_audio/engine_layers` (built by `make game`)
  finds each layer's sample with upstream's sound sequencer, cuts it from your
  PCM ROMs and turns the tables into Hz and left/right gains with MAME's
  MultiPCM curves: `engine.eng`, about 86 KB, held in RAM; the game makes one gain of the two (`sound.c`). Layers played above
  22,050 Hz are stored at a fraction of their rate (low-passed), as the
  mixer's cost grows with the rate (the race fell to 3 fps in ares with them
  as they were). `game/sound.c` plays them on ten channels after the music's one and the effects' eight, set once a
  frame; a layer at most 1/255 loud is stopped, not mixed. They play resident
  (`waveform_t.mem`): the RSP reads `engine.eng` from RAM itself. Streamed, each
  layer made the CPU step in at every mixing round, and the mixer's CPU side was
  26% of the race's CPU time in ares; resident, 9% (the same samples:
  `GAMEFLAGS=-DSOUND_ENGINE_CHECK` mixes each layer both ways and compares). Checked against the
  board (`render_audio ROM_CACHE DIR --engine RPM`, MAME's MultiPCM): the
  level within 1 dB at rpm 8 to 127, the spectrum the same below 4 kHz.

The game then plays recordings: one mixer channel each, no per-tick work.

## Codec and cost

Measured with `sloptona64-musictest.z64` in ares (one race piece, the mixer
at 44,100 Hz, the music stored at the chips' 44,643 Hz and resampled by the
RSP):

| Codec | Whole soundtrack | Time in the mixer |
| --- | --- | --- |
| VADPCM | 88 MB: does not fit | 7.9% |
| ULC (VBR quality 70, about 115 kbps) | 27.9 MB | 11.5% |
| Opus | 22 MB | 47.8% |

Music: **ULC quality 85** (`ULC_QUALITY`; 70 was used until December 2026: the same decoding time in ares,
25.0 against 25.2 fps on the scripted Beginner race, about twice the size: 19 against 10 MB at 32 kHz).
The music is mono (`--wav-mono`, the author's choice for speed: half the decoding;
21 to 10 MB). Effects: VADPCM, the cheapest to decode.

(The sizes in this section are from before 24 December. Now: the race pieces 8.4 MB, all the music 13.6, effects and voices
4.2, mono and shared as above; the ROM 26 MB.)

**Since 17 December the four race pieces (t03-t06; since the 23rd the settings' t41-t43 too) are
VADPCM**, the rest of the music ULC (plan row 41). On the console the race
spent 11.0 ms a frame on the music (benchmark, ULC): ULC unpacks its bitstream
on the CPU and runs its transform as a high-priority RSP job the CPU waits
for, where the mixer decodes VADPCM itself. The race pieces grow from 14.6 to
23.1 MB (the ROM to 59.9 MB; the author's flash cart takes 64 MB; all the music
as VADPCM, about 35 MB, would not fit). (The benchmark's ULC copy of t03, `u03.wav64`,
was dropped on 24 December: its question was answered, and the Saturn version needed the 0.6 MB.)

The race's eleven most frequent kit notes (the arcade's sound log of the
scripted Beginner race: tyre skids, scrapes, bumps; ten recordings, about 155 KB) are loaded
resident at start-up (`WAV64_STREAMING_NONE`: VADPCM stays compressed in RAM
and the mixer decodes it in place, each channel with its own decoder state):
playing them streams nothing from the cartridge. The console's race spent 8.7
ms a frame on the effects, streamed.

## Why not emulate the chips live

`src/audio/mpcm.c` is a MultiPCM at control rate (MAME's tables and envelope
arithmetic, the samples played by the RSP mixer). It matches MAME's
sample-accurate emulation closely (34 to 56 dB signal-to-error on synthetic
cases, `tools/mpcm_check`; per 20 ms window within 1.5 dB on the console,
`sloptona64-audiotest.z64`). But the arcade's driver writes the chips' registers
at 868 Hz, and following that live means a mixer round per register update:
16 voices took 73 to 87% of real time in ares. Longer control blocks are
cheaper but put writes up to a block late (2 to 9 dB level errors per window
at 128 to 1024 samples). Recording the arcade's output is both more faithful
and far cheaper, so the game does that; the engine stays as a measured
alternative.

## Known differences

- Mono: the arcade's board pans its voices, the port does not (the author's choice, above).
- Effects are recorded one at a time, from the boot state. In the arcade they
  share the 56 voices with the music and can steal voices from it (cutting a
  music note); here the music is untouched.
- The race pieces' repeat is a 50 ms crossfade, not the arcade's exact second
  pass (which differs from the first only in phase).
- The recordings are resampled from 44,643 Hz to the 32 kHz output rate at
  build time (audioconv64's `--wav-resample`: the mixer does not resample each
  frame). 22,050 Hz was
  tried for speed (scripted Beginner race in ares: 25.2 to 28.8 fps) and the
  author heard it as dull and crackly on the console; the crackle was the clamp
  below. 32 kHz stays (the author); a build at another rate (`SOUND_RATE`) would need `tools/music_repeats.py`
  changed too, which works at 32 kHz only.
  The engine's fast layers keep their 22,050 Hz cut-off
  (tools/render_audio/engine_layers.cpp).
- **No 16-bit clamp on the MultiPCM's output.** Upstream's MultiPCM (MAME's)
  clips each chip's voice sum to 16 bits before the board's 0.5 mix. The race
  music hit that ceiling on up to 0.15% of its samples (about 34 flat-topped
  runs a second in t05) and the announcer's calls on up to 15%: heard as
  crackle. `tools/render_audio` links a copy without the clamp
  (`multipcm_unclamped.cpp`, made by sed from upstream's) and writes 12 dB
  down; the renders are otherwise sample-identical. The music then peaks up to
  +1.8 dB and the loudest calls +7.9 dB over the board's full scale.
  `tools/soundtest_assets.py` raises everything 3 dB (was 6, with a hard clip)
  and bends the rare peaks under full scale with a soft knee above 80%; the
  calls that would still go over come down to fit. The engine is 6 dB down in
  `game/sound.c`: 3 to keep the balance, 3 more at the author's request.
