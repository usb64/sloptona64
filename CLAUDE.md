# sloptona64

A Nintendo 64 port of Daytona USA, built on libdragon preview `39d0d60` and
tiny3d (`extern/tiny3d`). The gameplay comes from upstream's dreamcast-native
code (`extern/daytona-arcade-recomp`). The user's rule (16 December 2026):
nothing in this project needs to be bit-exact, the race test included. A close
approximation of the arcade is enough: the race must look, sound and feel the
same (same lines and speeds, lap times within a small margin). The renderer, sound and screens are in `src/` and `game/`.

## Start here

- `docs/performance-plan.md`. §0 has the latest console measurements; §6 is
  the hand-off: where things stand, what is waiting on the user's console, what
  to do next, and how to set up a fresh machine (local or cloud).
- `docs/console-checklist.md`: what the user checks with the last ROMs sent.
- `docs/building.md` covers the full game build from the user's ROM set: MAME's `daytonas` (the user, 23 December 2026),
  no longer `daytona93`.
- `docs/testing.md` covers ares, headless.
- `docs/hardware.md` covers the console checks, the benchmark (§4) and the L
  report.

## Commands (with `N64_INST` set)

- tiny3d needs this repository's patch: after `git submodule update`, `git -C extern/tiny3d apply
  "$PWD"/patches/tiny3d/*.patch` and `make -C extern/tiny3d` (`building.md`, "tiny3d"). `render.c` stops the build
  without it. The submodule's changes stay uncommitted.
- `make`: the self-test and audio-test ROMs. No ROM data needed.
- `make check`: run those in ares (set `ARES` to the binary).
- `make game REGION=USA`: `sloptona64.z64`. Needs the ROM set and the steps in
  `building.md`. `GAMEFLAGS=-DGAME_BENCH` builds the benchmark; Make does not
  track `GAMEFLAGS`, so `touch game/*.c src/render/render.c` before switching.
- `make racetest`: replays a recorded arcade race. Its hash
  (`c88f6089c21ed8d8` since the Saturn revision, 23 December 2026; `8619a63dc931b76e` before) only flags that gameplay
  changed: when a change is meant, update the expected hash in the same commit
  and say so.

## Rules

- Never commit ROM data, anything converted from it, or built ROMs.
  `.gitignore` covers `build/`, `*.z64`, `roms/` and `assets/`.
- Work on `dev` (renamed by the user from `claude/n64-performance-optimization-7z4ozu`) and push it. Fast-forward
  `main`, the default branch, only when the user asks.
- The user builds and tests USA only (`REGION=USA`). 32 kHz audio stays. Built ROMs go in `out/daytonasaturn/` (ignored).
  Everything the build makes goes in `build/daytonasaturn/`; `build/romdata` holds the old '93 exports: leave them until
  the user says (23 December 2026).
- `STRICT_FP` (strict IEEE floating point) may be loosened anywhere a console
  measurement shows a gain. Keep the FPU trap layer, or something that does its
  job: without it the console stops on a NaN or denormal. Its results need not
  match x86 bit for bit.
- Test settings are runtime switches (`game/testopt.h`, set in a built ROM with
  `tools/test_opts.py`), not compile flags: the user's rule. See `testing.md`.
- Make performance changes on your own initiative (the user's rule, 16
  December 2026); they need not wait for console results. When a change needs
  real-console numbers, give the user a test ROM that ends on a results screen
  they can photograph and send: the benchmark build (`GAME_BENCH`,
  `docs/hardware.md` §4), with rows added for the change. Console numbers
  decide. Don't run benchmarks or timing comparisons in ares (the user, 17
  December 2026: they don't reflect real-world results); ares is for functional
  checks only (self-test, race-test hash, screenshots, crashes).
- The near AI tier (plan row 46, about +1 fps on the console) was deferred by
  the user on 18 December 2026: leave it off; offer it again only when they ask
  about speed.
- 2D drawing goes through `screen2d_mode`, `screen2d_blit` and `screen2d_darken` (`game/screen2d.h`), in 320x240
  coordinates: every screen but the settings runs at the chosen resolution, which nothing else may switch.
- Settings players see are rows of the boot settings screen
  (`game/game_settings.c`, saved in the EEPROM's last byte: weather bits 0-1,
  time trial bit 2, resolution bits 3-4, superspeed bits 5-6, menu music off bit 7: that byte is full; the byte at 2043, before the "SET" mark, holds
  0xA0 + the Saturn adverts, its other bits free). Modes such as the time trial change
  nothing in the normal game: their cuts apply in their race only.
