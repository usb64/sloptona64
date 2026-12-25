#!/usr/bin/env python3
"""NOTICES.txt: the licences of everything that sloptona64 and its builder are made with or carry, out of this machine's copies
(LIBDRAGON, EM, PYODIDE: README.md).

  notices.py > NOTICES.txt      (again when a part is added or changes its version)
"""
import os
import pathlib
import re
import zipfile

REPO = pathlib.Path(__file__).resolve().parent.parent
LD, EM, PY = (pathlib.Path(os.environ[n]) for n in ("LIBDRAGON", "EM", "PYODIDE"))
LA = REPO / "build/builder/archive"       # unpack.sh fetches them
UP = REPO / "extern/daytona-arcade-recomp"


def text(p):
    return pathlib.Path(p).read_text(errors="replace").strip()


def wheel(name, skip=r"$^"):
    with zipfile.ZipFile(next(PY.glob(name + "-*.whl"))) as z:
        return "\n\n".join(f"[{n.split('licenses/')[1]}]\n" + z.read(n).decode().strip() for n in z.namelist() if "dist-info/licenses/" in n and not re.search(skip, n))


def comment(p, start, end):
    """The licence in a source file's opening comment."""
    t = pathlib.Path(p).read_text(errors="replace")
    t = t[t.index(start):]
    return re.sub(r"(?m)^[ \t]*(\*/|\*|//)?[ \t]?", "", t[:t.index(end)]).strip()


PARTS = [
    ("daytona-arcade-recomp (the game's code, and the converters that play the arcade's program)", "BSD 3-Clause. https://github.com/alphanu1/daytona-arcade-recomp, at the commit that extern/ names. "
     "Its board code comes in part from MAME (BSD 3-Clause; Miguel Angel Horna, Ariane Fugmann, Farfetch'd, R. Belmont, Olivier Galibert, ElSemi, Angelo Salese, Matthew Daniels, Ville Linde, "
     "Aaron Giles): each file names its authors.", lambda: text(UP / "LICENSE")),
    ("ymfm (sound chip, in the converters)", "BSD 3-Clause.", lambda: text(UP / "extern/ymfm/LICENSE")),
    ("Berkeley SoftFloat 3e (floating point, in the self-test and the converters)", "BSD 3-Clause.", lambda: text(REPO / "extern/softfloat/COPYING.txt")),
    ("tiny3d (3D on the Nintendo 64)", "MIT.", lambda: text(REPO / "extern/tiny3d/LICENSE")),
    ("libdragon (the Nintendo 64's SDK and its tools)", "Public domain (Unlicense), but for the parts below.", lambda: text(LD / "LICENSE.md")),
    ("FatFs (in libdragon)", "", lambda: text(LD / "src/fatfs/License.md")),
    ("newlib (the C library in the game's program)", "", lambda: text(LD / "toolchain/newlib-4.4.0.20231231/COPYING.NEWLIB")),
    ("Monogram by datagoblin and At01 by GrafxKid (the small letters of the game and of the builder's page)", "CC0. https://datagoblin.itch.io/monogram, https://grafxkid.itch.io/at01", None),
    ("VADPCM (in libdragon's audioconv64)", "MPL 2.0; its source: https://github.com/depp/skelly64 and libdragon's tools/audioconv64/vadpcm.", None),
    ("libsamplerate (in audioconv64)", "BSD 2-Clause.", lambda: text(LD / "tools/audioconv64/libsamplerate/COPYING")),
    ("ulc-codec and libfourier (in audioconv64)", "Public domain (Unlicense).", None),
    ("TinySoundFont (in audioconv64)", "MIT.", lambda: text(LD / "tools/audioconv64/tinysoundfont/LICENSE")),
    ("Shrinkler (in libdragon's packers)", "", lambda: text(LD / "tools/common/shrinkler/LICENSE-shrinkler.txt")),
    ("LZ4 (in the packers)", "BSD 2-Clause.", lambda: comment(LD / "tools/common/lz4/lz4.c", "LZ4 - Fast", "You can contact")),
    ("apultra (in the packers)", "zlib licence.", lambda: comment(LD / "tools/common/apultra/shrink.c", "Copyright (C)", "*/")),
    ("libdivsufsort (in apultra)", "MIT.", lambda: comment(LD / "tools/common/apultra/divsufsort.c", "Copyright (c)", "*/")),
    ("Opus (CELT, in audioconv64)", "BSD 3-Clause.", lambda: comment(LD / "src/audio/opus/celt.c", "Copyright (c)", "#ifdef")),
    ("JSON for Modern C++ (in audioconv64)", "MIT, Niels Lohmann. https://github.com/nlohmann/json", None),
    ("libxm (in audioconv64)", "WTFPL 2, Romain Dalmaso and Daniel Oaks.", None),
    ("LHa's -lh5- packing (in audioconv64)", "From https://github.com/jca02266/lha, by its authors.", None),
    ("libarchive (opens .7z and .rar files on the builder's page)", "BSD 2-Clause.", lambda: text(LA / "libarchive-3.8.12/COPYING")),
    ("XZ Utils' liblzma (in it)", "0BSD.", lambda: text(LA / "xz-5.8.5/COPYING.0BSD")),
    ("bzip2 (in it)", "", lambda: text(LA / "bzip2-1.0.8/LICENSE")),
    ("zlib (in it)", "zlib licence.", lambda: text(LA / "zlib-1.4/LICENSE")),
    ("Pyodide (Python in the builder's page)", "MPL 2.0; its source: https://github.com/pyodide/pyodide, version 314.0.8.", None),
    ("Python", "", lambda: text("/usr/lib/python3.13/LICENSE.txt")),
    ("NumPy", "", lambda: wheel("numpy")),
    ("Pillow", "", lambda: wheel("pillow")),
    ("Emscripten (in the builder's WebAssembly programs)", "", lambda: text(EM / "LICENSE")),
    ("musl (in them too)", "", lambda: text(EM / "system/lib/libc/musl/COPYRIGHT")),
    ("libc++, libc++abi, libunwind and compiler-rt (in them too)", "", lambda: text(EM / "system/lib/libcxx/LICENSE.TXT")),
    ("Mozilla Public License 2.0 (VADPCM, Pyodide)", "", lambda: text(LD / "tools/audioconv64/vadpcm/LICENSE.txt")),
]

if __name__ == "__main__":
    print("""What sloptona64 and its ROM builder are made with, and the licences.

sloptona64's own code is under the BSD 3-Clause licence: LICENSE. Daytona USA, its name, graphics, music, sound and program are
SEGA's. No file or data of the game is in this repository or in the builder's page; the README shows pictures of the game running.
This project is not made or endorsed by SEGA. Nintendo 64 is a trademark of Nintendo.
""")
    for name, note, get in PARTS:
        print("=" * 100 + f"\n{name}\n" + (note + "\n" if note else "") + "=" * 100 + "\n")
        if get:
            print(get().replace("\x0c", "").replace("\r\n", "\n").replace("</pre", "< /pre") + "\n")
