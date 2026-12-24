#!/usr/bin/env python3
"""The course select, transmission select and GENTLEMEN screens, for the N64.

    convert_select.py RACE_TO_END ADVANCED EXPERT OUT.t2d

The three directories are `m2segment --export-native-select` runs (upstream,
as its tools/prepare_select.py takes them): RACE_TO_END holds course/,
transmission/ and gentlemen/ with the cursor on slot 0, ADVANCED and EXPERT
course_cursor1/ and course_cursor2/ (the other maps lit).

Output: a T2D1 file (tools/scene/convert_title.py), its parts in upstream's
roles (code/render/ui/select_render.c): 1/2 course layers 2/0, 3/4
transmission layers, 5/6 GENTLEMEN layers, 8/9 the course and transmission
highlight rings, 16+2*slot+variant course panels (variant 1: the blink),
24+2*slot+variant transmission panels, 32+digit the timer digits (42 blank),
48+cursor the CAR SELECT arrows, 52+slot the transmission screen's small map,
56+2*slot+lit the maps. A role can have several parts: the overlay layers are
cut into bands with their empty stretches left out. Data: the rings' anchors
(course x, y, transmission x, y; arcade pixels: the highlight's centre when the
ring was captured). Everything as the arcade's monitor shows it: its 496x384 screen filling the 4:3 picture, so
the N64's 320x240 (SX = 320/496 across, SY = 240/384 down): the backgrounds reach the edges, nothing cropped.
ROM-derived: keep under build/.
"""
import os
import sys

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from convert_title import reduce, write_t2d  # noqa: E402

SX, SY = 320.0 / 496, 240.0 / 384                    # render.c arcade_projection, fit 2

LAYER_ROLES = {('course', 2): 1, ('course', 0): 2, ('transmission', 2): 3, ('transmission', 0): 4,
               ('gentlemen', 2): 5, ('gentlemen', 0): 6}
BAND = 8      # rows of an overlay band
GAP = 16      # empty columns that split a band


def table(path):
    with open(path) as f:
        return [line.split() for line in f.read().splitlines() if line and not line.startswith('#')]


def rgba(path):
    return np.asarray(Image.open(path).convert('RGBA'))


class Out:
    def __init__(self):
        self.records, self.pixels = [], b''

    def part(self, role, x, y, img, wide=320):
        """img: uint16 RGBA5551 at N64 scale, its top left at (x, y) on the 320x240 screen; clipped to it and
        padded to a multiple of 4 pixels wide (transparent), as the RDP loads 8-byte rows."""
        h, w = img.shape
        top, left = max(0, -y), max(0, -x)
        bottom, right = min(h, 240 - y), min(w, wide - x)
        if bottom <= top or right <= left:
            return
        img = img[top:bottom, left:right]
        x, y = x + left, y + top
        pad = (-img.shape[1]) % 4
        if pad:
            img = np.concatenate([img, np.zeros((img.shape[0], pad), np.uint16)], axis=1)
        self.records.append((role, x, y, img.shape[1], img.shape[0], len(self.pixels)))
        self.pixels += img.astype('>u2').tobytes()

    def place(self, role, sx, sy, img_rgba, opaque=False, size=None):
        """A piece of arcade art at arcade (sx, sy), scaled as the whole screen is (SX, SY)."""
        h, w = img_rgba.shape[:2]
        if opaque and (sx, sy, w, h) == (0, 0, 496, 384):
            self.part(role, 0, 0, reduce(img_rgba, True, (320, 240)))
            return
        size = size or (max(1, round(w * SX)), max(1, round(h * SY)))
        self.part(role, int(round(sx * SX)), int(round(sy * SY)), reduce(img_rgba, opaque, size))

    def overlay(self, role, layer):
        """A mostly empty layer: bands of BAND rows, each cut where GAP columns are empty."""
        small = reduce(layer[:384, :496], False, (320, 240))
        y0 = 0
        for top in range(0, small.shape[0], BAND):
            band = small[top:top + BAND]
            used = np.nonzero((band & 1).any(axis=0))[0]
            if not len(used):
                continue
            runs, start, last = [], used[0], used[0]
            for c in used[1:]:
                if c - last > GAP:
                    runs.append((start, last))
                    start = c
                last = c
            runs.append((start, last))
            for a, b in runs:
                piece = band[:, a:b + 1]
                rows = np.nonzero((piece & 1).any(axis=1))[0]
                self.part(role, a, y0 + top + rows[0], piece[rows[0]:rows[-1] + 1])


