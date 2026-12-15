#!/usr/bin/env python3
"""Turns the 128x64 PBM screens from ui_preview into PNGs that look like the Flipper Zero LCD
(amber backlight, dark pixels), scaled 4x, plus one contact sheet. Standard library only.

Usage: python tools/ui_preview/pbm_to_png.py <dir_with_pbm> <out_dir>
SPDX-License-Identifier: MIT
"""
import os
import struct
import sys
import zlib

BG = (255, 145, 31)    # amber backlight
FG = (40, 22, 8)       # dark brown pixels
GAP = (24, 14, 6)
SCALE = 4


def read_pbm(path):
    tok = open(path, "r", encoding="ascii").read().split()
    assert tok[0] == "P1"
    w, h = int(tok[1]), int(tok[2])
    bits = "".join(tok[3:])
    return w, h, [[bits[y * w + x] == "1" for x in range(w)] for y in range(h)]


def png(path, rows):
    h, w = len(rows), len(rows[0])
    raw = b"".join(b"\0" + bytes(c for px in row for c in px) for row in rows)

    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)
    data = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
    data += chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b"")
    open(path, "wb").write(data)


def lcd(px):
    out = []
    for row in px:
        line = []
        for on in row:
            line += [FG if on else BG] * SCALE
        for _ in range(SCALE):
            out.append(list(line))
    return out


def main():
    src, dst = sys.argv[1], sys.argv[2]
    os.makedirs(dst, exist_ok=True)
    names = sorted(f for f in os.listdir(src) if f.endswith(".pbm"))
    tiles = []
    for n in names:
        _, _, px = read_pbm(os.path.join(src, n))
        img = lcd(px)
        png(os.path.join(dst, n[:-4] + ".png"), img)
        tiles.append(img)
    # contact sheet: 3 columns, 8 px gaps
    cols, gap = 3, 8
    tw, th = len(tiles[0][0]), len(tiles[0])
    rows_n = (len(tiles) + cols - 1) // cols
    W = cols * tw + (cols + 1) * gap
    H = rows_n * th + (rows_n + 1) * gap
    sheet = [[GAP] * W for _ in range(H)]
    for i, t in enumerate(tiles):
        ox = gap + (i % cols) * (tw + gap)
        oy = gap + (i // cols) * (th + gap)
        for y in range(th):
            sheet[oy + y][ox:ox + tw] = t[y]
    png(os.path.join(dst, "_overview.png"), sheet)
    print("%d screens -> %s" % (len(names), dst))


if __name__ == "__main__":
    main()
