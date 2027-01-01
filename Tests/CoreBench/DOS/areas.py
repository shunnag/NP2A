"""Alternative G98 chart for the rectangle, arc and tile generators.

Copyright (c) 2027 shunnag. MIT licence (see LICENSE).
"""
from math import isqrt
import struct

ACROSS = (0, 1, 1, 1, 0, -1, -1, -1)
DOWN = (1, 1, 0, -1, -1, -1, 0, 1)


def compose(font):
    """Return a software reference panel and a sequence of real port writes."""
    pixels = bytearray(288 * 208)
    stream = bytearray()

    def dot(x, y, color, bit=1, replace=False):
        if not (0 <= x < 288 and 0 <= y < 208):
            raise ValueError(f"outside test panel at ({x}, {y})")
        if bit:
            pixels[288*y+x] |= color
        elif replace:
            pixels[288*y+x] &= ~color

    def issue(x, y, color, kind, numbers, pattern, zoom=None, replace=False):
        # Each command list has its own FIFO guard. Angles and coordinates
        # are independent of the cursor left by the previous list.
        for plane in range(3):
            if not (color & (1 << plane)):
                continue
            addr = (plane + 1)*0x4000 + (112+y)*40 + (336+x)//16
            stream.extend(struct.pack("<BBHB", 3, 0x49, addr, (x % 16) << 4))
            if zoom is not None:
                stream.extend((1, 0x46, zoom-1))
            stream.extend((len(pattern), 0x78))
            stream.extend(pattern)
            stream.extend((0, 0x20 if replace else 0x23, 1+2*len(numbers), 0x4c, kind))
            for value in numbers:
                stream.extend(struct.pack("<H", value & 0x3fff))
            stream.extend((0, 0x68 if zoom is not None else 0x6c, 0xff))

    def frame(x, y, a, b, color, direction=0, style=0xffff):
        # Parametrise the four sides. D and D2 exclude each far corner.
        issue(x, y, color, 0x40+direction, (3, a, b, -1, a), struct.pack("<H", style))
        u, v = ACROSS[direction], DOWN[direction]
        for i in range(2*(a+b)):
            j = i % (a+b)
            p, q = min(j, a), max(j-a, 0)
            if i >= a+b:
                p, q = a-p, b-q
            dot(x + p*u + q*v, y + p*v - q*u, color, style & (1 << (i % 16)))

    def ring(x, y, r, color, directions=range(8), inset=0):
        # Draw one octant per command. Choose a nearest integer point on
        # the circle for each tangent coordinate, with no table or DDA.
        dc = (isqrt(2*r*r) + 1) // 2
        for d in directions:
            sx = 1 if d < 4 else -1
            sy = -1 if 2 <= d <= 5 else 1
            horizontal = d in (1, 2, 5, 6)
            xx, yy = (x, y-sy*r) if horizontal else (x-sx*r, y)
            issue(xx, yy, color, 0x20+d, (dc, r-1, 2*(r-1), -1, inset), b"\xff\xff")
            for i in range(inset, dc+1):
                bent = r - (isqrt(4*(r*r-i*i)) + 1)//2
                a, b = (i, bent) if horizontal else (bent, i)
                dot(xx + sx*a, yy + sy*b, color)

    def tile(x, y, w, h, rows, color, zoom=1, d=2, slant=False, replace=False):
        # Input pattern rows are LSB-first in the initial direction.
        issue(x, y, color, (0x90 if slant else 0x10) + d, (h-1, w, w),
              bytes(rows[::-1]), zoom, replace)
        cross = (d + (1 if slant else 2)) % 8
        for j in range(h*zoom):
            for i in range(w*zoom):
                on = rows[(j//zoom) % 8] & (1 << ((i//zoom) % 8))
                dot(x+i*ACROSS[d]+j*ACROSS[cross], y+i*DOWN[d]+j*DOWN[cross],
                    color, on, replace)

    def label(x, y, text, color, zoom=1, replace=False):
        for i, c in enumerate(text):
            rows = [int(f"{b:05b}"[::-1], 2) for b in bytes.fromhex(font[c])]
            tile(x + i*zoom*6, y+7*zoom-1, 5, 7, rows[::-1]+[0], color, zoom, replace=replace)

    frame(1, 1, 205, 285, 5)
    frame(282, 202, 197, 277, 1, 4, 0xff0f)
    for x in (30, 256):
        for y, col in ((31, 5), (176, 3)):
            frame(x-20, y, 20, 20, col, 1)
            frame(x-15, y, 15, 15, 1, 1)
            ring(x, y, 8, 6, inset=1)
            ring(x, y, 4, 7)
        # Star motifs at several angles. A 13 x 10 tile repeats on
        # both axes. The slanted pair crosses 16-bit word boundaries.
        rows = [0x18, 0x3c, 0x7e, 0xff, 0x7e, 0x3c, 0x18, 0x00]
        tile(x-12, 83, 13, 10, rows, 5, 2)
        tile(x+12, 124, 13, 10, rows, 3, 2, d=6)
        tile(x-16, 102, 13, 5, [0x33]*8, 6, 2, slant=True)
        tile(x+16, 105, 13, 5, [0x33]*8, 6, 2, d=6, slant=True)
    for radius, color in ((95, 1), (91, 5), (87, 1), (73, 5)):
        ring(143, 104, radius, color)
    for radius in range(78, 84):
        ring(143, 104, radius, 3, (0, 3, 5, 6), 4)
        ring(143, 104, radius, 6, (1, 2, 4, 7), 4)
    label(126, 44, "GDC", 5, 2)
    # All-ones underlay followed by REPLACE. Skipping zero bits leaves
    # two solid blocks instead of digits.
    for x in (99, 147):
        tile(x+2, 133, 5, 7, [0xff]*8, 1, 8)
        tile(x, 131, 5, 7, [0xff]*8, 7, 8)
    label(99, 76, "98", 7, 8, replace=True)
    label(103, 148, "TEST 02", 6, 2)
    # Back to 1x before restoring the display pitch.
    stream.extend((1, 0x46, 0, 0xff))
    return pixels, stream
