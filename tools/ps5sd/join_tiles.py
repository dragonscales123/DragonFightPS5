#!/usr/bin/env python3
"""Join the tiles of ps5sd_upscale.py into one picture.

    join_tiles.py PICTURE TILES_DIR MODE OUT.png

Each tile takes its broad colours from the enlarged original (the model shifts them a little from tile to tile)
and keeps its own detail; the overlaps are cross-faded.
"""
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageFilter

from ps5sd_upscale import COLS, ROWS, TH, TW, spots


def low(im):
    """Broad colours only: a wide blur, done at 1/8 size."""
    s = im.resize((im.width // 8, im.height // 8), Image.BOX).filter(ImageFilter.GaussianBlur(8))
    return np.asarray(s.resize(im.size, Image.BICUBIC), np.float32)


def ramp(n, a, b):
    """1 across the tile, fading over a pixels at the start and b at the end."""
    w = np.ones(n, np.float32)
    if a: w[:a] = (np.arange(a) + .5) / a
    if b: w[-b:] = ((np.arange(b) + .5) / b)[::-1]
    return w


def main():
    pic, tiles, mode, out = Path(sys.argv[1]), Path(sys.argv[2]), sys.argv[3], sys.argv[4]
    im = Image.open(pic).convert("RGB")
    im = im.resize((im.width * 2, im.height * 2), Image.LANCZOS)
    W, H = im.size
    pos = spots(W, H)
    ox, oy = pos[0][0] + TW - pos[1][0], pos[0][1] + TH - pos[COLS][1]
    acc, wsum = np.zeros((H, W, 3), np.float32), np.zeros((H, W, 1), np.float32)
    for n, (x, y) in enumerate(pos):
        r, c = divmod(n, COLS)
        t = Image.open(tiles / f"tile_{mode}_{n}.png").convert("RGB")
        px = np.asarray(t, np.float32) - low(t) + low(im.crop((x, y, x + TW, y + TH)))
        w = ramp(TH, oy if r else 0, oy if r < ROWS - 1 else 0)[:, None, None] * ramp(TW, ox if c else 0, ox if c < COLS - 1 else 0)[None, :, None]
        acc[y:y + TH, x:x + TW] += px * w
        wsum[y:y + TH, x:x + TW] += w
    Image.fromarray(np.clip(acc / wsum + .5, 0, 255).astype(np.uint8)).save(out)


if __name__ == "__main__":
    main()
