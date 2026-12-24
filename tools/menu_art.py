#!/usr/bin/env python3
"""The options menu's own pictures (no ROM data).

    menu_art.py pad OUT.t2d          the controller of the CHANGE CONTROLS screen (game/controls.c), drawn here
    menu_art.py cat IN.png OUT.t2d   the cube's picture (game/sound_test.c): 81x81 texels
    menu_art.py pad OUT.png          to look at it, every button lit in turn

OUT.t2d: T2D1 (tools/scene/convert_title.py). The controller: part 0 the picture, parts 1 to 14 each button's piece of
it again, lit, in game/controls.c's order (BTN_A...), part 15 the stick's.
"""
import os
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "scene"))
from convert_title import reduce, write_t2d  # noqa: E402

W, H, AT_X, AT_Y, S = 140, 134, 90, 36, 6   # its size and place on the 320x240 screen; drawn S times as large
# The outlines and centres below are in the units of a front view 256 wide, the controller's middle at x = 127.5.
UNIT, MIDDLE, TOP = 0.75, 127.5, 7.0
YELLOW, RED, GREEN, BLUE = (246, 190, 20), (214, 32, 40), (10, 138, 92), (20, 66, 172)
D_PAD = (70, 63)
BUTTONS = {   # centre, radius, colour
    'A': ((175, 81), 7.6, BLUE), 'B': ((162, 68), 7.6, GREEN), 'START': ((127.5, 69), 7.2, RED),
    'CU': ((189, 46), 6.2, YELLOW), 'CD': ((189, 68), 6.2, YELLOW), 'CL': ((178, 57), 6.2, YELLOW), 'CR': ((200, 57), 6.2, YELLOW),
}
ORDER = ['A', 'B', 'Z', 'START', 'L', 'R', 'DU', 'DD', 'DL', 'DR', 'CU', 'CD', 'CL', 'CR', 'STICK']
# The left halves: the front with the middle grip, from its top down; the outer grip, behind it; the shoulder button's edge.
FRONT = [(112, 9), (99, 12.5), (91, 20), (80, 21.5), (66, 25), (54, 31), (46, 40), (41, 52), (40, 66), (42, 76), (48, 84), (56, 90),
         (66, 94.5), (76, 96), (88, 97), (96, 99.5), (100, 106), (103, 120), (108, 145), (114, 165), (120, 178)]
GRIP = [(42, 58), (37, 78), (35, 98), (36, 118), (39, 133), (44, 142.5), (51, 146), (57.5, 142.5), (62, 132), (67, 115), (73, 92), (66, 70)]
SHOULDER = [(90, 19), (78, 20.5), (66, 23.5), (57, 27.5), (51, 33)]
OUTLINE, LIT_EDGE, WHITE = (62, 62, 76), (255, 110, 0), (255, 255, 255)


def at(p):
    return ((p[0] - MIDDLE) * UNIT + W / 2) * S, ((p[1] - TOP) * UNIT + 1) * S


def mirrored(points):
    return [(2 * MIDDLE - x, y) for x, y in points]


def curve(points, closed=True):
    """Through the points, smoothly (Catmull-Rom), in pixels."""
    n, out = len(points), []
    for i in range(n if closed else n - 1):
        p = [np.array(points[(i + k) % n] if closed else points[min(max(i + k, 0), n - 1)], float) for k in (-1, 0, 1, 2)]
        for t in np.arange(8) / 8:
            out.append(at(0.5 * (2 * p[1] + (p[2] - p[0]) * t + (2 * p[0] - 5 * p[1] + 4 * p[2] - p[3]) * t ** 2 +
                                 (3 * p[1] - p[0] - 3 * p[2] + p[3]) * t ** 3)))
    return out if closed else out + [at(points[-1])]


