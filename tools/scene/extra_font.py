"""The characters the arcade's 8x12 text font lacks (lower case, some signs), drawn here in its style for the menus'
texts (game/attract_layer.c): each a core of bright strokes one pixel wide in columns 1 to 5, its upper left edges lit,
its lower right ones dark, a black shadow to the right and below. convert_attract_2d.py puts them into its atlas.

    python3 extra_font.py OUT.png    a sheet of them, to look at
"""
import numpy as np

# rows 1 to 11 of the cell's 12, from the top; those not written are empty. The baseline is row 9.
GLYPHS = {
    'a': '...../...../...../.###./....#/.####/#...#/#...#/.####',
    'b': '#..../#..../#..../####./#...#/#...#/#...#/#...#/####.',
    'c': '...../...../...../.###./#...#/#..../#..../#...#/.###.',
    'd': '....#/....#/....#/.####/#...#/#...#/#...#/#...#/.####',
    'e': '...../...../...../.###./#...#/#####/#..../#...#/.###.',
    'f': '..##./.#..#/.#.../.#.../####./.#.../.#.../.#.../.#...',
    'g': '...../...../...../.####/#...#/#...#/#...#/.####/....#/#...#/.###.',
    'h': '#..../#..../#..../####./#...#/#...#/#...#/#...#/#...#',
    'i': '...../..#../...../.##../..#../..#../..#../..#../.###.',
    'j': '...../....#/...../...##/....#/....#/....#/....#/....#/#...#/.###.',
    'k': '#..../#..../#..../#...#/#..#./###../#.#../#..#./#...#',
    'l': '.##../..#../..#../..#../..#../..#../..#../..#../.###.',
    'm': '...../...../...../####./#.#.#/#.#.#/#.#.#/#.#.#/#.#.#',
    'n': '...../...../...../####./#...#/#...#/#...#/#...#/#...#',
    'o': '...../...../...../.###./#...#/#...#/#...#/#...#/.###.',
    'p': '...../...../...../####./#...#/#...#/#...#/####./#..../#..../#....',
    'q': '...../...../...../.####/#...#/#...#/#...#/.####/....#/....#/....#',
    'r': '...../...../...../#.##./##..#/#..../#..../#..../#....',
    's': '...../...../...../.####/#..../.###./....#/....#/####.',
    't': '.#.../.#.../.#.../####./.#.../.#.../.#.../.#..#/..##.',
    'u': '...../...../...../#...#/#...#/#...#/#...#/#...#/.####',
    'v': '...../...../...../#...#/#...#/#...#/#...#/.#.#./..#..',
    'w': '...../...../...../#.#.#/#.#.#/#.#.#/#.#.#/#.#.#/.####',
    'x': '...../...../...../#...#/.#.#./..#../..#../.#.#./#...#',
    'y': '...../...../...../#...#/#...#/#...#/#...#/.####/....#/#...#/.###.',
    'z': '...../...../...../#####/....#/..##./.#.../#..../#####',
    '(': '...#./..#../.#.../.#.../.#.../.#.../.#.../..#../...#.',
    ')': '.#.../..#../...#./...#./...#./...#./...#./..#../.#...',
    '!': '..#../..#../..#../..#../..#../..#../...../...../..#..',
    '&': '.##../#..#./#..#./.##../.#.../#.#.#/#..#./#..#./.##.#',
    '?': '.###./#...#/....#/....#/..##./..#../...../...../..#..',
    ':': '...../...../...../..#../...../...../...../..#../.....',
    '/': '....#/....#/...#./...#./..#../.#.../.#.../#..../#....',
    '#': '...../.#.#./.#.#./#####/.#.#./.#.#./#####/.#.#./.#.#.',
    '+': '...../...../..#../..#../#####/..#../..#../...../.....',
    '<': '...../....#/...##/..###/.####/..###/...##/....#/.....',
    '>': '...../#..../##.../###../####./###../##.../#..../.....',
    '4': '#..../#..../#..#./#..#./#..#./#####/...#./...#./...#.',   # the arcade's is closed at the top: a 9, small
}
CORE, LIT, DARK, BLACK = (238, 180, 49), (115, 90, 24), (106, 49, 0), (0, 0, 0)
FIRST_ROW, ACROSS = 48, 16   # in the atlas, in 4x4 tiles: 16 glyphs of 2x3 tiles a row (attract_layer.c extra_word)


def glyph(art):
    core = np.zeros((14, 11), bool)   # the cell with a margin of 2 to the left and above, 1 to the right
    for y, line in enumerate(art.split('/')):
        for x, c in enumerate(line):
            core[y + 2 + 1 if y + 3 < 14 else 13, x + 2 + 1] = c == '#'

    def moved(m, dx, dy):
        out = np.zeros_like(m)
        h, w = m.shape
        out[max(dy, 0):h + min(dy, 0), max(dx, 0):w + min(dx, 0)] = m[max(-dy, 0):h + min(-dy, 0), max(-dx, 0):w + min(-dx, 0)]
        return out
    lit = moved(core, -1, 0) | moved(core, 0, -1) | moved(core, -1, -1)
    dark = moved(core, 1, 0) | moved(core, 0, 1) | moved(core, 1, 1) | moved(core, 1, -1) | moved(core, -1, 1)
    body = core | lit | dark
    black = moved(body, 1, 0) | moved(body, 0, 1)
    out = np.zeros((14, 11, 4), np.uint8)
    for mask, colour in ((black, BLACK), (dark, DARK), (lit, LIT), (core, CORE)):
        out[mask] = (*colour, 255)
    return out[2:14, 2:10]


def place(atlas):
    """Into the atlas (rows of RGBA5551 texels), its first tiles the arcade's."""
    for i, art in enumerate(GLYPHS.values()):
        y, x = (FIRST_ROW + i // ACROSS * 3) * 4, i % ACROSS * 8
        if y + 12 > atlas.shape[0] or atlas[y:y + 12, x:x + 8].any():
            raise SystemExit('extra_font.py: no room in the atlas')
        r, g, b, a = (glyph(art)[..., k].astype(np.uint16) for k in range(4))
        atlas[y:y + 12, x:x + 8] = r >> 3 << 11 | g >> 3 << 6 | b >> 3 << 1 | (a > 0)


if __name__ == '__main__':
    import sys
    from PIL import Image
    Image.fromarray(np.vstack([np.hstack([glyph(a) for a in list(GLYPHS.values())[i:i + ACROSS]] +
                                         [np.zeros((12, 8, 4), np.uint8)] * max(0, i + ACROSS - len(GLYPHS)))
                               for i in range(0, len(GLYPHS), ACROSS)])).resize((1024, 288), 0).save(sys.argv[1])
