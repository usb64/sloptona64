#!/usr/bin/env python3
"""The attract's Sega Saturn adverts, for the N64.

    convert_adverts.py IMAGES VIDEO_DIR OUT_PREFIX [--sheet PNG]     writes OUT_PREFIX1.t2d (COMING SOON), OUT_PREFIX2.t2d (AVAILABLE NOW)

IMAGES: upstream's build/rom_cache/daytonas (program.bin, main_data.bin). VIDEO_DIR: the attract's video tables
(m2segment --dump-video), for the arcade's own colour translation.

The arcade (228860, the V.R. demo's last actor when the operator's PROMOTE SATURN is not OFF): a script (23b1c8[1]
and [2]) of steps of 16 bytes: ticks to wait before the next, a list of blocks to write, how the layer scrolls then,
a sound. Step k writes its blocks on the tile page that is out of sight, and the layer slides left by 8 pixels a tick
to it (228a9c), 64 ticks a step; the last step's page comes together from both sides instead, even lines from the
right, odd ones from the left, 32 pixels a tick (228ae8). The pages are 512 pixels wide and follow each other: here,
places on that strip.

Output: T2D1 files (tools/scene/convert_title.py) at the title's scale K (the whole width of the screen). Role: the
step, 1..; x, y: its place on the strip in N64 pixels from the step's page. The panels of every other white pixel are
not in the art: data holds them as rectangles, half see-through white.
Data: steps; then per step: ticks to wait, 1 when it comes together from both sides, its sound (high, low 16 bits),
its panel's rectangles: count, then x0, y0, x1, y1 each. ROM-derived: keep under build/.
"""
import os
import struct
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from convert_title import CROP, K, reduce, write_t2d  # noqa: E402

PROGRAM, MAIN = 0x200000, 0x2000000
SCRIPTS, LOADER = 0x23B1C8, 0x23B2D4      # 228860's, 228868's
SLIDE, WIPE = 0x228A9C, 0x228AE8
HOLD = 0xFFFFFFFF


class Rom:
    def __init__(self, folder):
        self.program = open(os.path.join(folder, "program.bin"), "rb").read()
        self.main = open(os.path.join(folder, "main_data.bin"), "rb").read()

    def unpack(self, form, address):
        data, base = (self.main, MAIN) if address >= MAIN else (self.program, PROGRAM)
        return struct.unpack_from("<" + form, data, address - base)

    def word(self, address):
        return self.unpack("I", address)[0]


def characters(rom):
    """1e8f0's list: (source, destination in the character RAM) until 0; a source starts with its count of tiles."""
    chars, at = bytearray(0x80000), rom.word(LOADER)
    while rom.word(at):
        source, to = rom.word(at), rom.word(at + 4) - 0x1080000
        size = rom.word(source) * 32
        if not 0 <= to <= len(chars) - size:
            sys.exit("convert_adverts: a character list outside the character RAM")
        chars[to:to + size] = rom.main[source + 4 - MAIN:source + 4 - MAIN + size]
        at += 8
    return np.frombuffer(bytes(chars), "<u2").byteswap().view("u1")   # high byte of each word first


def palette(rom, levels):
    """1e960's list: (destination in the palette RAM, count, the words) until 0, through the board's translation."""
    out, at = {}, rom.word(LOADER + 4)
    while rom.word(at):
        to, count = (rom.word(at) - 0x1800000) // 2, rom.word(at + 4)
        for i, value in enumerate(rom.unpack("%dH" % count, at + 8)):
            out[to + i] = tuple(levels[c][(value >> (5 * c)) & 31] for c in range(3))
        at += 8 + 2 * count
    return out


