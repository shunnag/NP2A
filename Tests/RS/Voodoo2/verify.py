"""Round-trip the subset of APNG emitted by the SLI monitor to native RGB565.
Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
"""
import argparse
from pathlib import Path
import struct
import zlib


def require(ok, why):
    if not ok:
        raise ValueError("Voodoo2 capture: " + why)


def chunk(src, expected):
    size, tag = struct.unpack(">I4s", src.read(8))
    require(tag == expected and size <= 3 * 1024 * 1024, f"expected bounded {expected!r}")
    data = src.read(size)
    require(len(data) == size, "short chunk")
    require(zlib.crc32(data, zlib.crc32(tag)) == struct.unpack(">I", src.read(4))[0], f"bad {tag!r} CRC")
    return data


# Check even the low (replicated) RGB bits before reducing the output.
R5 = bytes((i & 248) | (i >> 5) for i in range(256))
R_HIGH = bytes(i & 248 for i in range(256))
G6 = bytes((i & 252) | (i >> 6) for i in range(256))
G_LOW = bytes((i << 3) & 224 for i in range(256))
G_HIGH = bytes(i >> 5 for i in range(256))
B_LOW = bytes(i >> 3 for i in range(256))


def pack(red, green, blue):
    require(red == red.translate(R5) and green == green.translate(G6) and blue == blue.translate(R5),
            "RGB bytes are not expanded RGB565")
    # Combine disjoint bit fields for one plane at a time in native code.
    def merge(a, b):
        return (int.from_bytes(a, "little") | int.from_bytes(b, "little")).to_bytes(len(a), "little")
    packed = bytearray(2 * len(red))
    packed[0::2] = merge(green.translate(G_LOW), blue.translate(B_LOW))
    packed[1::2] = merge(green.translate(G_HIGH), red.translate(R_HIGH))
    return packed


def verify(path, reference):
    w, h, n = 1024, 768, 72
    pitch = 3*w + 1
    checksum, seq, seen = 0, 0, set()
    with path.open("rb") as src:
        require(src.read(8) == b"\x89PNG\r\n\x1a\n", "bad signature")
        require(struct.unpack(">IIBBBBB", chunk(src, b"IHDR")) == (w, h, 8, 2, 0, 0, 0), "RGB header")
        require(struct.unpack(">II", chunk(src, b"acTL")) == (n, 0), "expected 72 frames on loop")
        for i in range(n):
            require(struct.unpack(">IIIIIHHBB", chunk(src, b"fcTL")) == (seq, w, h, 0, 0, 1, 24, 0, 0),
                    f"frame {i}: wrong sequence, geometry or delay")
            seq += 1
            encoded = chunk(src, b"fdAT" if i else b"IDAT")
            if i:
                require(struct.unpack(">I", encoded[:4])[0] == seq, f"frame {i}: wrong data sequence")
                encoded = encoded[4:]
                seq += 1
            stream = zlib.decompressobj()
            raw = stream.decompress(encoded, pitch*h + 1)
            require(len(raw) == pitch*h and stream.eof and not stream.unused_data, "invalid zlib stream")
            require(raw[::pitch] == bytes(h), "unsupported PNG filter")
            rgb = bytearray(raw)
            del rgb[::pitch]
            pixels = pack(rgb[::3], rgb[1::3], rgb[2::3])
            checksum = zlib.crc32(pixels, checksum)
            seen.add(zlib.crc32(pixels))
        require(chunk(src, b"IEND") == b"" and not src.read(1), "bad trailer")
    require(len(seen) == n, "repeated frames")
    require(checksum == reference, f"RGB565 CRC {checksum:08x}, expected {reference:08x}")
    print(f"APNG: {n} distinct frames, {w*h*n} RGB565 pixels, 1/24 s, CRC32={checksum:08x}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("path", type=Path)
    parser.add_argument("crc32", type=lambda s: int(s, 16), help="CRC32 from the direct register test")
    args = parser.parse_args()
    verify(args.path, args.crc32)
