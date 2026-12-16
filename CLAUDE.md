# sloptona64

A Nintendo 64 port of Daytona USA, built on libdragon preview `39d0d60` and
tiny3d (`extern/tiny3d`). The gameplay comes from upstream's dreamcast-native
code (`extern/daytona-arcade-recomp`). The user's rule (16 December 2026):
the game build's gameplay need only be a close approximation of the arcade, not
bit-exact. Approximations go behind game-build defines, as far opponents do
(`FAR_OPPONENTS`, `patches/upstream/0006`), so the race test still builds the
exact code and its hash stays the regression check. The renderer, sound and screens are in `src/` and `game/`.

## Start here

- `docs/performance-plan.md`. §0 has the latest console measurements; §6 is
  the hand-off: where things stand, what to ask the user for next, and how to
  set up a fresh container.
- `docs/building.md` covers the full game build from the user's ROM set.
- `docs/testing.md` covers ares, headless.
- `docs/hardware.md` covers the console checks and the Z+START report.

## Commands (with `N64_INST` set)

- `make`: the self-test and audio-test ROMs. No ROM data needed.
- `make check`: run those in ares (set `ARES` to the binary).
- `make game`: `sloptona64.z64`. Needs the ROM set and the steps in
  `building.md`.
- `make racetest`: the race-determinism ROM. Its expected hash is
  `8619a63dc931b76e`.

## Rules

- Never commit ROM data, anything converted from it, or built ROMs.
  `.gitignore` covers `build/`, `*.z64`, `roms/` and `assets/`.
- Work on `dev` (renamed by the user from `claude/n64-performance-optimization-7z4ozu`). Fast-forward
  `main`, the default branch, only when the user asks.
- Gameplay objects compile with strict IEEE floating point (`STRICT_FP` in
  the Makefile). The game build may loosen it if a console measurement shows a
  gain; the race test keeps it. Keep the FPU trap layer: without it the
  console stops on a NaN or denormal.
- Test settings are runtime switches (`game/testopt.h`, set in a built ROM with
  `tools/test_opts.py`), not compile flags: the user's rule. See `testing.md`.
- Performance changes start from the user's console photos of the Z+START
  report. Do not change performance code ahead of them. ares is a check, not
  the reference.