def shell(out, points, top, bottom):
    """A moulded grey piece: rounded edges lit from above, darker to its foot (greys top to bottom)."""
    m = Image.new('L', out.size, 0)
    ImageDraw.Draw(m).polygon(curve(points), fill=255)
    height = np.asarray(m.filter(ImageFilter.GaussianBlur(2.6 * S)), np.float32)
    gy, gx = np.gradient(height)
    ys = np.nonzero(np.asarray(m))[0]
    fall = np.clip((np.arange(out.size[1]) - ys.min()) / (ys.max() - ys.min()), 0, 1)[:, None]
    grey = top + (bottom - top) * fall + np.clip((gy * 1.0 + gx * 0.35) * S * 1.5, -46, 34)
    rgba = np.stack([np.clip(grey * k, 0, 255) for k in (0.975, 0.98, 1.06)] + [np.asarray(m, np.float32)], axis=2).astype(np.uint8)
    rim = np.asarray(m.filter(ImageFilter.MinFilter(2 * (S * 5 // 6) + 1))) == 0
    rgba[rim, :3] = OUTLINE
    out.alpha_composite(Image.fromarray(rgba, 'RGBA'))


def draw(lit):
    """The whole picture, the button named `lit` white in an orange ring."""
    out = Image.new('RGBA', (W * S, H * S))
    u = UNIT * S   # a unit in pixels
    d = ImageDraw.Draw(out)
    for name, points in (('L', SHOULDER), ('R', mirrored(SHOULDER))):   # behind the front: a little more of them than one sees
        line = curve(points, False)
        d.line(line, fill=LIT_EDGE if name == lit else OUTLINE, width=int(8.4 * u), joint='curve')
        d.line(line, fill=WHITE if name == lit else (112, 112, 128), width=int(5.6 * u), joint='curve')
    shell(out, GRIP, 172, 146)
    shell(out, mirrored(GRIP), 172, 146)
    shell(out, FRONT + [(MIDDLE, 184)] + mirrored(FRONT)[::-1] + [(MIDDLE, 8)], 190, 158)

    def soft(paint, blur):
        """Something painted on a layer of its own, blurred, over the picture."""
        layer = Image.new('RGBA', out.size)
        paint(ImageDraw.Draw(layer))
        out.alpha_composite(layer.filter(ImageFilter.GaussianBlur(blur * S)))
    # the raised panel in the middle, its sides fading out downwards, and the name plate (no name on it)
    for side in (lambda p: p, mirrored):
        soft(lambda d: d.line([at(p) for p in side([(90, 20), (92, 30), (94, 42)])], fill=(120, 120, 140, 190), width=int(1.6 * u)), 0.5)
        soft(lambda d: d.polygon([at(p) for p in side([(88, 23), (91, 40), (70, 44), (58, 36), (68, 27)])], fill=(236, 236, 246, 110)), 1.6)
    d = ImageDraw.Draw(out)
    d.rounded_rectangle([*at((108, 24)), *at((147, 33))], 4.5 * u, outline=(136, 136, 154, 255), width=int(1.4 * u))

    def disc(c, r, fill, line=None, width=1.6):
        x, y = at(c)
        d.ellipse([x - r * u, y - r * u, x + r * u, y + r * u], fill=fill, outline=line, width=int(width * u))

    def arrow(c, dx, dy, size, ink):
        x, y = c
        d.polygon([at((x + dx * size, y + dy * size)), at((x - dx * size * .7 + dy * size, y - dy * size * .7 + dx * size)),
                   at((x - dx * size * .7 - dy * size, y - dy * size * .7 - dx * size))], fill=ink)
    # the cross in its dish
    disc(D_PAD, 18.5, (196, 196, 210), (150, 150, 168), 1.2)
    x, y = D_PAD
    for grow, ink in ((0, (26, 26, 32)), (-1.7, (92, 92, 104))):
        for w, h in ((15.5, 6.2), (6.2, 15.5)):
            d.rounded_rectangle([*at((x - w - grow, y - h - grow)), *at((x + w + grow, y + h + grow))], 1.5 * u, fill=ink)
    for name, dx, dy in (('DU', 0, -1), ('DD', 0, 1), ('DL', -1, 0), ('DR', 1, 0)):
        c = (x + dx * 9.6, y + dy * 9.6)
        if name == lit:
            d.rounded_rectangle([*at((c[0] - 6.6, c[1] - 6.6)), *at((c[0] + 6.6, c[1] + 6.6))], 1.5 * u, fill=WHITE, outline=LIT_EDGE, width=int(1.8 * u))
        arrow(c, dx, dy, 3.0, LIT_EDGE if name == lit else (40, 40, 48))
    # the stick: its dark well, the shaft's hole, the ringed cap
    c = (MIDDLE, 105)
    for k in range(12):
        g = 134 - k * 5
        disc((c[0], c[1] + k * 0.25), 19.5 - k * 0.7, (g, g, g + 10), (70, 70, 82) if not k else None)
    disc(c, 11.2, (26, 26, 32))
    chosen = lit == 'STICK'
    for r, g in ((9.2, 222), (7.0, 176), (5.6, 226), (3.6, 180), (2.2, 232)):
        disc(c, r, WHITE if chosen else (g, g, min(g + 12, 255)), LIT_EDGE if chosen and r in (9.2, 5.6) else None)
    # the face buttons: a dark rim, a dome lit from the upper left
    soft(lambda d: d.line([at(p) for p in ((189, 39), (207, 57), (189, 75), (171, 57), (189, 39))], fill=(130, 130, 148, 150), width=int(1.4 * u)), 0.3)
    d = ImageDraw.Draw(out)
    for name, (c, r, colour) in BUTTONS.items():
        if name == lit:
            disc(c, r + 1.2, WHITE, LIT_EDGE, 2.4)
            disc(c, r * 0.42, colour)
            continue
        disc(c, r + 0.7, tuple(v * 2 // 5 for v in colour))
        disc(c, r - 0.5, colour)
        disc((c[0] - r * .16, c[1] - r * .18), r * .66, tuple(v + (255 - v) // 5 for v in colour))
        disc((c[0] - r * .32, c[1] - r * .36), r * .24, tuple(v + (255 - v) * 3 // 5 for v in colour))
    if lit == 'Z':   # behind the middle grip: seen through it
        trigger = [(118, 134), (137, 134), (139, 146), (134, 160), (121, 160), (116, 146)]
        d.polygon(curve(trigger), fill=WHITE)
        d.line(curve(trigger + trigger[:1], False), fill=LIT_EDGE, width=int(2 * u), joint='curve')
        d.line([at(p) for p in ((123.5, 141), (131.5, 141), (123.5, 152), (131.5, 152))], fill=LIT_EDGE, width=int(2.2 * u), joint='curve')
    return np.asarray(out)


def pad_parts():
    plain = reduce(draw(None), False, (W, H))
    parts = [(0, 0, plain)]
    for name in ORDER:
        lit = reduce(draw(name), False, (W, H))
        ys, xs = np.nonzero(lit != plain)
        x0, y0, x1, y1 = xs.min() & ~3, ys.min(), xs.max() + 1, ys.max() + 1
        x1 += -(x1 - x0) % 4   # 8-byte rows
        parts.append((int(x0), int(y0), lit[y0:y1, x0:x1]))
    return parts


def write(out, parts, at):
    records, pixels = [], b''
    for role, (x, y, image) in enumerate(parts):
        records.append((role, at[0] + x, at[1] + y, image.shape[1], image.shape[0], len(pixels)))
        pixels += image.astype('>u2').tobytes()
    write_t2d(out, records, [], pixels)


def main():
    if len(sys.argv) == 3 and sys.argv[1] == 'pad':
        if sys.argv[2].endswith('.png'):
            sheet = Image.new('RGBA', (W * 4, H * 4), (40, 30, 60, 255))
            for i in range(16):
                p = Image.fromarray(draw(ORDER[i - 1] if i else None)).resize((W, H), Image.BOX)
                sheet.alpha_composite(p, (i % 4 * W, i // 4 * H))
            sheet.resize((W * 8, H * 8), 0).save(sys.argv[2])
        else:
            write(sys.argv[2], pad_parts(), (AT_X, AT_Y))
    elif len(sys.argv) == 4 and sys.argv[1] == 'cat':
        rgba = np.asarray(Image.open(sys.argv[2]).convert('RGBA'))
        if rgba.shape != (81, 81, 4):
            sys.exit('%s: not 81x81' % sys.argv[2])
        image = reduce(rgba, True, (81, 81))
        write(sys.argv[3], [(0, 0, np.pad(image, ((0, 0), (0, 3)), mode='edge'))], (0, 0))   # 8-byte rows
    else:
        sys.exit(__doc__)


main()
