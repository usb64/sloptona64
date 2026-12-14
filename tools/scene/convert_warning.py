#!/usr/bin/env python3
"""USA's warning screen after the title (phase 11, 320 frames on a board whose COUNTRY is USA), for the N64.

    convert_warning.py FRAME.rgb OUT.t2d

FRAME.rgb: one frame of it, `m2segment ROM N --nvram USA_NVRAM --dump-frames DIR N N 1` (496x384, 4 bytes a
pixel: blue, green, red, pad). It is a still screen, so the frame is the art: fitted whole into the title-safe area
as the title is (convert_title.py fit_screen) and stored as one opaque T2D1 part (role 0) of 320x240.
ROM-derived: keep under build/.
"""
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from convert_title import fit_screen, write_t2d  # noqa: E402


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    frame = np.fromfile(sys.argv[1], np.uint8)
    if frame.size != 496 * 384 * 4:
        sys.exit("%s: not a 496x384 frame" % sys.argv[1])
    bgr = frame.reshape(384, 496, 4)
    rgba = np.dstack([bgr[..., 2], bgr[..., 1], bgr[..., 0], np.full((384, 496), 255, np.uint8)])
    screen = fit_screen(rgba)
    assert screen.shape == (240, 320)
    size = write_t2d(sys.argv[2], [(0, 0, 0, 320, 240, 0)], [], screen.astype(">u2").tobytes())
    print("warning: %d KiB" % (size // 1024))


if __name__ == "__main__":
    main()
