"""Original G98 calibration card. No bitmap or font dependency.

Copyright (c) 2027 shunnag. MIT licence (see LICENSE).
"""
import re
import runpy
import struct
import zlib

WIDTH, HEIGHT = 640, 400
PLANES = (0xa800, 0xb000, 0xb800)

# Five columns by seven rows. The labels are drawn into graphics memory
# so neither the text controller nor the host font can hide a bad scan.
FONT = {
    " ": "00000000000000", "-": "0000001f000000", "/": "01010204081010",
    "0": "0e11131519110e", "1": "040c040404040e", "2": "0e11010204081f",
    "3": "1e01010601110e", "4": "02060a121f0202", "5": "1f10101e01011e",
    "6": "0e10101e11110e", "7": "1f010204080808", "8": "0e11110e11110e",
    "9": "0e11110f01010e", "A": "0e11111f111111", "B": "1e11111e11111e",
    "C": "0f10101010100f", "D": "1e11111111111e", "E": "1f10101e10101f",
    "F": "1f10101e101010", "G": "0f10101711110f", "H": "1111111f111111",
    "I": "0e04040404040e", "J": "0702020202120c", "K": "11121418141211",
    "L": "1010101010101f", "M": "111b1515111111", "N": "11191513111111",
    "O": "0e11111111110e", "P": "1e11111e101010", "Q": "0e11111115120d",
    "R": "1e11111e141211", "S": "0f10100e01011e", "T": "1f040404040404",
    "U": "1111111111110e", "V": "11111111110a04", "W": "11111115151b11",
    "X": "11110a040a1111", "Y": "11110a04040404", "Z": "1f01020408101f",
}


