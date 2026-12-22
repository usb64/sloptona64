#!/usr/bin/env python3
"""The results screen and the podium's 2D screen, for the N64.

    convert_results.py IMAGES POST_DIR OUT.t2d
    convert_results.py --finish POST_DIR OUT.t2d     (GOAL, from POST_DIR/finish-models)

IMAGES: the daytona93 program images (program.bin, main_data.bin). POST_DIR holds, from upstream's m2segment:
result-colours.txt (--export-result-label-colors), name-colours.txt (--export-name-label-colors),
podium-photo/ (--export-native-objects of list 288cb94) and result-models/ (--export-native-result-models).

The art is read by upstream's own tools (platform/dreamcast-native/tools): prepare_result_labels.extract for the
result labels (RESULTS, total time, best lap, the 42 rank layouts, the time font), prepare_podium_screen for the
podium screen (the background block, the staff photo, the SEGA and AM2 logos, PRESENTED BY, the banner), each
coloured by the arcade's own palette exports, then reduced to the N64's scale as the title is.

Output: a T2D1 file (tools/scene/convert_title.py). Roles: 1 background, 2 photo (at its final size, turned as
the arcade draws it), 3 SEGA, 4 AM2, 5 PRESENTED BY, 6 the banner; 8+i the fixed labels; 16+3*rank+j the rank
blocks; 144+(code-0x20) the time font's glyphs; 176+part the GAME OVER letters' 32x32 textures (unscaled: they
are drawn as 3D quads). Screen parts are placed on the 320x240 screen; labels and glyphs relative to their
draw place (x, y in N64 pixels from the arcade's tile offset, which the game scales). Data: the label draw
places, 8 x (x, y) in arcade pixels. ROM-derived: keep under build/.
"""
import os
import struct
import sys

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(1, os.path.join(HERE, '..', '..', 'extern', 'daytona-arcade-recomp', 'platform', 'dreamcast-native',
                                'tools'))
from convert_title import CROP, FG, FG_X, FG_Y, K, fit_screen, reduce, write_t2d  # noqa: E402
import prepare_podium_screen as podium  # noqa: E402
from prepare_result_labels import extract  # noqa: E402


def rgba_of(w, h, pixels):
    """0xAARRGGBB ints (0: transparent) -> h x w x 4 uint8."""
    a = np.array(pixels, np.uint32).reshape(h, w)
    out = np.stack([(a >> 16) & 255, (a >> 8) & 255, a & 255, np.where(a >> 24, 255, 0)], -1)
    return out.astype(np.uint8)


class Out:
    def __init__(self, fit=False):
        """fit: the art fitted whole into the title-safe area as the title is (FG), not at the race's scale and crop."""
        self.records, self.pixels = [], b''
        self.k = FG if fit else K
        self.x0, self.y0 = (FG_X, FG_Y) if fit else (0, -CROP)
        self.fit = fit

    def raw(self, role, x, y, img):
        pad = (-img.shape[1]) % 4
        if pad:
            img = np.concatenate([img, np.zeros((img.shape[0], pad), np.uint16)], axis=1)
        self.records.append((role, x, y, img.shape[1], img.shape[0], len(self.pixels)))
        self.pixels += img.astype('>u2').tobytes()

    def screen(self, role, sx, sy, rgba, opaque=False):
        """Placed on the screen at arcade (sx, sy), clipped to it."""
        h, w = rgba.shape[:2]
        if self.fit and opaque and (sx, sy, w, h) == (0, 0, 496, 384):
            self.raw(role, 0, 0, fit_screen(rgba))
            return
        img = reduce(rgba, opaque, (max(1, round(w * self.k)), max(1, round(h * self.k))))
        x, y = int(round(self.x0 + sx * self.k)), int(round(self.y0 + sy * self.k))
        top, left = max(0, -y), max(0, -x)
        bottom, right = min(img.shape[0], 240 - y), min(img.shape[1], 320 - x)
        if bottom > top and right > left:
            self.raw(role, x + left, y + top, img[top:bottom, left:right])

    def relative(self, role, rgba):
        """Drawn at a place the game computes: the inked rectangle, its offset in N64 pixels."""
        ink = np.nonzero(rgba[..., 3])
        if not len(ink[0]):
            return
        y0, y1, x0, x1 = ink[0].min(), ink[0].max() + 1, ink[1].min(), ink[1].max() + 1
        img = reduce(rgba[y0:y1, x0:x1], False, (max(1, round((x1 - x0) * self.k)), max(1, round((y1 - y0) * self.k))))
        self.raw(role, int(round(x0 * self.k)), int(round(y0 * self.k)), img)


def letter_textures(models_dir, order):
    """The 32x32 textures of a set of one-quad models (the export's materials), in `order` (model addresses),
    turned as the models map them (screen x along the texture's rows), as RGBA5551."""
    materials = os.path.join(models_dir, 'materials')
    by_header = {}
    for line in open(os.path.join(materials, 'materials.txt')):
        f = line.split()
        if f and not line.startswith('#'):
            by_header.setdefault(tuple(int(v) for v in f[4:8]), f[0])
    mesh_of = {}
    for line in open(os.path.join(models_dir, 'instances.txt')):
        f = line.split()
        if f and not line.startswith('#'):
            mesh_of[int(f[1])] = int(f[0])
    out = []
    for address in order:
        face = [l.split() for l in open(os.path.join(models_dir, 'mesh_%d.txt' % mesh_of[address]))
                if l.startswith('face')][0]
        tex = by_header[tuple(int(v) for v in face[3:7])]
        a = np.asarray(Image.open(os.path.join(materials, tex)).convert('RGBA')).astype(np.uint16)
        img = ((a[..., 0] >> 3) << 11) | ((a[..., 1] >> 3) << 6) | ((a[..., 2] >> 3) << 1) | (a[..., 3] > 127)
        out.append(img.T.astype(np.uint16))
    return out


