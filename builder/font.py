#!/usr/bin/env python3
"""The page's heavy capitals, drawn here by hand: web/heavy.ttf (needs fontTools).

A row is a glyph's rows from the top; # is a pixel. Small letters are the capitals again.
"""
import pathlib
import sys

from fontTools.fontBuilder import FontBuilder
from fontTools.pens.ttGlyphPen import TTGlyphPen

P, TALL = 100, 11       # font units a pixel; pixels from the foot to the head

ART = """
A .####. ###### ##..## ##..## ##..## ###### ###### ##..## ##..## ##..## ##..##
B #####. ###### ##..## ##..## #####. #####. ##..## ##..## ##..## ###### #####.
C .####. ###### ##..## ##.... ##.... ##.... ##.... ##.... ##..## ###### .####.
D #####. ###### ##..## ##..## ##..## ##..## ##..## ##..## ##..## ###### #####.
E ###### ###### ##.... ##.... #####. #####. ##.... ##.... ##.... ###### ######
F ###### ###### ##.... ##.... #####. #####. ##.... ##.... ##.... ##.... ##....
G .####. ###### ##..## ##.... ##.... ##.### ##.### ##..## ##..## ###### .####.
H ##..## ##..## ##..## ##..## ###### ###### ##..## ##..## ##..## ##..## ##..##
I ## ## ## ## ## ## ## ## ## ## ##
J ....## ....## ....## ....## ....## ....## ....## ##..## ##..## ###### .####.
K ##..## ##..## ##..## ##.##. ####.. ####.. ##.##. ##..## ##..## ##..## ##..##
L ##.... ##.... ##.... ##.... ##.... ##.... ##.... ##.... ##.... ###### ######
M ##....## ###..### ######## ######## ##.##.## ##.##.## ##....## ##....## ##....## ##....## ##....##
N ##...## ##...## ###..## ###..## ####.## ##.#.## ##.#### ##..### ##..### ##...## ##...##
O .####. ###### ##..## ##..## ##..## ##..## ##..## ##..## ##..## ###### .####.
P #####. ###### ##..## ##..## ##..## ###### #####. ##.... ##.... ##.... ##....
Q .####. ###### ##..## ##..## ##..## ##..## ##..## ##..## ##.### ###### .#####
R #####. ###### ##..## ##..## ##..## ###### #####. ##.##. ##.##. ##..## ##..##
S .####. ###### ##..## ##.... #####. .##### ....## ....## ##..## ###### .####.
T ###### ###### ..##.. ..##.. ..##.. ..##.. ..##.. ..##.. ..##.. ..##.. ..##..
U ##..## ##..## ##..## ##..## ##..## ##..## ##..## ##..## ##..## ###### .####.
V ##..## ##..## ##..## ##..## ##..## ##..## ##..## ##..## .####. .####. ..##..
W ##....## ##....## ##....## ##....## ##....## ##.##.## ##.##.## ######## ######## ###..### ##....##
X ##..## ##..## ##..## .####. .####. ..##.. .####. .####. ##..## ##..## ##..##
Y ##..## ##..## ##..## ##..## ###### .####. ..##.. ..##.. ..##.. ..##.. ..##..
Z ###### ###### ....## ....## ...##. ..##.. .##... ##.... ##.... ###### ######
0 .####. ###### ##..## ##..## ##.### ###### ###.## ##..## ##..## ###### .####.
1 ..##.. .###.. ####.. ..##.. ..##.. ..##.. ..##.. ..##.. ..##.. ###### ######
2 .####. ###### ##..## ....## ....## ...##. ..##.. .##... ##.... ###### ######
3 .####. ###### ##..## ....## ..###. ..###. ....## ....## ##..## ###### .####.
4 ...##. ..###. .####. ##.##. ##.##. ##.##. ###### ###### ...##. ...##. ...##.
5 ###### ###### ##.... ##.... #####. ###### ....## ....## ##..## ###### .####.
6 .####. ###### ##..## ##.... #####. ###### ##..## ##..## ##..## ###### .####.
7 ###### ###### ....## ....## ...##. ...##. ..##.. ..##.. ..##.. ..##.. ..##..
8 .####. ###### ##..## ##..## .####. .####. ##..## ##..## ##..## ###### .####.
9 .####. ###### ##..## ##..## ##..## ###### .##### ....## ##..## ###### .####.
. .. .. .. .. .. .. .. .. .. ## ##
, .. .. .. .. .. .. .. .. ## ## #.
: .. .. ## ## .. .. .. ## ## .. ..
! ## ## ## ## ## ## ## .. .. ## ##
? .####. ###### ##..## ....## ...##. ..##.. ..##.. ...... ...... ..##.. ..##..
' ## ## #. .. .. .. .. .. .. .. ..
- .... .... .... .... .... #### #### .... .... .... ....
+ ...... ...... ...... ..##.. ..##.. ###### ###### ..##.. ..##.. ...... ......
/ ....## ....## ...##. ...##. ..##.. ..##.. ..##.. .##... .##... ##.... ##....
% ##...## ##..##. ##..##. ...##.. ...##.. ..##... ..##... .##.... .##..## .##..## ##...##
( ..## .##. .##. ##.. ##.. ##.. ##.. ##.. .##. .##. ..##
) ##.. .##. .##. ..## ..## ..## ..## ..## .##. .##. ##..
> ##.... ###... ####.. #####. ###### ###### ###### #####. ####.. ###... ##....
"""