def background(pitch=False):
    image = bytearray(WIDTH * HEIGHT)

    def box(x, y, w, h, color):
        assert 0 <= x <= WIDTH - w and 0 <= y <= HEIGHT - h
        for yy in range(y, y + h):
            pos = yy * WIDTH + x
            image[pos:pos+w] = bytes([color]) * w

    def label(x, y, text, scale=1, color=7):
        for c in text:
            for r, row in enumerate(bytes.fromhex(FONT[c])):
                for col in range(5):
                    if row & (16 >> col):
                        box(x + col * scale, y + r * scale, scale, scale, color)
            x += scale * 6

    if pitch:
        # This 128-line band repeats three times plus exactly the top 16 rows.
        # Keep the last partial copy a complete header, useful for spotting drift.
        box(0, 0, 640, 16, 1)
        label(16, 5, "G98   /   PITCH 128", 1, 7)
        label(269, 5, "128 X 3   /   16", 1, 5)
        for i, c in enumerate((7, 6, 5, 4, 3, 2, 0)):
            box(512+i*16, 5, 16, 6, c)
        for side, name, color in ((0, "CPU", 5), (320, "GDC", 6)):
            label(16+side, 23, name, 1, color)
            box(48+side, 26, 256, 1, color)
            for x in (12+side, 307+side):
                box(x, 36, 1, 84, 1)
            for x in range(16, 304, 16):
                box(side+x, 119, 1, 4 if x%64 == 16 else 2, 7)
            box(side+16, 125, 288, 1, 1)
        return image[:128*WIDTH]

    for y in (0, 399):
        box(0, y, 640, 1, 7)
        for x in range(8, 640, 8):
            h = 6 if x % 80 == 0 else 3 if x % 16 == 0 else 2
            box(x, 0 if not y else 400 - h, 1, h, 7)
    for x in (0, 639):
        box(x, 0, 1, 400, 7)
        for y in range(8, 400, 8):
            w = 6 if y % 80 == 0 else 3 if y % 16 == 0 else 2
            box(0 if not x else 640 - w, y, w, 1, 7)
    label(18, 18, "G98", 4, 1)
    label(16, 16, "G98", 4, 5)
    box(100, 16, 1, 28, 5)
    label(116, 16, "PC-98 DISPLAY CHECK", 2)
    label(116, 37, "PLANAR VIDEO  /  8 DIRECTIONS", 1, 5)
    label(440, 20, "640 X 400", 2)
    label(440, 37, "DIGITAL  /  8 COLORS", 1, 5)
    for i in range(4):
        box(582 + i * 11, 16 + 4 * (3 - i), 8, 16 + 4 * i, (1, 3, 5, 7)[i])
    for i, c in enumerate((7, 6, 5, 4, 3, 2, 1, 0)):
        box(16 + i * 76, 56, 76, 18, c)
    box(548, 56, 76, 1, 7)
    box(548, 73, 76, 1, 7)
    box(623, 56, 1, 18, 7)
    for offset, name, method, c in ((16, "CPU", "REFERENCE", 5), (336, "GDC", "CONTROLLER", 6)):
        label(offset, 88, name, 2, c)
        box(offset + 46, 95, 164, 1, c)
        label(offset + 288 - len(method) * 6 + 1, 92, method)
        for x in (offset - 4, offset + 291):
            box(x, 108, 1, 216, 1)
            for y in (108, 323):
                box(x if x < offset else x - 9, y, 10, 1, 7)
                box(x, y if y == 108 else y - 9, 1, 10, 7)
    # Alternate lines of known period, then rows and columns of single pixels.
    for n, step in enumerate((8, 4, 2, 1)):
        x = 16 + n * 76
        for i in range(72):
            if (i // step) % 2 == 0:
                box(x + i, 336, 1, 24, 7)
        for i in range(24):
            if (i // step) % 2 == 0:
                box(x + 308, 336 + i, 72, 1, 7)
        for xx in (x, x + 308):
            label(xx + 33, 368, str(step), 1, 5)
    for i in range(608):
        box(i + 16, 383, 1, 4, (2, 4, 1)[i % 3])
    return image


def segments():
    """Panel coordinates. The last field can cut a stroke before its endpoint."""
    def line(a, b, c, pattern=0xffff, count=None):
        return (*a, *b, c, pattern, count)

    def path(points, color, pattern=0xffff):
        for a, b in zip(points, points[1:]):
            yield line(a, b, color, pattern)

    # Reference grid, bright axes and rectangular fiducial marks.
    for x in range(16, 288, 32):
        yield line((x, 0), (x, 207), 1, 0x1111)
    for y in range(8, 208, 32):
        yield line((0, y), (287, y), 1, 0x1111)
    for x, sx in ((7, 1), (280, -1)):
        for y, sy in ((7, 1), (200, -1)):
            yield from path([(x, y + 18*sy), (x, y), (x + 18*sx, y)], 5)
            yield line((x + 7*sx, y + 7*sy), (x + 19*sx, y + 7*sy), 3)
            yield line((x + 7*sx, y + 7*sy), (x + 7*sx, y + 19*sy), 3)
    yield line((0, 104), (287, 104), 7, 0x1f1f)
    yield line((144, 0), (144, 207), 7, 0x1f1f)
    # Eight octants. Preserve slope when stopping a segment early. The fan
    # spans boundaries of bytes, words, scanlines and the 16-bit line style.
    def rotate(o, x, y):
        if o & 1:
            x, y = y, x
        return (144 + (-x if o & 2 else x), 104 + (-y if o & 4 else y))

    for o in range(8):
        for i in range(1, 12):
            a, b = rotate(o, 22, i * 2), rotate(o, 94, i * 8)
            yield line(a, b, (5, 1, 4, 5)[i % 4], 0xffff if i % 3 else 0x3f3f, 67 - i*2)
        yield from path([rotate(o, 0, 96), rotate(o, 40, 96), rotate(o, 68, 68)], 5)
        yield from path([rotate(o, 0, 90), rotate(o, 37, 90), rotate(o, 64, 64)], 3, 0x7fff)
        yield line(rotate(o, 8, 22), rotate(o, 22, 8), 6)
        yield line(rotate(o, 8, 22), rotate(o, 0, 22), 6)
        yield line(rotate(o, 0, 13), rotate(o, 13, 0), 7)
    for i in range(5):
        y = 52 + i * 25
        for x, k in ((8, 1), (279, -1)):
            yield line((x, y), (x + 28*k, y), (2, 4, 5, 4, 2)[i], (0x5555, 0x3333, 0xffff, 0x0f0f, 0x00ff)[i])
    for x in range(140, 149):
        yield line((x, 100), (x, 108), 7, 0x5555 if x % 2 else 0xaaaa)


def planar(image):
    data = bytearray()
    for p in range(3):
        for pos in range(0, len(image), 8):
            data.append(sum(((v >> p) & 1) << (7-i) for i, v in enumerate(image[pos:pos+8])))
    return bytes(data)


def runs(raw, stride=80):
    """Encode independent, vertically repeated nonzero spans on cleared VRAM."""
    art = bytearray()
    for plane in range(3):
        art.extend(struct.pack("<H", PLANES[plane]))
        active = {}
        size = len(raw) // 3
        start = plane * size
        for pos in range(0, size, 80):
            row = raw[start+pos:start+pos+80]
            current = {}
            for span in re.finditer(rb"(?:[^\0]\0{0,3})*[^\0]", row):
                data = span.group()
                key = (span.start(), data)
                if key in active and art[active[key]] < 255:
                    count = active[key]
                    art[count] += 1
                else:
                    art.extend(struct.pack("<HBB", pos//80*stride + span.start(), len(data), 1))
                    count = len(art)-1
                    art.extend(data)
                current[key] = count
            active = current
        art.extend(b"\xff\xff")
    return art


def pitch_segments():
    """A horizon and its reflection. Check nonstandard vertical steps."""
    def line(a, b, c, pattern=0xffff):
        return (*a, *b, c, pattern, None)

    for x in range(16, 288, 32):
        yield line((x, 81), (144+(x-144)//3, 58), 1)
    for y in (58, 61, 66, 73, 81):
        yield line((0, y), (287, y), 1)
    ridge = [(0, 70), (30, 44), (55, 63), (91, 29), (122, 55),
             (170, 8), (195, 32), (207, 22), (253, 65), (270, 54), (287, 69)]
    for i, (a, b) in enumerate(zip(ridge, ridge[1:])):
        yield line(a, b, 5 if i % 2 == 0 else 3)
    for x, y in ridge[1:-1:2]:
        yield line((x, y+4), (x, 73), 4, 0x1111)
    for y, half in enumerate((6, 11, 14, 16, 17, 17, 16, 14, 11, 6)):
        yield line((56-half, 3*y+2), (56+half, 3*y+2), 6 if y < 4 else 2)
    yield line((0, 73), (287, 73), 7)


def graphics_data(pitch=False):
    """Encode the static lines, and disjoint CPU and GDC drawing lists."""
    top, height, stride = (36, 82, 256) if pitch else (112, 208, 80)
    image = background(pitch)
    art = runs(planar(image), stride)
    cpu, gdc = bytearray(), bytearray()
    directions = set()
    for x, y, u, v, color, pattern, count in (pitch_segments() if pitch else segments()):
        dx, dy = abs(u - x), abs(v - y)
        sx, sy = 1 if u >= x else -1, 1 if v >= y else -1
        major, minor = max(dx, dy), min(dx, dy)
        n = count if count is not None else major + 1
        assert major and 0 < n <= major + 1
        # The host samples absolute coordinates directly. It neither walks the
        # DOS fractional accumulator nor interprets any controller commands.
        for i in range(n):
            j = (2 * minor * i + major) // (2 * major)
            xx = x + sx * (i if dx >= dy else j)
            yy = y + sy * (j if dx >= dy else i)
            assert 0 <= xx < 288 and 0 <= yy < height
            if pattern & (1 << (i % 16)):
                for left in (16, 336):
                    image[(top + yy) * 640 + left + xx] |= color
        if dx >= dy:
            increments = (sx, 0, 0, stride * sy)
            octant = (1 if sy > 0 else 2) if sx > 0 else (6 if sy > 0 else 5)
        else:
            increments = (0, stride * sy, sx, 0)
            octant = (0 if sy > 0 else 3) if sx > 0 else (7 if sy > 0 else 4)
        directions.add(octant)
        for plane, segment in enumerate(PLANES):
            if not color & (1 << plane):
                continue
            cpu.extend(struct.pack("<7H4hH", segment, x+16, (top+y)*stride, n, 2*minor,
                                   major, 2*major, *increments, pattern))
            word = (plane+1) * 0x4000 + (top + y) * (stride//2) + (336+x) // 16
            gdc.extend(struct.pack("<BBHBBBHBBBBB", 3, 0x49, word, (x % 16) << 4,
                                   2, 0x78, pattern, 0, 0x23, 9, 0x4c, octant | 8))
            gdc.extend(struct.pack("<4H", n-1, (2*minor-major) & 0x3fff,
                                   (2*minor-2*major) & 0x3fff, 2*minor))
            gdc.extend((0, 0x6c, 0xff))
    assert pitch or directions == set(range(8))
    assert len(cpu)//24 == len(gdc)//25
    return art, cpu, gdc, image


def signatures(data):
    result = []
    size = len(data)//3
    for pos in range(0, len(data), size):
        value = 0
        for word, in struct.iter_unpack("<H", data[pos:pos+size]):
            value = (((value << 1) | (value >> 15)) + word) & 0xffff
        result.append(value)
    return result


def pitch_vram(band, stride):
    """Lay out the same scanlines at the two BIOS fetch rates."""
    plane = 128*80
    raw = planar(band)
    cells = bytearray(3*32768)
    for i in range(3):
        for y in range(32768//stride):
            src = plane*i + (y%128)*80
            dst = 32768*i + stride*y
            cells[dst:dst+80] = raw[src:src+80]
    return cells


def build(assemble, folder, scratch):
    art, cpu, gdc, image = graphics_data()
    bars, grid, strokes, band = graphics_data(True)
    wide, fast = pitch_vram(band, 256), pitch_vram(band, 128)
    gf = runpy.run_path(str(folder / "areas.py"))
    panel, shapes = gf["compose"](FONT)
    left, other = bytearray(WIDTH*HEIGHT), background()
    for y in range(208):
        row = panel[y*288:y*288+288]
        a = WIDTH*(y+112) + 16
        left[a:a+288] = other[a:a+288] = other[a+320:a+608] = row
    memory, extra = planar(image), planar(other)
    with (scratch / "chart.inc").open("x", encoding="ascii") as f:
        for name, data in (("expected", memory), ("area_expected", extra),
                           ("pitch_expected", wide), ("fast_expected", fast)):
            f.write(name + ": .word " + ",".join(map(str, signatures(data))) + "\n")
        for name, data in (("static_rows", art), ("cpu_lines", cpu+b"\0\0"), ("commands", gdc+b"\xff"),
                           ("area_rows", runs(planar(left))), ("area_commands", shapes+b"\xff"),
                           ("pitch_rows", bars), ("pitch_lines", grid+b"\0\0"),
                           ("pitch_commands", strokes+b"\xff")):
            f.write(name + ":\n")
            for i in range(0, len(data), 24):
                f.write(".byte " + ",".join(map(str, data[i:i+24])) + "\n")
    program = assemble(folder / "g98.S", ["-I", str(scratch)])
    if not 0 < len(program) <= 60000:
        raise ValueError("G98.COM must leave room for the stack")
    colors = [bytes(255 if c & bit else 0 for bit in (2, 4, 1)) for c in range(8)]
    scan = band*3 + band[:16*WIDTH]
    return (program, (memory, b"".join(colors[c] for c in image)),
            (extra, b"".join(colors[c] for c in other)),
            (wide, b"".join(colors[c] for c in scan)), (fast, b"".join(colors[c] for c in scan)))


def png(path, rgb):
    """Store the actual 640 x 400 frame, RGB without cropping or scaling."""
    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag+data))
    assert len(rgb) == WIDTH * HEIGHT * 3
    header = struct.pack(">2I5B", WIDTH, HEIGHT, 8, 2, 0, 0, 0)
    rows = b"".join(b"\0" + rgb[i:i+1920] for i in range(0, len(rgb), 1920))
    with path.open("xb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) +
                chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b""))
