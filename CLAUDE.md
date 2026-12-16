# sloptona64

A Nintendo 64 port of Daytona USA, built on libdragon preview `39d0d60` and
tiny3d (`extern/tiny3d`). The gameplay comes from upstream's dreamcast-native
code (`extern/daytona-arcade-recomp`), which must stay bit-exact to the
arcade, with one exception the user chose: far opponents are approximated in
the game build (`FAR_OPPONENTS`, `patches/upstream/0006`; the race test stays
exact). The renderer, sound and screens are in `src/` and `game/`.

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
  the Makefile). Do not loosen it.
- Test settings are runtime switches (`game/testopt.h`, set in a built ROM with
  `tools/test_opts.py`), not compile flags: the user's rule. See `testing.md`.
- Performance changes start from the user's console photos of the Z+START
  report. Do not change performance code ahead of them. ares is a check, not
  the reference.
