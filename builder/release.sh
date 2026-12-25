#!/bin/sh
# release.sh [--loops]: a new builder from the game as it stands: both ROMs by the Makefile, the page, and every check that the
# page's ROMs are those, byte for byte. Run when a release is wanted, not after every change (README.md, "A new release").
# --loops: also after a change to how the race songs are made (loops.py: about half an hour).
# README.md says what it needs set. Out: build/builder/release/.
set -e
cd "$(dirname "$0")/.."
: "${N64_INST:?set N64_INST to the libdragon installation}"
: "${LIBDRAGON:?}" "${EM:?}" "${EM_CONFIG:?}" "${PYODIDE:?}" "${ROMS:?the folder of the full daytona93.zip}" "${SPLIT:?the folder of the split daytona93.zip and daytona.zip}" "${DISC:?the folder of the disc: its .cue and .bin files}"
OUT=build/builder/release LOG=build/builder/release/log
mkdir -p $LOG
if [ -n "$(git status --porcelain --untracked-files=no --ignore-submodules=dirty)" ]; then echo "commit first: the page and the ROMs show the commit they are built from" >&2; exit 1; fi
step() { name=$1; shift; echo "$name"; "$@" > "$LOG/$name.txt" 2>&1 || { tail -20 "$LOG/$name.txt" >&2; echo "$name failed: $LOG/$name.txt" >&2; exit 1; }; }

step game make -j"$(nproc)" game REGION=USA
step game-saturn make -j"$(nproc)" game-saturn REGION=USA
if [ "$1" = --loops ]; then step loops python3 builder/loops.py; fi
step stage sh builder/stage.sh
step tools sh builder/wasm.sh
step archives sh builder/unpack.sh
step program python3 builder/program.py
# The scenery's drawing orders of these ROMs (convert_cells.py keeps them; the newest of each course is the one just used).
rm -f builder/data/course?-*.order
for c in 0 1 2; do f=$(ls -t build/orders/course$c-*.order | head -1); n=$(basename "$f" .order); cp "$f" "builder/data/${n%-*}.order"; done
python3 - <<'END'
import hashlib, json
print("expects", *(d := {v: hashlib.sha256(open(f, "rb").read()).hexdigest() for v, f in (("arcade", "sloptona64.z64"), ("saturn", "sloptona64-saturn.z64"))}).values())
open("build/builder/expected.json", "w").write(json.dumps(d) + "\n")
END
step page python3 builder/page.py build/builder/builder.html
step check-files node builder/test/inputs.mjs
step check-archives node builder/test/archives.mjs
step check-failures node builder/test/fail.mjs "$ROMS/daytona93.zip"
step check-contents python3 builder/test/audit.py build/builder/builder.html
for v in arcade saturn; do
  if [ $v = saturn ]; then set -- -- "$DISC"/*; else set --; fi
  step "build-$v" node builder/test/page.mjs $v $OUT/$v "$ROMS/daytona93.zip" "$@"
  grep -q "exactly the ROM that was tested" "$LOG/build-$v.txt" && grep -q "^requests: 0;" "$LOG/build-$v.txt" || { tail -5 "$LOG/build-$v.txt" >&2; echo "the page's $v ROM is not the Makefile's, or it asked for something" >&2; exit 1; }
done
step build-simple env SIMPLE=1 LOW=1 node builder/test/page.mjs arcade $OUT/simple "$ROMS/daytona93.zip"
grep -q "exactly the ROM that was tested" $LOG/build-simple.txt || { echo "the simple, low-memory build's ROM is not the Makefile's" >&2; exit 1; }
cp build/builder/builder.html $OUT/sloptona64-builder.html
echo "ready: $OUT/sloptona64-builder.html ($(git rev-parse --short=7 HEAD)); read $LOG/check-contents.txt before it goes out"
