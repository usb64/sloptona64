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
- `docs/building.md` covers the full game build from the user's ROM set.
- `docs/testing.md` covers ares, headless.
- `docs/hardware.md` covers the console checks, the benchmark (§4) and the L
  report.
- `builder/README.md` covers the HTML builder, which makes the same ROMs in a browser.

## Commands (with `N64_INST` set)

- tiny3d needs this repository's patches: after `git submodule update`, `git -C extern/tiny3d apply
  "$PWD"/patches/tiny3d/*.patch` and `make -C extern/tiny3d` (`building.md`, "tiny3d"). `render.c` stops the build
  without it. The submodule's changes stay uncommitted.
- `make`: the self-test and audio-test ROMs. No ROM data needed.
- `make check`: run those in ares (set `ARES` to the binary).
- `make game REGION=USA`: `sloptona64.z64`. Needs the ROM set and the steps in
  `building.md`. `GAMEFLAGS=-DGAME_BENCH` builds the benchmark; Make does not
  track `GAMEFLAGS`, so `touch game/*.c src/render/render.c` before switching.
- `make game-saturn REGION=USA`: `sloptona64-saturn.z64`, the second version (Rules). Needs the Saturn disc's image too.
- The game's code is compiled and placed by a profile (`PROFILE=use`, the default). After a large change to what a race runs,
  make it again: `docs/building.md`, "The profile".
- After changes to the race, the HUD or the menus: `sh tools/native/fuzz_race.sh` (random races on a PC, with memory checks) and the
  random players in ares (`tools/ares/monkey.patch`): `docs/testing.md`, "Random players". They found what scripted runs had not. Before a
  release `tools/ares/sweep.py` too: every pair of settings on every course. After changes to the scenery's converters: `tools/ares/attract_check.py`
  (the whole intro beside the arcade's own frames).
- `make racetest`, then `tools/run-ares.sh sloptona64-racetest.z64 --timeout 300 --until "RACETEST END"`: replays a recorded arcade race. Its hash
  (`8619a63dc931b76e` until gameplay first changes) only flags that gameplay
  changed: when a change is meant, update the expected hash in the same commit
  and say so.

## Rules

- Never commit ROM data, anything converted from it, or built ROMs.
  `.gitignore` covers `build/`, `*.z64`, `roms/` and `assets/`.
- Work on `dev` (renamed by the user from `claude/n64-performance-optimization-7z4ozu`) and push it. Fast-forward
  `main`, the default branch, only when the user asks.
- Commits name both contributors (the user, 25 December 2026): author and committer `windowWizard <328840329+usb64@users.noreply.github.com>`
  (`git config user.name`, `user.email`; never the user's own address), Claude in a `Co-Authored-By` line. No link to a Claude session. The
  whole history was brought to this that day, which gave every commit a new ID: photos and ROMs from before show the old ones.
- The user builds and tests USA only (`REGION=USA`). 32 kHz audio stays. Built ROMs go in `out/` (ignored).
- Two versions of the game (the user, 24 December 2026): the arcade soundtrack (`make game`, `sloptona64.z64`) and arcade +
  Saturn soundtracks (`make game-saturn`, `sloptona64-saturn.z64`). Build, check and send both. Every change goes into both:
  they are the same program and files but for `saturn/`, its lines in `index.txt` and the SOUNDTRACK row that the folder
  brings up. The second is at 45.8 MB: if it would go over 64, pause and ask the user (the build stops there).
- The HTML builder is made again only when the user says so, and goes out as a new release (the user, 25 December 2026): `builder/release.sh`
  from a clean commit (`docs/performance-plan.md` §6, "A release, in order"). It must hold nothing of the ROM set or the disc and ask the network for
  nothing.
- All music and effects are mono (the user, 24 December 2026). Files read whole behind a loading screen are packed (the Makefile's `PACK`) and
  opened with `asset_fopen`; never what a race reads as it goes (`building.md`, "What the ROM holds").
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
- The near AI tier (plan rows 46, 137): on in two-player races (the user, 24 December 2026), and they must still feel like
  the arcade: after a change to the opponents run `tools/native/two_drivers.c` (its build line in it). For one player it is
  off (deferred by the user on 18 December, about +1 fps on the console): offer it again only when they ask about speed.
- 2D drawing goes through `screen2d_mode`, `screen2d_blit` and `screen2d_darken` (`game/screen2d.h`), in 320x240
  coordinates: every screen but the boot menu, its options and the benchmark's results runs at the chosen resolution, which nothing
  else may switch.
- The game has its own benchmark (the user, 24 December 2026: one button, the game does the rest): START BENCHMARK in the options menu
  (moved there by the user, 25 December; L on the boot menu does nothing), always at the default settings, `run_benchmark` in `game/main.c`, `docs/hardware.md` §4. Its first line shows the commit built: commit, then build the ROMs to send.
- The boot menu starts a mode (not saved); settings players see are rows of its options menu
  (`game/game_settings.c`; `stock` in a row's entry says whether it stays with CUSTOM CONTENT off), saved by `game/save.c` (two copies of each block with a
  number and a CRC, written in turn; after a change there run `tools/save_test.c`, its build line in it). Modes such as the time trial change
  nothing in the normal game: their cuts apply in their race only.
- One ROM holds both languages: ask `game_country()` (0 USA, 1 Japan, 2 export), not `GAME_COUNTRY`, for what differs.
- In a race read the pads through `controls_read` (`game/controls.h`): players remap their buttons. Z+START stays fixed: a full
  reset (`game/reset.c`).