def colours(path, header):
    rows = [l.split() for l in open(path).read().splitlines() if l and not l.startswith('#')]
    if len(rows) != 4096 or not open(path).readline().startswith(header):
        sys.exit('%s: not the expected m2segment colour export' % path)
    return [int(r[2]) for r in rows]


def finish(post, out_path):
    """GOAL: the finish's four letters (--export-native-finish-models), in upstream's part order
    (code/render/ui/finish_render.c, models[]), roles 0..3."""
    out = Out()
    for part, img in enumerate(letter_textures(os.path.join(post, 'finish-models'),
                                               [9263988, 9264030, 9263967, 9264009])):
        out.raw(part, 0, 0, img)
    write_t2d(out_path, out.records, [], out.pixels)


def main():
    if len(sys.argv) == 4 and sys.argv[1] == '--finish':
        finish(sys.argv[2], sys.argv[3])
        return
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    images, post, out_path = sys.argv[1:]
    program = open(os.path.join(images, 'program.bin'), 'rb').read()
    main_data = open(os.path.join(images, 'main_data.bin'), 'rb').read()
    out = Out()

    # The podium screen (prepare_podium_screen.main's parts and places).
    _, chars, _, _ = extract(program, main_data, True)
    cols = podium.colours(os.path.join(post, 'name-colours.txt'))
    w, h, pixels = podium.block(main_data, chars, cols, podium.BACKGROUND)
    out.screen(1, 0, 0, rgba_of(w, h, pixels)[:384, :496], opaque=True)
    w, h, pixels = podium.photo(_Path(post, "podium-photo"))
    photo = rgba_of(w, h, pixels).transpose(1, 0, 2)   # screen x along the texture's rows
    side = int(round(280 * 4 * 0.29 * K))
    small = reduce(photo, True, (side, side))
    out.raw(2, int(round(248 * K - side / 2)), int(round(196 * K - CROP - side / 2)), small)
    for role, address, place in ((3, podium.SEGA, (14 * 8, 32 * 8)), (4, podium.AM2, (34 * 8, 30 * 8)),
                                 (6, podium.BANNER, (16, 8))):
        w, h, pixels = podium.block(main_data, chars, cols, address)
        out.screen(role, place[0], place[1], rgba_of(w, h, pixels))
    w, h, pixels, _ = podium.text(program, chars, cols)
    tx, ty = podium.place(podium.TEXT_PLACE)
    out.screen(5, tx, ty, rgba_of(w, h, pixels))

    # The result labels (prepare_result_labels.pack's colouring, render_header's tables).
    assets, _, palette, meta = extract(program, main_data, False)
    rcols = colours(os.path.join(post, 'result-colours.txt'), '# shared5454 palette')

    def asset_rgba(name):
        a = assets[name]
        if 'pens' not in a:
            sys.exit('result label %s: unresolved art' % name)
        return rgba_of(a['width'], a['height'], [rcols[p] | 0xff000000 if p else 0 for p in a['pens']])

    for i, name in enumerate(meta['fixed'][:3]):
        out.relative(8 + i, asset_rgba(name))
    for rank, row in enumerate(meta['ranks']):
        for j, name in enumerate(row):
            if name:
                out.relative(16 + 3 * rank + j, asset_rgba(name))
    for code in (0x20, 0x22, 0x27, *range(0x30, 0x3a)):
        out.relative(144 + code - 0x20, asset_rgba('glyph-%02x' % code))

    # GAME OVER: the eight letters, in upstream's part order (code/render/ui/result_render.c, models[]).
    for part, img in enumerate(letter_textures(os.path.join(post, 'result-models'),
                                               [9263862, 9263799, 9263883, 9263820, 9263904, 9263946, 9263841,
                                                9263925])):
        out.raw(176 + part, 0, 0, img)

    places = []
    for offset in meta['normal_offsets']:
        places += [((offset >> 1) & 63) * 8, (offset >> 7) * 8]
    size = write_t2d(out_path, out.records, places, out.pixels)
    # The banner alone, for the victory lap (podium.t2d beside the results).
    alone = Out()
    w, h, pixels = podium.block(main_data, chars, cols, podium.BANNER)
    alone.screen(6, 16, 8, rgba_of(w, h, pixels))
    write_t2d(os.path.join(os.path.dirname(out_path), 'podium.t2d'), alone.records, [], alone.pixels)
    print('results: %d parts, %d KiB' % (len(out.records), size // 1024))


class _Path:
    """The pathlib-like object prepare_podium_screen.photo expects (export / 'name')."""
    def __init__(self, *parts):
        self.path = os.path.join(*parts)

    def __truediv__(self, name):
        return _Path(self.path, name)

    def read_text(self):
        return open(self.path).read()

    def read_bytes(self):
        return open(self.path, 'rb').read()


if __name__ == '__main__':
    main()
