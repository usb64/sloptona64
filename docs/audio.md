# Audio

Goal: sound as close to the arcade as the N64 allows.

The arcade's sound board (Sega Model 1 sound board, also in Model 2 Daytona)
runs a 68000 program that receives command bytes from the game and plays
samples on two MultiPCM chips (28 voices each, 8- and 12-bit samples, an
envelope generator and two LFOs per voice). Daytona's music uses no FM.

## Two paths

**Music: rendered offline, from your ROM set.** Each music piece is rendered
at build time through upstream's `SoundBoard`: the sound program
*recompiled* from your ROM set (`tools/m2sndrecomp` upstream), driving MAME's
MultiPCM emulation at the board's clock (10 MHz / 224 = 44,642.86 Hz). That
is the arcade's own program on the reference chip emulation, so the stream
is the arcade's output. The game plays it from the cartridge as one stereo
stream (libdragon `wav64`; codec still to choose, see below). Which command
starts which piece is upstream's `include/audio/music_map.h`, already proven
against the sound program.

This needs no external music download (the Dreamcast port converts vgmrips'
logs, whose clock leaves its music about 8 cents flat) and inherits none of
its re-sequencing.

*Status: designed; the renderer is not written yet. It needs your ROM set to
run (the sound program is recompiled from it), so it cannot be tested here.*

Loops: a race piece is rendered as intro + two passes of its loop, and the
stream loops on the second pass. The second pass begins with the release
tails of the first, exactly as the arcade's repeat does, so the loop point
is seamless; the cost is one extra loop length of cartridge space.

**Effects, engine, announcer: live, on the RSP.** These depend on gameplay
(engine pitch follows rpm, the announcer's calls, crashes), so they are
played live by a MultiPCM engine:

- `src/audio/mpcm.c`: the chip's register interface and state, with MAME's
  integer tables (pitch steps, envelope rates, pan/level, LFOs). Every
  control block (64 chip samples, 1.4 ms; 8 during attacks) it advances each
  voice's envelope exactly as MAME's per-sample update would (the linear
  phases in closed form, the attack sample by sample), plus TL interpolation
  and the LFOs, and hands the mixer where the block ends.
- `src/audio/mpcm_mixer.c`: each sounding voice gets a libdragon mixer
  channel. The RSP resamples the sample data (Catmull-Rom), streamed by DMA
  from the cartridge (8-bit as is; 12-bit unpacked by the CPU), with an
  exponential gain ramp (envelope x tremolo), linear left/right ramps
  (level x pan) and a frequency ramp (vibrato). Pitch, pan and immediate
  level changes apply at once, as on the chip.
- The command bytes will come from upstream's `NativeSoundSequencer` (the
  sound program's logic, native, checked note for note against the board),
  turned into register writes. *Not connected yet.*

## Measured accuracy (no game data)

`tools/mpcm_check` compares the engine with MAME's sample-accurate MultiPCM
(upstream's `src/runtime/multipcm.cpp`) on synthetic sample ROMs: 8- and
12-bit, looped and one-shot, with varied envelopes and LFOs. Signal-to-error
against MAME, with MAME's own interpolation (the engine's control-rate
approximation alone):

| Scenario | SNR |
| --- | --- |
| sine 8-bit, attack-decay-release | 45.0 dB |
| saw 12-bit, octave up, panned | 55.9 dB |
| noise one-shot, low level | 47.3 dB |
| vibrato and tremolo | 33.7 dB |
| TL interpolation down and up | 56.2 dB |
| engine-like pitch sweep, every block | 55.1 dB |
| retrigger a playing slot with a new sample | 47.8 dB |
| 16 voices on both chips, retriggers | 41.6 dB |

With the RSP's Catmull-Rom resampler instead of MAME's linear one the
numbers are lower where MAME's interpolation aliases (samples pitched up,
broadband noise): that is the resampler's character, not level or timing.

`sloptona64-audiotest.z64` runs the same scenarios on the console through
the real mixer, twice (samples resident in RDRAM, then streamed from the
cartridge), and compares loudness per 20 ms window with MAME's. Latest run
in ares (44,095 Hz output):

| Scenario | streamed: worst window vs MAME | resident |
| --- | --- | --- |
| sine 8-bit | 0.15 dB | 0.17 dB |
| saw 12-bit, octave up | 0.08 dB | 0.32 dB |
| noise one-shot | 0.88 dB | 0.88 dB |
| vibrato and tremolo | 0.15 dB | 0.29 dB |
| TL interpolation | 1.06 dB | **2.80 dB** |
| pitch sweep | 0.26 dB | **4.29 dB** |
| retrigger | 1.75 dB | 1.62 dB |
| 16 voices | 1.75 dB | 2.13 dB |

Windows holding a key-on are judged separately (limit 3 dB): the console
applies a write at its next control block, so an attack can land up to
1.4 ms later than in the references. The retrigger and 16-voice rows are at
or just over the 1.5 dB limit outside those windows, still to look into.

**Open problems found by this test:**

- *Resident 12-bit samples with a loop* (TL interpolation, pitch sweep rows:
  the same long looped 12-bit sample) deviate up to 4.3 dB where streaming
  the same sample is within 1.1 dB. A bug in the resident path, not found yet.
- *Cost.* Wall time inside `mixer_poll` per second of audio (CPU plus waiting
  for the RSP), in ares: about 14% with one voice; with 16 voices 73%
  resident and 87% streamed, of which the engine's control updates are 24%.
  Far too much beside the game. To do: longer control blocks in the
  envelope's linear phases, no ramp calls when nothing changed, 32 kHz
  output, profiling the RSP mix itself, and measuring on hardware (ares'
  RSP timing is approximate).

## Known differences

- **Chip saturation.** MAME clamps each MultiPCM's sum to 16 bits before the
  board mixes the two chips. The N64 mixer saturates only its final output,
  so a moment loud enough to clip one MultiPCM in the arcade clips later (or
  not at all) here.
- **Interpolation.** Catmull-Rom on the RSP, where MAME's MultiPCM uses a
  one-sample-late linear interpolation (aliasing at upward pitch).
- **Voice stealing.** The music is a separate stream, so effects never take
  voices from it (in the arcade they share the 56 voices).

## Open choices

- Output rate: 44,100 Hz now (closest to the chips' 44,643). 32,000 Hz cuts
  the RSP's mixing cost by about a quarter; the measurements above suggest it
  will be needed.
- Music codec: VADPCM (decoded on the RSP, nearly free on the CPU, about
  3.6:1) or Opus (several times smaller, costs CPU and RSP). To be decided
  from the soundtrack's total length and the frame budget.
