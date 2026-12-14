#!/usr/bin/env bash
# Run an N64 ROM in ares headlessly (under Xvfb), print what the ROM logs
# through the IS-Viewer channel (libdragon's debugf/printf with
# debug_init_isviewer), and stop when a marker line appears or on timeout.
#
#   tools/run-ares.sh ROM [--timeout SECONDS] [--until TEXT] [--shot FILE.png] [--shots TEXT PREFIX]
# --shots: a screenshot PREFIX-WORD.png after every new log line holding TEXT (WORD: the line's last
# word, then -COUNT if that name was taken; ARES_SHOT_DELAY seconds after the line), until --until TEXT or the timeout.
#
# Exit status: 0 when TEXT was seen (or no --until given and ares ran until the
# timeout), 1 when --until TEXT was not seen, 2 on usage errors.
#
# ARES points at the ares binary (default: ares on PATH). ares must be a build
# with the Nintendo 64 core and paraLLEl-RDP; see docs/testing.md. This is a
# development aid: real hardware is the reference (docs/hardware.md).
#
# ARES_SETTINGS overrides the settings passed to ares (space-separated
# NAME=VALUE). The default uses the names a fresh ares install knows
# (dd73766, November 2026); an ares whose settings file predates the
# rename needs ARES_SETTINGS="General/HomebrewMode=true Audio/Driver=None".
# ares refuses names it does not know, so both cannot be passed at once.
set -u
rom=""; timeout=60; until=""; shot=""; each=""; prefix=""
while [ $# -gt 0 ]; do
  case "$1" in
    --timeout) timeout="$2"; shift 2 ;;
    --until) until="$2"; shift 2 ;;
    --shot) shot="$2"; shift 2 ;;
    --shots) each="$2"; prefix="$3"; shift 3 ;;
    -*) echo "unknown option $1" >&2; exit 2 ;;
    *) rom="$1"; shift ;;
  esac
done
[ -n "$rom" ] && [ -f "$rom" ] || { echo "usage: $0 ROM [--timeout S] [--until TEXT] [--shot FILE]" >&2; exit 2; }
ares="${ARES:-ares}"
command -v "$ares" >/dev/null 2>&1 || { echo "ares not found (set ARES)" >&2; exit 2; }

display="${ARES_DISPLAY:-:97}"
xvfb_pid=""
if ! xdpyinfo -display "$display" >/dev/null 2>&1; then
  Xvfb "$display" -screen 0 1024x768x24 >/dev/null 2>&1 &
  xvfb_pid=$!
  for _ in $(seq 50); do xdpyinfo -display "$display" >/dev/null 2>&1 && break; sleep 0.1; done
fi

settings=()
for s in ${ARES_SETTINGS:-Developer/HomebrewMode=true Audio/Mute=true}; do
  settings+=(--setting "$s")
done

log="$(mktemp)"
DISPLAY="$display" "$ares" --system "Nintendo 64" --no-file-prompt \
  "${settings[@]}" "$(realpath "$rom")" >"$log" 2>&1 &
ares_pid=$!

found=1
deadline=$((SECONDS + timeout))
while [ $SECONDS -lt $deadline ] && kill -0 "$ares_pid" 2>/dev/null; do
  if [ -n "$until" ] && grep -aqF -- "$until" "$log"; then found=0; sleep 0.5; break; fi
  if [ -n "$each" ]; then
    lines=$(grep -aF -- "$each" "$log")
    if [ -n "$lines" ] && [ "$lines" != "${seen:-}" ]; then
      seen="$lines"
      sleep "${ARES_SHOT_DELAY:-0}"
      name="$prefix-$(printf '%s\n' "$lines" | tail -1 | awk '{print $NF}')"
      [ -e "$name.png" ] && name="$name-$(printf '%s\n' "$lines" | wc -l)"   # lines ending in the same word
      DISPLAY="$display" import -window root "$name.png" 2>/dev/null
    fi
  fi
  sleep 0.25
done
[ -z "$until" ] && found=0
# ARES_SHOT_DELAY: seconds to wait after TEXT before the screenshot (default none).
[ -n "$shot" ] && [ -n "${ARES_SHOT_DELAY:-}" ] && sleep "$ARES_SHOT_DELAY"
[ -n "$shot" ] && DISPLAY="$display" import -window root "$shot" 2>/dev/null
# A polite stop first: ares writes the cartridge's save (EEPROM) when it quits.
kill "$ares_pid" 2>/dev/null
for _ in $(seq 20); do kill -0 "$ares_pid" 2>/dev/null || break; sleep 0.1; done
kill -9 "$ares_pid" 2>/dev/null; wait "$ares_pid" 2>/dev/null
[ -n "$xvfb_pid" ] && kill "$xvfb_pid" 2>/dev/null

# ares' own start-up chatter and host audio warnings are not the ROM's output.
grep -avE "Gtk-WARNING|^ALSA lib|^OpenGL|librashader|^Loaded |^Vulkan Enabled|^$" "$log"
rm -f "$log"
exit $found
