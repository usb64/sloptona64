#!/bin/sh
# The builder's own copy of upstream, for the converters that play the arcade's program (interp/Makefile): upstream's
# commit with the patches its tools need (not the game's: 0006 on change records those tools check).
set -e
cd "$(dirname "$0")/.."
U=build/builder/up-new UP=extern/daytona-arcade-recomp
rm -rf build/builder/up-new
mkdir -p $U/extern
git -C $UP archive HEAD | tar x -C $U
for i in 0001 0002 0003 0004 0005; do cat patches/upstream/$i-*.patch | patch -s -p1 -d $U; done
for d in softfloat ymfm; do rm -rf build/builder/up-new/extern/$d; ln -s "$PWD/$UP/extern/$d" $U/extern/$d; done
python3 builder/patch_up.py $U
# Only what is different is written (tar gives files the commit's time: make would not see a change).
python3 - $U build/builder/up <<'END'
import os, pathlib, shutil, sys
new, old = map(pathlib.Path, sys.argv[1:])
want = {p.relative_to(new) for p in new.rglob("*") if p.is_symlink() or p.is_file()}
for p in list(old.rglob("*")):
    if (p.is_symlink() or p.is_file()) and p.relative_to(old) not in want:
        p.unlink()
for p in want:
    a, b = new / p, old / p
    b.parent.mkdir(parents=True, exist_ok=True)
    if a.is_symlink():
        if not b.is_symlink():
            b.symlink_to(os.readlink(a))
    elif not b.is_file() or a.read_bytes() != b.read_bytes():
        shutil.copyfile(a, b)
        print("  staged", p)
END
rm -rf build/builder/up-new
