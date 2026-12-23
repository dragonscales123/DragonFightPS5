#!/usr/bin/env python3
"""DragonFight's title images for the console's sce_sys: icon0.png and pic0.dds / pic1.dds.

    make_title_images.py ICON.png BACKGROUND.png OUTDIR

- icon0.png: 512 x 512 PNG.
- pic0.dds, pic1.dds (the same picture): 3840 x 2160, DDS with a DX10 header, BC7_UNORM,
  one level, straight alpha, flags 0xA1007, depth 1, mip count 1, miscFlags2 1: the format
  the PS5 Vulkan Template's title-packaging notes give as the one the console shows.
- OUTDIR/pic_check.png: the DDS decoded back, to see what the console will show.

The BC7 encoder is written here: mode 6 only (one subset, RGBA endpoints of 7 bits and a
p-bit each, a 4-bit index a pixel), endpoints from each block's principal axis. Alpha is 255.
"""
import struct
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageFilter

W, H = 3840, 2160
WEIGHTS = np.array([0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64], dtype=np.int64)


def dds_header():
    flags = 0x1 | 0x2 | 0x4 | 0x1000 | 0x20000 | 0x80000           # = 0xA1007
    h = struct.pack("<4sIIIIIII", b"DDS ", 124, flags, H, W, W * H, 1, 1)   # pitch/linear size, depth 1, mips 1
    h += b"\0" * 44
    h += struct.pack("<II4sIIIII", 32, 0x4, b"DX10", 0, 0, 0, 0, 0)          # pixel format: FourCC DX10
    h += struct.pack("<IIIII", 0x1000, 0, 0, 0, 0)                          # caps: texture
    h += struct.pack("<IIIII", 98, 3, 0, 1, 1)                              # BC7_UNORM, 2D, misc 0, array 1, straight alpha
    assert len(h) == 148 and flags == 0xA1007
    return h


def encode_p1(blocks):
    """BC7 mode 6 with both p-bits 1 (alpha stays 255): (N,16) uint8."""
    px = blocks.astype(np.float64)
    mean = px.mean(1, keepdims=True)
    d = px - mean
    cov = np.einsum("nki,nkj->nij", d, d)
    axis = np.ones((len(px), 3)) / np.sqrt(3)
    for _ in range(8):
        axis = np.einsum("nij,nj->ni", cov, axis)
        axis /= np.linalg.norm(axis, axis=1, keepdims=True) + 1e-9
    t = np.einsum("nki,ni->nk", d, axis)
    e0 = np.clip(mean[:, 0] + axis * t.min(1, keepdims=True), 0, 255)
    e1 = np.clip(mean[:, 0] + axis * t.max(1, keepdims=True), 0, 255)
    q0 = np.clip(np.round((e0 - 1) / 2), 0, 127).astype(np.int64)
    q1 = np.clip(np.round((e1 - 1) / 2), 0, 127).astype(np.int64)
    c0, c1 = q0 * 2 + 1, q1 * 2 + 1
    pal = ((64 - WEIGHTS)[None, :, None] * c0[:, None, :] + WEIGHTS[None, :, None] * c1[:, None, :] + 32) >> 6
    dist = ((blocks[:, :, None, :].astype(np.int64) - pal[:, None, :, :]) ** 2).sum(-1)
    idx = dist.argmin(-1)
    swap = idx[:, 0] >= 8
    q0, q1 = np.where(swap[:, None], q1, q0), np.where(swap[:, None], q0, q1)
    idx = np.where(swap[:, None], 15 - idx, idx)
    n = len(px)
    lo = np.zeros(n, dtype=np.uint64)
    hi = np.zeros(n, dtype=np.uint64)
    pos = 0

    def put(v, bits):
        nonlocal pos, lo, hi
        v = v.astype(np.uint64) & np.uint64((1 << bits) - 1)
        for b in range(bits):                 # bit by bit: simple and exact across the 64-bit seam
            bit = (v >> np.uint64(b)) & np.uint64(1)
            if pos < 64:
                lo |= bit << np.uint64(pos)
            else:
                hi |= bit << np.uint64(pos - 64)
            pos += 1

    put(np.full(n, 1 << 6), 7)                # mode 6
    for ch in range(3):
        put(q0[:, ch], 7)
        put(q1[:, ch], 7)
    put(np.full(n, 127), 7)                   # A0
    put(np.full(n, 127), 7)                   # A1
    put(np.ones(n), 1)                        # P0
    put(np.ones(n), 1)                        # P1
    put(idx[:, 0], 3)                         # the anchor index, its top bit implied 0
    for k in range(1, 16):
        put(idx[:, k], 4)
    assert pos == 128
    out = np.zeros((n, 16), dtype=np.uint8)
    for b in range(8):
        out[:, b] = ((lo >> np.uint64(8 * b)) & np.uint64(255)).astype(np.uint8)
        out[:, 8 + b] = ((hi >> np.uint64(8 * b)) & np.uint64(255)).astype(np.uint8)
    return out


