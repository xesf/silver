#!/usr/bin/env python3
"""Draws the program's icons for every platform but Android (which has
tools/android_icon.py): the same silver disc on dark blue, no game art.
No library beyond Python's own.

    python3 tools/icons.py      writes platforms/{windows,macos,ios,vita,psp,web}
"""
import math
import os
import struct
import zlib

from android_icon import BACK, disc, over, png

HERE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "platforms")


def square(x, y, s):
    return over(disc(x, y, s, 0.72), BACK)


def rounded(x, y, s):
    """macOS's shape: a rounded square with a margin."""
    m, r, c = s * 0.09, s * 0.2, (s - 1) / 2
    dx, dy = abs(x - c) - (s / 2 - m - r), abs(y - c) - (s / 2 - m - r)
    d = math.hypot(max(dx, 0), max(dy, 0))
    return square(x, y, s) if d <= r else (0, 0, 0, 0)


def data_of(size, pixel):
    path = os.path.join(HERE, "icon.tmp")
    png(path, size, pixel)
    with open(path, "rb") as f:
        data = f.read()
    os.remove(path)
    return data


def write(name, data):
    path = os.path.join(HERE, name)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(data)


def ico(name, sizes):
    images = [data_of(s, square) for s in sizes]
    at, head = 6 + 16 * len(sizes), struct.pack("<HHH", 0, 1, len(sizes))
    for s, image in zip(sizes, images):
        head += struct.pack("<BBBBHHII", s % 256, s % 256, 0, 0, 1, 32, len(image), at)
        at += len(image)
    write(name, head + b"".join(images))


def icns(name):
    body = b""
    for kind, s in ((b"ic11", 32), (b"ic12", 64), (b"ic07", 128), (b"ic08", 256), (b"ic09", 512)):
        image = data_of(s, rounded)
        body += kind + struct.pack(">I", len(image) + 8) + image
    write(name, b"icns" + struct.pack(">I", len(body) + 8) + body)


def indexed(name, width, height, disc_size, x0, y0):
    """An 8 bit PNG with a palette, as the Vita's LiveArea wants: the back
    and 255 greys."""
    palette = bytes(BACK) + b"".join(bytes((v, v, min(255, v + 12))) for v in range(1, 256))
    rows = b""
    for y in range(height):
        row = bytearray(width)
        for x in range(width):
            c = disc(x - x0, y - y0, disc_size, 0.72) if 0 <= x - x0 < disc_size and 0 <= y - y0 < disc_size else None
            if c is not None and c[3] > 127:
                row[x] = max(1, c[0])
        rows += b"\0" + bytes(row)

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    write(name, b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 3, 0, 0, 0))
          + chunk(b"PLTE", palette) + chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b""))


def wide(name, width, height):
    """The PSP's icon, 144 x 80, true colour."""
    def pixel(x, y):
        return over(disc(x - (width - height) // 2, y, height, 0.8), BACK)[:3]
    rows = b"".join(b"\0" + b"".join(bytes(pixel(x, y)) for x in range(width)) for y in range(height))

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    write(name, b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))
          + chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b""))


def main():
    ico("windows/silver.ico", (16, 32, 48, 64, 256))
    icns("macos/silver.icns")
    for name, size in (("Icon60x60@2x", 120), ("Icon60x60@3x", 180), ("Icon76x76@2x~ipad", 152),
                       ("Icon83.5x83.5@2x~ipad", 167)):
        write("ios/%s.png" % name, data_of(size, square))
    indexed("vita/sce_sys/icon0.png", 128, 128, 128, 0, 0)
    indexed("vita/sce_sys/bg.png", 840, 500, 420, 60, 40)
    indexed("vita/sce_sys/startup.png", 280, 158, 158, 61, 0)
    wide("psp/ICON0.PNG", 144, 80)
    write("web/icon.png", data_of(192, square))


if __name__ == "__main__":
    main()
