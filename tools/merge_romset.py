#!/usr/bin/env python3
"""Merge a MAME clone set with its parent into one archive (docs/building.md).

    merge_romset.py CLONE.zip PARENT.zip OUT.zip

Files of the clone come first; the parent adds the ones the clone borrows.
Contents are copied as they are; upstream's importer checks every CRC."""
import sys
import zipfile

if len(sys.argv) != 4:
    sys.exit(__doc__)
clone, parent, out = sys.argv[1:]
names = set()
with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
    for src in (clone, parent):
        with zipfile.ZipFile(src) as s:
            for name in s.namelist():
                if name not in names:
                    z.writestr(name, s.read(name))
                    names.add(name)
print(f"{out}: {len(names)} files")