def decode_mode6(data):
    """Decode mode 6 blocks (N,16) back to (N,16,3), to check the encoder."""
    b = data.astype(np.uint64)
    lo = np.zeros(len(b), dtype=np.uint64)
    hi = np.zeros(len(b), dtype=np.uint64)
    for k in range(8):
        lo |= b[:, k] << np.uint64(8 * k)
        hi |= b[:, 8 + k] << np.uint64(8 * k)
    pos = 0

    def get(bits):
        nonlocal pos
        v = np.zeros(len(b), dtype=np.int64)
        for i in range(bits):
            src = (lo >> np.uint64(pos)) if pos < 64 else (hi >> np.uint64(pos - 64))
            v |= ((src & np.uint64(1)).astype(np.int64)) << i
            pos += 1
        return v

    mode = get(7)
    assert (mode == 64).all(), "not mode 6"
    q = [get(7) for _ in range(8)]                     # R0 R1 G0 G1 B0 B1 A0 A1
    p0, p1 = get(1), get(1)
    idx = [get(3)] + [get(4) for _ in range(15)]
    c0 = np.stack([q[0], q[2], q[4]], 1) * 2 + p0[:, None]
    c1 = np.stack([q[1], q[3], q[5]], 1) * 2 + p1[:, None]
    w = WEIGHTS[np.stack(idx, 1)]
    return ((64 - w)[:, :, None] * c0[:, None, :] + w[:, :, None] * c1[:, None, :] + 32) >> 6


def main():
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    icon, bg, out = Path(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[3])
    out.mkdir(parents=True, exist_ok=True)
    Image.open(icon).convert("RGB").resize((512, 512), Image.LANCZOS).save(out / "icon0.png")

    img = Image.open(bg).convert("RGB")
    w, h = img.size
    tw, th = (w, round(w * 9 / 16)) if w * 9 <= h * 16 else (round(h * 16 / 9), h)   # 16:9, centred
    l, t = (w - tw) // 2, (h - th) // 2
    img = img.crop((l, t, l + tw, t + th)).resize((W, H), Image.LANCZOS)
    img = img.filter(ImageFilter.UnsharpMask(radius=2, percent=60, threshold=2))
    rgb = np.asarray(img, dtype=np.uint8)
    blocks = rgb.reshape(H // 4, 4, W // 4, 4, 3).transpose(0, 2, 1, 3, 4).reshape(-1, 16, 3)
    enc = np.concatenate([encode_p1(blocks[i:i + 32768]) for i in range(0, len(blocks), 32768)])
    data = dds_header() + enc.tobytes()
    assert len(data) == 148 + W * H
    for n in ("pic0.dds", "pic1.dds"):
        (out / n).write_bytes(data)
    dec = np.concatenate([decode_mode6(enc[i:i + 32768]) for i in range(0, len(enc), 32768)])
    back = dec.reshape(H // 4, W // 4, 4, 4, 3).transpose(0, 2, 1, 3, 4).reshape(H, W, 3).clip(0, 255).astype(np.uint8)
    Image.fromarray(back).save(out / "pic_check.png")
    mse = ((back.astype(np.float64) - rgb) ** 2).mean()
    print(f"icon0.png 512x512; pic0.dds and pic1.dds {len(data)} bytes; decoded back: PSNR {10 * np.log10(255 ** 2 / mse):.1f} dB")


if __name__ == "__main__":
    main()