def main():
    glyphs, widths, cmap = {}, {}, {}
    empty = TTGlyphPen(None).glyph()
    glyphs[".notdef"], widths[".notdef"] = empty, (4 * P, 0)
    glyphs["space"], widths["space"], cmap[32] = empty, (4 * P, 0), "space"
    for line in ART.strip().split("\n"):
        letter, *rows = line.split(" ")
        assert len(rows) == TALL and len({len(r) for r in rows}) == 1, line
        pen, name = TTGlyphPen(None), f"g{ord(letter)}"

        def box(x0, y0, x1, y1):      # rows from the top; all wound the same way, so what overlaps stays filled
            corners = [(x0, TALL - y0), (x1, TALL - y0), (x1, TALL - y1), (x0, TALL - y1)]
            pen.moveTo(tuple(P * c for c in corners[0]))
            for c in corners[1:]:
                pen.lineTo(tuple(P * v for v in c))
            pen.closePath()

        def runs(cells):
            at = 0
            while at < len(cells):
                end = at
                while end < len(cells) and cells[end] == "#":
                    end += 1
                if end > at:
                    yield at, end
                at = max(end, at + 1)
        for y, r in enumerate(rows):          # along the rows and down the columns: no seams between the pixels
            for a, b in runs(r):
                box(a, y, b, y + 1)
        for x, c in enumerate(zip(*rows)):
            for a, b in runs(c):
                box(x, a, x + 1, b)
        glyphs[name], widths[name], cmap[ord(letter)] = pen.glyph(), ((len(rows[0]) + 1) * P, 0), name
        cmap[ord(letter.lower())] = name
    cmap[0x2019], cmap[0x25B6] = "g39", "g62"
    f = FontBuilder(12 * P, isTTF=True)
    f.setupGlyphOrder(list(glyphs))
    f.setupCharacterMap(cmap)
    f.setupGlyf(glyphs)
    f.setupHorizontalMetrics({n: (w, glyphs[n].xMin if hasattr(glyphs[n], "xMin") else 0) for n, (w, _) in widths.items()})
    f.setupHorizontalHeader(ascent=TALL * P, descent=-P)
    f.setupNameTable({"familyName": "Sloptona Heavy", "styleName": "Regular"})
    f.setupOS2(sTypoAscender=TALL * P, sTypoDescender=-P, usWinAscent=TALL * P, usWinDescent=P)
    f.setupPost()
    f.updateHead(created=0, modified=0)
    f.font.recalcTimestamp = False
    f.save(sys.argv[1] if len(sys.argv) > 1 else pathlib.Path(__file__).with_name("web") / "heavy.ttf")


if __name__ == "__main__":
    main()
