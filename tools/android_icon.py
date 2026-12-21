#!/usr/bin/env python3
"""Draws silver's Android launcher icon: a silver disc on dark blue, no
game art. Writes platforms/android/res (legacy and adaptive icons for
every density) with no library beyond Python's own.

    python3 tools/android_icon.py [res folder]
"""
import math
import os
import struct
import sys
import zlib

DENSITIES = {"mdpi": 48, "hdpi": 72, "xhdpi": 96, "xxhdpi": 144, "xxxhdpi": 192}
ADAPTIVE = 108 / 48          # an adaptive layer is 108 dp for a 48 dp icon
BACK = (18, 24, 48)          # dark blue
ADAPTIVE_XML = """<?xml version="1.0" encoding="utf-8"?>
<!-- Made by tools/android_icon.py. -->
<adaptive-icon xmlns:android="http://schemas.android.com/apk/res/android">
    <background android:drawable="@mipmap/ic_launcher_background" />
    <foreground android:drawable="@mipmap/ic_launcher_foreground" />
</adaptive-icon>
"""


def png(path, size, pixel):
    rows = b"".join(b"\0" + b"".join(bytes(pixel(x, y, size)) for x in range(size))
                    for y in range(size))

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b""))


def disc(x, y, size, radius):
    """The silver disc, lit from the top left, with a ring; RGBA or None."""
    c = (size - 1) / 2
    dx, dy = (x - c) / (size / 2), (y - c) / (size / 2)
    d = math.hypot(dx, dy) / radius
    if d > 1:
        return None
    light = 0.55 + 0.45 * max(0.0, 1 - math.hypot(dx / radius + 0.35, dy / radius + 0.35))
    if 0.78 < d < 0.86:
        light *= 0.6
    v = int(255 * min(1.0, light))
    a = int(255 * min(1.0, (1 - d) * size * radius / 2))
    return (v, v, min(255, v + 12), a)


def over(fg, back):
    if fg is None:
        return back + (255,)
    a = fg[3] / 255
    return tuple(int(fg[i] * a + back[i] * (1 - a)) for i in range(3)) + (255,)


def main():
    res = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), "..", "platforms", "android", "res")
    for name, size in DENSITIES.items():
        folder = os.path.join(res, "mipmap-" + name)
        os.makedirs(folder, exist_ok=True)
        square = lambda x, y, s: over(disc(x, y, s, 0.72), BACK)
        def round_(x, y, s):
            c = (s - 1) / 2
            return square(x, y, s) if math.hypot(x - c, y - c) <= s / 2 else (0, 0, 0, 0)
        big = round(size * ADAPTIVE)
        png(os.path.join(folder, "ic_launcher.png"), size, square)
        png(os.path.join(folder, "ic_launcher_round.png"), size, round_)
        png(os.path.join(folder, "ic_launcher_background.png"), big, lambda x, y, s: BACK + (255,))
        png(os.path.join(folder, "ic_launcher_foreground.png"), big,
            lambda x, y, s: disc(x, y, s, 0.42) or (0, 0, 0, 0))
    folder = os.path.join(res, "mipmap-anydpi-v26")
    os.makedirs(folder, exist_ok=True)
    for name in ("ic_launcher.xml", "ic_launcher_round.xml"):
        with open(os.path.join(folder, name), "w") as f:
            f.write(ADAPTIVE_XML)


if __name__ == "__main__":
    main()