def block(rom, chars, colours, address, first, last):
    """Columns [first, last) of an authored block as RGBA pixels."""
    base, wide, height, width = rom.unpack("HHII", address)
    if wide != 1 or not 1 <= height <= 48 or not last <= width <= 64:
        sys.exit("convert_adverts: unexpected block %x" % address)
    cells = rom.unpack("%dH" % (width * height), address + 12)
    out = np.zeros((height * 8, (last - first) * 8, 4), np.uint8)
    for row in range(height):
        for column in range(first, last):
            tile = (base + cells[row * width + column]) & 0xFFFF
            data = chars[(tile & 0x3FFF) * 32:(tile & 0x3FFF) * 32 + 32]
            for y in range(8):
                for x in range(8):
                    pen = int(data[y * 4 + x // 2]) >> (0 if x & 1 else 4) & 15
                    if pen:
                        out[row * 8 + y, (column - first) * 8 + x] = colours[((tile >> 7) & 255) * 16 + pen] + (255,)
    return out


def split_panel(rgba):
    """The panel of every other pixel taken out of the art: its outline a row, (first, last) or None."""
    solid = rgba[..., 3] > 0
    around = np.pad(solid, 1, constant_values=False)
    clear = 4 - (around[:-2, 1:-1].astype(int) + around[2:, 1:-1] + around[1:-1, :-2] + around[1:-1, 2:])
    bright = rgba[..., :3].min(2) > 160
    panel = solid & bright & (clear >= 3)
    if panel.sum() < 2000:
        return None
    ys, xs = np.nonzero(panel)
    parity = np.bincount((xs + ys) & 1, minlength=2)
    panel &= (np.add.outer(np.arange(rgba.shape[0]), np.arange(rgba.shape[1])) & 1) == parity.argmax()
    rgba[panel] = 0
    # to whole pairs of columns: the pixels start on every other column from row to row
    return [(int(r.min()) & ~1, int(r.max()) + 2 & ~1) if len(r) else None for r in map(np.flatnonzero, panel)]


def rectangles(rows, x0, y0):
    """The outline at the N64's scale, equal rows together."""
    out = []
    height = round(len(rows) * K)
    for y in range(height):
        row = rows[min(len(rows) - 1, int((y + 0.5) / K))]
        if row is None:
            continue
        a, b = x0 + round(row[0] * K), x0 + round(row[1] * K)
        if out and out[-1][3] == y0 + y and out[-1][0] == a and out[-1][2] == b:
            out[-1][3] += 1
        else:
            out.append([a, y0 + y, b, y0 + y + 1])
    return out


def advert(rom, chars, colours, script, out):
    records, pixels, data, steps, art = [], b"", [], 0, []
    while True:
        wait, blocks, scroll, sound = rom.unpack("4I", script + 16 * steps)
        if scroll not in (SLIDE, WIPE) or steps > 16:
            sys.exit("convert_adverts: unexpected script")
        page, rects = np.zeros((384, 512, 4), np.uint8), []
        while rom.word(blocks):
            source, to, first, last = rom.unpack("4I", blocks)
            cell = (to - 0x1000000) // 2
            if (cell >> 12) != ((steps + 1) & 1):
                sys.exit("convert_adverts: a block on the page in sight")
            art_of = block(rom, chars, colours, source, first, last)
            y, x = (cell >> 6 & 63) * 8, (cell & 63) * 8
            into = page[y:y + art_of.shape[0], x:x + art_of.shape[1]]
            into[art_of[..., 3] > 0] = art_of[art_of[..., 3] > 0]
            blocks += 16
        rows = split_panel(page)
        if rows is not None:
            rects = rectangles(rows, 0, -int(CROP))
        ys, xs = np.nonzero(page[..., 3])
        # whole steps of the scale's 31 cells (248 pixels to 160), so that art over a page's edge joins
        x0, x1, y0, y1 = xs.min(), xs.max() + 1, ys.min(), ys.max() + 1
        nx0, nx1, ny0, ny1 = int(x0 * K), int(np.ceil(x1 * K)), int(y0 * K), int(np.ceil(y1 * K))
        small = reduce(page[:, :496 if x1 <= 496 else 512], False, (round((496 if x1 <= 496 else 512) * K), round(384 * K)))
        small = small[ny0:ny1, nx0:nx1]
        small = np.pad(small, ((0, 0), (0, (-small.shape[1]) % 4)))
        steps += 1
        records.append((steps, nx0, ny0 - int(CROP), small.shape[1], small.shape[0], len(pixels)))
        pixels += small.astype(">u2").tobytes()
        art.append((small, records[-1], rects))
        data += [-1 if wait == HOLD else wait, int(scroll == WIPE), sound >> 16, sound & 0xFFFF, len(rects)]
        data += [v for r in rects for v in r]
        if wait == HOLD:
            break
    data = [steps] + [v - 65536 if v > 32767 else v for v in data]
    size = write_t2d(out, records, data, pixels)
    print("%s: %d steps, %d panel rectangles, %d KiB" % (out, steps, sum(len(a[2]) for a in art), size // 1024))
    return art


def main():
    args = sys.argv[1:]
    sheet = args.pop(args.index("--sheet") + 1) if "--sheet" in args else None
    if sheet:
        args.remove("--sheet")
    if len(args) != 3:
        sys.exit(__doc__)
    rom = Rom(args[0])
    table = np.fromfile(os.path.join(args[1], "colorxlat.bin"), "<u2")
    # upstream's Video::palette_w: a channel's 32 levels, 256 entries apart
    levels = [[int(table[(0x4000 * c + 0x80 >> 1) + (level << 8)]) & 255 for level in range(32)] for c in range(3)]
    chars, colours = characters(rom), palette(rom, levels)
    arts = [advert(rom, chars, colours, rom.word(SCRIPTS + 4 * k), "%s%d.t2d" % (args[2], k)) for k in (1, 2)]
    if sheet:
        from PIL import Image
        canvas = np.full((250 * len(arts), 340 * 8, 3), 60, np.uint8)
        for j, art in enumerate(arts):
            for i, (small, (_, x, y, w, h, _), rects) in enumerate(art):
                view = canvas[250 * j + 4:250 * j + 244, 340 * i + 2:340 * i + 332]
                for a, b, c, d in rects:
                    view[max(0, b):d, max(0, a):c] = view[max(0, b):d, max(0, a):c] // 2 + 127
                rgb = np.stack([(small >> 11 & 31) << 3, (small >> 6 & 31) << 3, (small >> 1 & 31) << 3], -1).astype(np.uint8)
                part = view[y:y + h, x:x + w]
                keep = (small & 1 > 0)[:part.shape[0], :part.shape[1]]
                part[keep] = rgb[:part.shape[0], :part.shape[1]][keep]
        Image.fromarray(canvas).save(sheet)


if __name__ == "__main__":
    main()