def main():
    if len(sys.argv) != 5:
        sys.exit(__doc__)
    rte, advanced, expert, out_path = sys.argv[1:]
    out = Out()
    for screen in ('course', 'transmission', 'gentlemen'):
        d = os.path.join(rte, screen)
        back = rgba(os.path.join(d, 'layer_2.tga'))[:384]
        if screen == 'course':
            # The menus scroll it round and round (game_settings.c menu_back). The arcade's layer is 512 across, its last 16
            # columns never seen and empty: the checkers go on in them (64 columns a turn), so that the ends meet.
            back = back.copy()
            back[:, 496:512] = back[:, 432:448]
            back[64:320, 496:512] = back[64:320, :1]   # the logo's rows
            out.part(LAYER_ROLES[screen, 2], 0, 0, np.concatenate([reduce(back[:, :496], True, (320, 240)),
                                                                   reduce(back[:, 496:512], True, (12, 240))], axis=1), wide=332)
        else:
            out.place(LAYER_ROLES[screen, 2], 0, 0, back[:, :496], opaque=True)
        out.overlay(LAYER_ROLES[screen, 0], rgba(os.path.join(d, 'layer_0.tga')))
        sprites = os.path.join(d, 'sprites.txt')
        if os.path.isfile(sprites):
            seen = set()
            for role, x, y, w, h, name in table(sprites):
                if int(role) in seen:   # the digits are in both screens' exports
                    continue
                seen.add(int(role))
                out.place(int(role), int(x), int(y), rgba(os.path.join(d, name)))
    anchors = []
    for screen, role in (('course', 8), ('transmission', 9)):
        x, y, w, h, cx, cy, name = table(os.path.join(rte, screen, 'frame.txt'))[0]
        ring = rgba(os.path.join(rte, screen, name)).copy()
        half = ring.shape[1] // 2   # its right half from its left: the CAR SELECT in front of it cut its letters out there
        ring[:, -half:] = ring[:, half - 1::-1]
        out.place(role, int(x), int(y), ring)
        anchors += [int(cx), int(cy)]
    # The maps: lit from the run whose cursor was on the slot, dim from another run.
    lit = {0: os.path.join(rte, 'course'), 1: os.path.join(advanced, 'course_cursor1'),
           2: os.path.join(expert, 'course_cursor2')}
    dim = {0: lit[1], 1: lit[0], 2: lit[0]}
    for slot in range(3):
        for state, source in ((1, lit[slot]), (0, dim[slot])):
            rows = {int(r[0]): r for r in table(os.path.join(source, 'maps.txt'))}
            s, shown, x, y, w, h, name = rows[slot]
            if int(shown) != state:
                sys.exit('map %d: %s does not show it %s' % (slot, source, 'lit' if state else 'dim'))
            image = rgba(os.path.join(source, name))
            out.place(56 + 2 * slot + state, int(x), int(y), image, opaque=True)
            if state:   # the transmission screen's small map: the lit map scaled into its box
                bx, by, bw, bh, course = map(int, table(os.path.join(rte, 'transmission', 'small_map.txt'))[0])
                out.place(52 + slot, bx, by, image, opaque=True,
                          size=(int(round(bw * SX)), int(round(bh * SY))))
    size = write_t2d(out_path, out.records, anchors, out.pixels)
    print('select: %d parts, %d KiB' % (len(out.records), size // 1024))


if __name__ == '__main__':
    main()
