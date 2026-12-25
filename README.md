<p align="center"><img src="docs/images/sloptona64.png" alt="Sloptona 64" width="640"></p>

# Sloptona 64

Daytona USA, Sega's arcade racer of 1993, on a real Nintendo 64: the arcade's three courses, up to 40 cars, its own handling and
opponents, its music and voices. An unofficial fan port, made with an Expansion Pak and a flash cartridge in mind. Its code was written
with AI ([below](#credits-and-licence)).

**There is no game in here.** You need your own copy of the arcade ROM set, and your own computer turns it into a Nintendo 64 ROM.
Do not share the ROM that comes out: it holds the game's data.

> **This is a pre-release, not the final version.** Expect some bugs and unfinished edges. If you find one, please report it on the
> [Issues page](https://github.com/usb64/sloptona64/issues): which version you built (Arcade or Arcade + Saturn), console or emulator, and
> what happened. A photo helps. Please don't attach ROMs or disc images.

| | | |
|---|---|---|
| ![Beginner](docs/images/beginner.png) | ![Advanced](docs/images/advanced.png) | ![Expert](docs/images/expert.png) |
| ![Night](docs/images/night.png) | ![Rain](docs/images/rain.png) | ![Autumn](docs/images/autumn.png) |
| ![Two players](docs/images/two-players.png) | ![Snow](docs/images/snow.png) | ![The boot menu](docs/images/menu.png) |

## Features

**The arcade game**
- All three courses: Beginner with 40 cars, Advanced with 20 and Expert with 30
- The arcade program's own handling, opponents and rules, by way of
  [daytona-arcade-recomp](https://github.com/alphanu1/daytona-arcade-recomp): the same lines, speeds and lap times
- Automatic and manual transmission, the four views, damage and pit stops
- The arcade's music, voices and sound effects
- The attract mode with its films, the victory lap, results, name entry and records
- The things beside the road: the slot machine, the flags, Expert's birds, horses and statue

**More ways to play**
- **Two players** on a split screen, against the field or **head to head**
- **Time Trial** with its own records
- **Spectator:** the computer drives, and you go from car to car
- **Free camera** around your car, at any time in a one-player race

**New looks and twists**
- **Night** with headlights and floodlights, **snow**, **rain** with a tornado now and then, and **autumn** at sunset
- **Superspeed:** every car up to four times as fast, where a touch sends them flying
- **Mirror Mode:** every course the other way round
- The Sega Saturn soundtrack, in the *Arcade + Saturn* version

**Made for the Nintendo 64**
- Five resolutions, from *Potato* to the arcade's own 496x384
- Rumble Pak support, in three strengths
- Every button can be changed, for each player, and the D-pad can steer
- Screen size and place, filtering, an FPS counter, separate settings for music, effects and engines
- Japanese or international signs and voices
- A sound test with every song and effect, and a benchmark of all three courses
- Settings and records are saved to the cartridge
- *Custom Content* off leaves only the arcade's game

## Get the ROM: the builder

No tools to install. The builder is one HTML file that makes the ROM in your browser, from your own files.

1. **Download `sloptona64-builder.html`** from the [newest release](https://github.com/usb64/sloptona64/releases/latest) and open it:
   a double click is enough. It works without the internet; nothing you give it leaves your computer.
2. **Choose a version.** *Arcade* has the arcade's soundtrack. *Arcade + Saturn* has the Sega Saturn version's music as well, to
   switch between in the options.
3. **Give it your files.** Both versions need MAME's `daytona93.zip` (Daytona USA Deluxe '93); with a split set, add `daytona.zip`.
   *Arcade + Saturn* also needs an image of the Saturn disc (USA or Europe): the `.cue` with its `.bin` files, or one `.iso` or `.bin`
   of the whole disc. A `.zip`, `.7z` or `.rar` of any of these works too, also one inside another, and the order does not matter. The
   builder checks everything and says what is wrong if something is.
4. **Press BUILD THE ROM** and keep the tab open. Your car drives down the road as the build goes on.
5. **Download the ROM** and copy it to your flash cartridge.

**Minimum computer: a dual-core processor and 4 GB of memory**, with a current Chrome, Edge or Firefox. A faster computer builds
faster; the builder looks at what yours has. *Low-memory mode* is there for 4 GB computers, *Mute* for the music, and *Simple Builder*
at the bottom of the page turns the show off. The ROM is the same every way, and the same as one built from source at the release's tag
(the game shows the commit it was built from). Only the disc image can make a difference: another edition or another dump of it gives a
Saturn soundtrack that starts some hundredths of a second earlier or later.

## Play it

- **On a console:** an N64 with an **Expansion Pak**, and a flash cartridge (EverDrive 64, SummerCart64). Records and settings are saved
  to the cartridge's EEPROM. A Rumble Pak works.
- **In an emulator:** [ares](https://ares-emu.net). Most others are not accurate enough.

| In a race | |
|---|---|
| Stick | steer |
| A | accelerate |
| B or Z | brake |
| D-pad up, down | gear up, down (manual) |
| C buttons | the arcade's four views |
| D-pad left or right | the arcade's START: back on the road when stuck; held with C left and another C button, the map's size |
| R | free camera |
| START | pause |
| Z + START, anywhere | back to the boot menu |

Every button can be changed in the options, for each player, and the D-pad can steer. Hold a C button between the transmission screen
and the start to race to Pounding Pavement.

## How fast it runs

On a console, over whole laps with all opponents (24 December 2026): 35 frames a second on Beginner, 41 on Advanced
and 40 on Expert, 24 to 29 in their slowest places. Night, rain and two players are slower. More speed is what is being worked on.

## Build it from source

[docs/building.md](docs/building.md) has every step: the toolchain, the ROM set, the conversion. In short, with the libdragon toolchain and
libdragon's **preview** branch at `39d0d60` in `N64_INST`:

```bash
git clone --recursive https://github.com/usb64/sloptona64
```

```bash
git -C sloptona64/extern/tiny3d apply "$PWD"/sloptona64/patches/tiny3d/*.patch
```

```bash
make -C sloptona64/extern/tiny3d
```

Then, once the ROM set is converted, `make game REGION=USA` makes `sloptona64.z64`, about 25 MB. `make game-saturn REGION=USA`, with the
disc image as well, makes `sloptona64-saturn.z64`, about 46 MB.

| Document | What is in it |
|---|---|
| [docs/building.md](docs/building.md) | building the game, step by step |
| [docs/hardware.md](docs/hardware.md) | running it on a console, the benchmark, the speed report |
| [docs/testing.md](docs/testing.md) | the test ROMs, and ares without a screen |
| [docs/audio.md](docs/audio.md) | how the music and the effects are made |
| [docs/performance-plan.md](docs/performance-plan.md) | every console measurement, what was tried, what comes next |

| Path | What is in it |
|---|---|
| `game/` | the race loop, screens, HUD, sound, saves |
| `src/` | the renderer, the sound engine, the floating-point layer |
| `tools/` | the converters, the tests' tools |
| `builder/` | the HTML builder |
| `patches/` | the changes made to upstream and to tiny3d |
| `extern/` | daytona-arcade-recomp, tiny3d and SoftFloat, as submodules |
| `racetest/`, `selftest/`, `audiotest/`, `soundtest/`, `musictest/` | test ROMs |

## Credits and licence

- **Daytona USA** was made by SEGA AM2. SEGA owns the game, its name, graphics, music and voices. Sloptona 64 is not made, endorsed or
  licensed by SEGA or Nintendo, and it is not for sale.
- **The game's code** is that of [daytona-arcade-recomp](https://github.com/alphanu1/daytona-arcade-recomp) by Ben Templeman and
  contributors, a C rewrite of the arcade's program, patched for the N64.
- **The Nintendo 64 port** (rendering, sound, screens, converters, builder) is by windowWizard.
- **AI use:** the port's code and documentation were written with AI (Claude Code, by Anthropic), directed by windowWizard and tested on a
  real console.
- It stands on [libdragon](https://github.com/DragonMinded/libdragon), [tiny3d](https://github.com/HailToDodongo/tiny3d),
  [MAME](https://www.mamedev.org)'s knowledge of the Model 2 board, and Berkeley SoftFloat.

This repository's own code is under the [BSD 3-Clause licence](LICENSE). The licences of everything it uses are in
[NOTICES.txt](NOTICES.txt).
