# sloptona64

Daytona USA (Sega Model 2, 1993) on the Nintendo 64, for real hardware.

**Status: early foundation. Not playable yet.** What exists today:

- the build, and a self-test ROM that runs the game's verified gameplay code
  on the N64's CPU;
- the floating-point layer that makes that code produce arcade-identical
  results on the VR4300;
- the audio pipeline: the arcade's music and effects rendered from your ROM
  set through the recompiled sound program and MAME's MultiPCM, loops found
  and seamed, coded for the cartridge (ULC for music: 32 minutes in 28 MB),
  with decode costs measured on the console ([docs/audio.md](docs/audio.md));
  building from a ROM set: [docs/building.md](docs/building.md).

The renderer, the music renderer and the game loop are next (see
[Roadmap](#roadmap)).

No game data is in this repository, and none ever will be. You need your own
MAME ROM set (`daytona93`), from which the build tools will convert
everything at build time.

## Approach

This port builds on [alphanu1/daytona-arcade-recomp](https://github.com/alphanu1/daytona-arcade-recomp)
(a git submodule, pinned), specifically its `platform/dreamcast-native` port:

- **Gameplay** (car physics, 39 opponents, collisions, race rules, front end)
  is upstream's C rewrite, which is checked tick for tick against the
  recompiled arcade program. It is compiled unmodified for the N64, with the
  same strict float flags upstream uses (`-fno-fast-math -ffp-contract=off`;
  libdragon's default is `-ffast-math`).
- **Rendering** will be new: [tiny3d](https://github.com/HailToDodongo/tiny3d)
  on [libdragon](https://github.com/DragonMinded/libdragon) (preview branch),
  with the Dreamcast port's PVR-specific renderer replaced. Assets are
  converted from your ROM set to N64 formats (big-endian, textures that fit
  the 4 KB TMEM).
- **Audio** aims to be as close to the arcade as the hardware allows: the
  music rendered offline from the sound board's MultiPCM register logs by an
  accurate MultiPCM emulation (the chip's own output, rather than a
  re-sequencing), and the effects, engine and announcer played live by a
  MultiPCM voice engine on libdragon's mixer, driven by the same sound
  commands the arcade's 68000 receives.

Running the recompiled arcade program itself (upstream's `platform/dreamcast`
route) is not viable on a 93.75 MHz CPU with 4–8 MB of RAM.

## Arcade-exact floating point on the VR4300

The VR4300's FPU differs from IEEE/x86 only on special values, but there it
differs badly: a denormal operand, or a NaN that MIPS considers quiet, raises
an exception that **cannot be masked**, so the console would stop where the
arcade carries on (the drive model reads NaN words in live play). Invalid
operations and float-to-int overflow give different bits than x86 too.

`src/platform/fpu_ieee.c` sets the FPU so that exactly those cases trap, then
computes the trapping instruction with Berkeley SoftFloat 3e (8086-SSE
specialisation, the commit upstream pins) and resumes, including instructions
in branch delay slots. Normal arithmetic runs at full hardware speed. The
self-test compares 8,324 special-value results against x86-64 bit for bit.

## Building

Needs the libdragon toolchain and the libdragon **preview** branch (built at
`39d0d60`), tiny3d built in `extern/tiny3d`, and `N64_INST` set:

```bash
git clone --recursive https://github.com/usb64/sloptona64
```

```bash
make -C sloptona64/extern/tiny3d
```

```bash
make -C sloptona64
```

That builds `sloptona64-selftest.z64` and `sloptona64-audiotest.z64` (both
ROM-free). `make check` also runs them in ares (see
[docs/testing.md](docs/testing.md)). The audio test needs a host C++
compiler for `tools/mpcm_check`, which generates its inputs.

## Self-test ROM

`sloptona64-selftest.z64` needs no ROM set. It runs on hardware and in ares
and prints to the screen and to the debug channels (IS-Viewer in emulators,
USB on SummerCart64 / EverDrive / 64drive). Latest run (ares, emulating NTSC
with the Expansion Pak):

| Test | Result |
| --- | --- |
| FPU layer: 8,324 special-value results vs x86-64 (incl. delay slots) | PASS, 0 differ |
| upstream `drive` (vehicle math) | PASS up to its pack-file round trip (no writable file system on N64) |
| upstream `path`, `visibility`, `steer_curve`, `wrong_way`, `slot_machine`, `contact_clear` | PASS |
| `round_i32`, `finite_bits` (sampled: 1,048,576 patterns each; the upstream versions walk all 2^32) | PASS, same counts as on x86 |
| upstream `contact`, `road` | FAIL at byte-hash checks: see below |

The two failures are not yet conclusive. Those checks hash the raw bytes of
structs, so a big-endian CPU gets a different hash even when every value is
identical. Making them meaningful needs an endian-neutral (little-endian
canonical) form of those structs; that is the next step for the self-test.

## Roadmap

1. Endian-neutral versions of upstream's byte-hash checks; big-endian pack
   conversion (`tools/packswap`), since every upstream pack loader refuses
   big-endian hosts by design.
2. The game loop on N64: upstream's per-tick sequence (`code/practice.c`)
   without the Dreamcast/enDjinn layer; controller input; checkpoint replay of
   upstream's scripted races, compared row for row on the console.
3. Audio: the engine layers' tables, loops for the five held effects, one
   make target for the whole pipeline, the in-game player.
4. Renderer: world, cars, sky, HUD, 2D screens on tiny3d.
5. Performance and memory work for real hardware (Expansion Pak expected).

## Repository

| Path | What |
| --- | --- |
| `src/platform/` | N64 platform layer (FPU layer, SoftFloat platform header) |
| `src/audio/` | MultiPCM engine (`mpcm.c`) and its libdragon mixer backend |
| `audiotest/` | the audio test ROM |
| `selftest/` | the self-test ROM |
| `tools/` | host tools: ares runner, FPU reference generator, object checks |
| `extern/` | submodules: daytona-arcade-recomp, tiny3d, SoftFloat |
| `docs/` | testing and hardware notes |

Licensing of the submodules is theirs; see each one. This repository's own
code: see LICENSE (to be added).
