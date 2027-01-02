"""Check signed-app timing exports without a guest installation."""
# Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
import json
import os
from pathlib import Path
import re
import runpy
from stat import S_IMODE
import struct
import subprocess
import sys
import zlib
from tempfile import TemporaryDirectory
from unittest.mock import Mock, patch

root = Path(__file__).resolve().parents[4]
app = runpy.run_path(str(root / "Scripts/test-rs-app-win2000"))
save = app["save_timing"]

def check_wgl():
    inspect = runpy.run_path(str(root / "Scripts/check-rs-wgl"))["check"]
    white, red, green, blue = b"\xff\xff\xff", b"\0\0\xff", b"\0\xff\0", b"\xff\0\0"
    # Paint from GL coordinates, with one-pixel lines either side of each
    # integer boundary. Include the texel and panel edges in the test.
    for mode in ("normal", "resize", "desktop"):
        for frame in range(2):
            left = 0 if mode == "desktop" else 96
            bottom = 767 if mode == "desktop" else 575 if mode == "resize" and frame else 335
            desktop = [bytearray(3072) for _ in range(768)]

            def rect(x, y, w, h, colour):
                x = 3*(left+x)
                for n in range(y, y+h):
                    desktop[bottom-n][x:x+3*w] = colour*w

            rect(0, 0, 320, 240, blue)
            rect(40, 40, 80, 160, (red, green)[frame])
            rect(200, 40, 80, 160, (green, red)[frame])
            for i, colour in enumerate((b"\0\xff\xff", b"\xff\xff\0", b"\xff\0\xff", white)):
                rect(120 + (i % 2)*40, 80 + (i//2)*40, 40, 40, colour)
            for x in (19+frame, 299+frame):
                rect(x, 20, 1, 200, white)
            for y in (19+frame, 219+frame):
                rect(20, y, 280, 1, white)
            inspect(desktop, frame, mode)
            for x, y in ((0, 0), (119, 138), (120, 80), (160, 120), (285, 50),
                         (275, 219+frame), (299+frame, 68), (45, 20-frame)):
                stale = (x, y) == (0, 0)
                row, i = desktop[bottom-y], (left+x)*3
                if not stale:
                    row[i] ^= 1
                try:
                    inspect(desktop, frame ^ stale, mode)
                except ValueError:
                    pass
                else:
                    raise AssertionError((frame, x, y))
                if not stale:
                    row[i] ^= 1
            inspect(desktop, frame, mode)
            for i, colour in enumerate((b"\0\xfe\xfe", b"\xfe\xfe\0", b"\xfe\0\xfe", b"\xfe"*3)):
                rect(120 + (i % 2)*40, 80 + (i//2)*40, 40, 40, colour)
            inspect(desktop, frame, mode, texture_254=True)
            for x, y in ((0, 0), (121, 81), (160, 120), (205, 145), (299+frame, 68)):
                row, i = desktop[bottom-y], (left+x)*3+1
                changed = (x, y) != (0, 0)
                if changed:
                    row[i] ^= 1
                try:
                    inspect(desktop, frame, mode, texture_254=changed)
                except ValueError:
                    pass
                else:
                    raise AssertionError("Accepted a different texture peak or a bad pixel")
                if changed:
                    row[i] ^= 1
            inspect(desktop, frame, mode, texture_254=True)
            if bottom > 335:
                right = 1024 if mode == "desktop" else 736
                desktop[bottom-7][(right-8)*3] = 1
                try:
                    inspect(desktop, frame, mode, texture_254=True)
                except ValueError:
                    pass
                else:
                    raise AssertionError("Missed a stale pixel beyond the viewport")


def check_wgl_slope():
    fog = runpy.run_path(str(root / "Scripts/check-rs-wgl"))
    inspect, row = fog["check_slope_fog"], fog["slope_row"]
    # The texture boundary is at pixel 256. A translated projection
    # deliberately keeps the old table through the middle two triangles.
    assert row(4, 0, "linear") == b"\0\0\xff"*256 + b"\0\xff\0"*64
    assert row(4, 1, "glide") == b"\0\xff\0"*64 + b"\0\0\xff"*256
    for j, expected in enumerate(("d60029", "d62900", "da2400", "d62900", "00ff00", "d62900")):
        assert row(j, 0, "linear")[915:918].hex() == expected
        assert row(j, 1, "linear")[42:45].hex() == expected
    for frame in range(2):
        for ref in ("linear", "glide"):
            desktop = [bytearray(3072) for _ in range(768)]
            for j in range(6):
                line = row(j, frame, ref)
                for y in range(96 + j*40, 136 + j*40):
                    desktop[y][288:1248] = line
            # The test program and glReadPixels count from the bottom.
            desktop[96:336] = reversed(desktop[96:336])
            inspect(desktop, frame, ref)
            for j in range(6):
                line = desktop[96+40*j]
                line[288+3*j] ^= 1
                try:
                    inspect(desktop, frame, ref)
                except ValueError:
                    pass
                else:
                    raise AssertionError((frame, ref, j))
                line[288+3*j] ^= 1
            for swap, other in ((frame^1, ref), (frame, "linear" if ref == "glide" else "glide")):
                try:
                    inspect(desktop, swap, other)
                except ValueError:
                    pass
                else:
                    raise AssertionError((ref, frame, swap, other))


def check_wgl_depth():
    fog = runpy.run_path(str(root / "Scripts/check-rs-wgl"))
    inspect, colour = fog["check_depth_fog"], fog["fog_colour"]
    # A table knot, a blended cell, a saturated cell and the no-fog row.
    for z, limits, exact, table in (
            (128, (0, 1600), "eb0014", "ea0014"),
            (6, (0, 10), "660099", "650099"),
            (10, (0, 10), "0000ff", "0800f6"),
            (1580, (500, 1580), "0000ff", "0900f5"),
            (1580, None, "ff0000", "ff0000")):
        assert colour(z, limits).hex() == exact
        assert colour(z, limits, True).hex() == table
    for ref in ("linear", "glide"):
        for frame in range(2):
            desktop = [bytearray(3072) for _ in range(768)]
            for j, limits in enumerate(fog["RANGES"]):
                row = b"".join(colour(z, limits, ref == "glide")[::-1] * 16 for z in fog["DEPTHS"])
                start = 30 * (7-j if frame else j)
                for y in range(start, start+30):
                    desktop[335-y][288:1248] = row
            expected = (98, 10) if ref == "glide" else (0, 0)
            assert inspect(desktop, frame, ref) == expected
            # Include the outermost corners, both sides of a seam, a
            # centre sample and the control row. A single bit must fail.
            for x, y in ((0, 0), (15, 29), (16, 30), (168, 105), (319, 239)):
                line, index = desktop[96+y], 3*(96+x)+1
                line[index] ^= 1
                try:
                    inspect(desktop, frame, ref)
                except ValueError:
                    pass
                else:
                    raise AssertionError((ref, frame, x, y))
                line[index] ^= 1
            for swap, other in ((frame^1, ref), (frame, "gdi"),
                                (frame, "linear" if ref == "glide" else "glide")):
                try:
                    inspect(desktop, swap, other)
                except ValueError:
                    pass
                else:
                    raise AssertionError((ref, frame, swap, other))
            assert inspect(desktop, frame, ref) == expected


check_wgl()
check_wgl_depth()
check_wgl_slope()


def check_ddkeys():
    rows = [bytearray(272*3) for _ in range(168)]
    dest = [row.copy() for row in rows]
    dual = [row.copy() for row in rows]
    for y in range(152):
        for x in range(256):
            u, v = x % 128, y % 76
            panel = 2*(y//76) + x//128
            colour = 0x203447
            cell_at_dest = (x//7 + y//4) % 3
            both = background = (0xd925af, 0x23d89a, colour)[cell_at_dest]
            if 4 <= u < 124 and 4 <= v < 72:
                cell = ((u+1)//5 + (v-1)//3) % 5
                source = 0xd925af if not cell else 0x23d89a if cell == 1 else 0x520000 | (u+1)<<8 | (v-1)
                if (panel < 2 and cell != 0) or (panel == 2 and cell != 1) or panel == 3:
                    colour = source
                if panel == 3 or cell_at_dest == (1 if panel == 2 else 0):
                    background = source
                    if panel == 3 or cell != (1 if panel == 0 else 0):
                        both = source
            k = 3*(16+x)
            dual[16+y][k:k+3] = both.to_bytes(3, "little")
            dest[16+y][k:k+3] = background.to_bytes(3, "little")
            rows[16+y][k:k+3] = colour.to_bytes(3, "little")
    trace = [b"RS-DD source-key=2\n", b"RS-DD source-key=1\n"]
    check = app["check_dd_keys"]
    assert check(iter(rows), trace) == 3
    dest_trace = [b"RS-DD dest-key=3\n"]
    assert check(iter(dest), dest_trace, dest=True) == 3
    for image, log in ((dest, trace), (rows, dest_trace), (dest, [b"RS-DD dest-key=2\n"])):
        try:
            check(iter(image), log, dest=True)
        except SystemExit:
            pass
        else:
            raise AssertionError("accepted a wrong destination key or counter")
    dual_trace = [b"RS-DD dual-key=3\n"]
    assert check(iter(dual), dual_trace, both=True) == 3
    for image, log in ((dest, dual_trace), (rows, dual_trace), (dual, dest_trace + trace),
                       (dual, [b"RS-DD dual-key=2\n"])):
        try:
            check(iter(image), log, both=True)
        except SystemExit:
            pass
        else:
            raise AssertionError("accepted an incomplete dual-key copy")
    # Reverse the complete four tiles, which have symmetric margins.
    # This independent reference also catches off-by-one crop endpoints.
    reflected = [row.copy() for row in rows]
    for y in range(152):
        for x in range(256):
            panel = 2*(y//76) + x//128
            u = x if panel == 1 else x//128*128 + 127 - x%128
            v = y if panel == 0 else y//76*76 + 75 - y%76
            reflected[16+y][3*(16+x):3*(17+x)] = rows[16+v][3*(16+u):3*(17+u)]
    assert check(iter(reflected), trace, mirror=True) == 3
    try:
        check(iter(rows), trace, mirror=True)
    except SystemExit as error:
        assert "Incorrect DirectDraw pixel" in str(error)
    else:
        raise AssertionError("accepted unreflected pixels")
    # Quantise the complete expected desktop independently of its panel logic.
    packed = [bytearray((c >> 2) * 65 >> 4 if i % 3 == 1 else (c >> 3) * 33 >> 2
                        for i, c in enumerate(row)) for row in rows]
    assert check(iter(packed), trace, rgb565=True) == 3
    for image, flag in ((rows, True), (packed, False)):
        try:
            check(iter(image), trace, rgb565=flag)
        except SystemExit:
            pass
        else:
            raise AssertionError("accepted the wrong DirectDraw colour depth")
    for bad, log in [(rows, trace[:1]), (rows[:-1], trace), (rows, [b"RS-DD source-key=3 extra\n"])]:
        try:
            check(iter(bad), log)
        except SystemExit:
            pass
        else:
            raise AssertionError("accepted incomplete DirectDraw output")
    for y, x in ((16, 16), (20, 20), (20, 148), (96, 20), (96, 148), (167, 271)):
        for image, rgb565 in ((rows, False), (packed, True)):
            image[y][x*3] ^= 1
            try:
                check(iter(image), trace, rgb565=rgb565)
            except SystemExit as error:
                assert f"at ({x}, {y})" in str(error) and "3 host source-key copies" in str(error)
            else:
                raise AssertionError("accepted corrupted keyed copy")
            image[y][x*3] ^= 1


check_ddkeys()


def check_gdi(probe, tag, calls, checks):
    # The two rows below the window are an integrity check, not part of
    # the picture being compared. Include non-white BGR pixels here.
    w, h = 237, 143
    rows = [bytearray(3*(16+w)) for _ in range(16+h+2)]
    checksum = 2166136261
    for y in range(h):
        for x in range(w):
            color = (x+1)*599+y*1537
            if probe in ("bmix", "omix"):
                color = 0xab2481
                k, dy = divmod(y-4, 8)
                j, dx = divmod(x-5, 28)
                if 0 <= k < 16 and 0 <= j < 8 and dx < 22 and dy < 6:
                    if probe == "bmix":
                        draw = dx in (0, 21) or dy in (0, 5)
                    else:
                        # Read the two DIB shapes from left (bit 0) to right.
                        mask = ((0x01ffe0, 0x1e001e, 0x200001, 0x200001, 0x1e001e, 0x01ffe0),
                                (0x007fc0, 0x0ffffe, 0x1fffff, 0x0ffffe, 0x007fc0, 0))
                        draw = (mask[j & 1][dy] >> dx) & 1
                    if draw:
                        for bit in range(24):
                            slot = ((0x236df7 >> bit & 1) << 1) | (color >> bit & 1)
                            if (k >> slot ^ color >> bit) & 1:
                                color ^= 1 << bit
            if probe == "lmix":
                color = 0xab2481
                if y < 128 and y%8 == 6:
                    for j in range(8):
                        start = 5 + j*28
                        if (start < x <= start+20 if j%2 else start <= x < start+20):
                            for k in range(24):
                                slot = ((0x236df7 >> k & 1) << 1) | (color >> k & 1)
                                if (y//8 >> slot ^ color >> k) & 1:
                                    color ^= 1 << k
            if probe == "rop" and y <= 96:
                color = 0x924792
                if not (18 <= x < 78 or (147 <= x < 198 and y >= 8)):
                    a, b = (x-5)//46, (y-4)//30
                    if 0 <= a < 5 and 0 <= b < 3 and (x-5)%46 < 41 and (y-4)%30 < 23:
                        table = (0x00, 0xff, 0x55, 0xf0, 0x5a, 0xcc, 0xee, 0x88, 0x66, 0x44,
                                 0x33, 0x11, 0xc0, 0xbb, 0xfb)[a+5*b]
                        s = 0x654321 + x*0x114b03 + y*0x6d43d1 + 47*0x210713
                        # Index the truth table per channel bit, independent of check_rop_panel().
                        for k in range(24):
                            slot = ((0x52da52 >> k & 1) << 2) | ((s >> k & 1) << 1) | (color >> k & 1)
                            if (table >> slot ^ color >> k) & 1:
                                color ^= 1 << k
                    if y == 96 and 5 <= x < 230:
                        color = 0xffffff
            if probe == "upload":
                # The last bottom-up source has two holes in the destination.
                color = (0x123457 + x*0x070921 + y*0x319317 + 47*0xd12107) & 0xffffff
                if x == 109 or (17 <= x < 83 and 19 <= y < 117):
                    color = 0
            checksum = ((checksum ^ color)*16777619) & 0xffffffff
            k = 3*(16+x)
            rows[16+y][k:k+3] = color.to_bytes(3, "little")
    def record(*words):
        for bit in range(32*len(words)):
            ink = 255*((words[bit//32] >> (bit%32)) & 1)
            k = 3*(16+bit)
            rows[-2][k:k+3] = bytes([ink])*3
            rows[-1][k:k+3] = bytes([255-ink])*3

    if probe in ("oval", "box", "upload", "rop", "lmix", "bmix", "omix"):
        for corrupt in (False, True):
            record(0x4552524f, 1751, 0x80638063, 235, 0x31dedbad, checksum ^ corrupt)
            try:
                app["gdi_result"](iter(rows), probe)
            except SystemExit as error:
                if corrupt:
                    assert "guest readback" in str(error)
                else:
                    assert "1,751 pixels" in str(error) and "0x80638063" in str(error)
            else:
                raise AssertionError("accepted GDI comparison failure")
        # Replay the failing groups from a cubic path followed by a wide
        # stroke. A matching final picture must not hide earlier errors.
        record(0x4552524f, 1534, 0x00900090, 235, 0x9f0111fb, checksum)
        try:
            app["gdi_result"](iter(rows), probe)
        except SystemExit as error:
            assert "1,534 pixels" in str(error) and "0x00900090" in str(error)
            if probe == "oval":
                assert str(error).endswith("4 (pen 8, filled, small/large), 7 (pen 2, filled, small/large)")
                assert app["oval_failures"](1 | 1 << 31) == (
                    "0 (pen 1, filled, small), 15 (pen 1, filled again, large)")
            else:
                assert "pen" not in str(error)
        else:
            raise AssertionError("accepted intermediate shape errors")
    fingerprint = 0x31dedbad
    if probe == "upload":
        fingerprint = 0x081c2785
        assert checksum == 0xed2fce62
        record(tag, calls, w*h*checks, 235, fingerprint ^ 1, checksum)
        try:
            app["gdi_result"](iter(rows), probe)
        except SystemExit as error:
            assert "intermediate images" in str(error)
        else:
            raise AssertionError("accepted an incorrect intermediate DIB image")
        # A wrong last pixel and matching guest readback still differ from
        # the logical source. Return a consistent strip for that wrong image.
        rows[16+h-1][(16+w-1)*3] ^= 1
        changed = 2166136261
        for row in rows[16:16+h]:
            for col in range(16*3, (16+w)*3, 3):
                changed = ((changed ^ int.from_bytes(row[col:col+3], "little"))*16777619) & 0xffffffff
        record(tag, calls, w*h*checks, 235, fingerprint, changed)
        try:
            app["gdi_result"](iter(rows), probe)
        except SystemExit as error:
            assert "final pixels" in str(error)
        else:
            raise AssertionError("accepted an incorrect final DIB image")
        rows[16+h-1][(16+w-1)*3] ^= 1
    if probe in ("lmix", "bmix", "omix"):
        body = [row[16*3:] for row in rows[16:16+h]]
        tests = ((5, 6), (25, 6), (33, 14), (53, 14), (75, 54), (221, 126))
        if probe == "bmix":
            tests = ((4, 4), (5, 4), (6, 5), (26, 9), (33, 12), (222, 129))
        if probe == "omix":
            tests = ((4, 4), (10, 4), (5, 7), (38, 4), (39, 4), (47, 4),
                     (48, 4), (53, 6), (54, 6), (44, 9), (5, 86), (221, 126))
        for x, y in tests:
            body[y][3*x] ^= 1
            try:
                app["check_mix_panel"](body, probe)
            except SystemExit as e:
                assert f"({x}, {y})" in str(e)
            else:
                raise AssertionError("accepted wrong mix output")
            body[y][3*x] ^= 1
    if probe == "rop":
        body = [row[16*3:] for row in rows[16:16+h]]
        for x, y in ((6, 6), (21, 5), (85, 36), (144, 73), (229, 96), (230, 96)):
            body[y][3*x] ^= 1
            try:
                app["check_rop_panel"](body)
            except SystemExit as e:
                assert f"({x}, {y})" in str(e)
            else:
                raise AssertionError("accepted wrong ROP output")
            body[y][3*x] ^= 1
    words = (tag, calls, w*h*checks, 235, fingerprint, checksum)
    record(*words)
    assert app["gdi_result"](iter(rows), probe) == words[1:]
    for row, x, pair in ((16, 16, False), (16+h-1, 16+w-1, False),
                         (-1, 16, False), (-2, 16, True), (-2, 16+32, True),
                         (-2, 16+64, True), (-2, 16+191, True)):
        bad = [r[:] for r in rows]
        for i in ((-2, -1) if pair else (row,)):
            for k in range(x*3, x*3+3):
                bad[i][k] ^= 255
        try:
            app["gdi_result"](iter(bad), probe)
        except SystemExit:
            pass
        else:
            raise AssertionError("accepted corrupted GDI pixels or result strip")


check_gdi("text", 0x52535458, 8192, 7)
check_gdi("fx", 0x52534658, 1024, 8)
check_gdi("scale", 0x52535343, 1024, 8)
check_gdi("lines", 0x52534c4e, 2048, 18)
check_gdi("index", 0x52534958, 512, 121)
check_gdi("oval", 0x52534f56, 6144, 768)
check_gdi("box", 0x52534258, 1152, 96)
check_gdi("upload", 0x52535550, 48, 48)
check_gdi("rop", 0x52535250, 960, 48)
check_gdi("lmix", 0x52534c4d, 6272, 49)
check_gdi("bmix", 0x5253424d, 9344, 97)
check_gdi("omix", 0x52534f4d, 12416, 193)


def check_gdi_console():
    tools = runpy.run_path(str(root / "Scripts/benchmark-rs-win32"))
    cpu = "Windows processors=2 active_mask=3 process_mask=1"
    lines = ["RSGDI 1"]
    for n, (magic, calls, panels, _, _) in enumerate(tools["GDI_PROBES"].values()):
        tag = magic.to_bytes(4, "big").decode("ascii")
        lines.extend([cpu, f"{tag} calls={calls} checked={panels * 33891} guest_ms={n} rgb=4294967295 last={n}"])
    lines.append("RSGDI complete")
    data = "\r\n".join(lines) + "\r\n"
    parse = tools["gdi_log"]
    assert parse(data) == (cpu, {key: (n, 0xffffffff, n) for n, key in enumerate(tools["GDI_PROBES"])})
    for bad in (data + data, data[:100], data.replace("complete", "failed"),
                data.replace("RSFX", "RSTX"), data.replace("calls=8192", "calls=1"),
                data.replace("checked=", "checked=9", 1), data.replace("4294967295", "4294967296"),
                data.replace("process_mask=1", "process_mask=2", 1),
                data.replace("process_mask=1", "process_mask=5")):
        try:
            parse(bad)
        except ValueError:
            continue
        raise AssertionError("accepted an invalid GDI console record")
    with TemporaryDirectory() as tmp, patch("builtins.print"):
        a, b = Path(tmp) / "a", Path(tmp) / "b"
        a.write_bytes(data.encode("ascii"))
        b.write_text(data.replace("guest_ms=0", "guest_ms=55"), encoding="ascii")
        tools["check_gdi"]([a, b])
        for field in ("rgb=4294967295", "last=0"):
            b.write_text(data.replace(field, field[:-1]+"2", 1), encoding="ascii")
            try:
                tools["check_gdi"]([a, b])
            except ValueError as exc:
                assert "RSTEXT" in str(exc)
            else:
                raise AssertionError("ignored different console RGB results")


check_gdi_console()

limits, directdraw = {}, {}
assert app["gdi_traffic"]([
    b"RS-GDI op=2 accepted=18 declined=4\n", b"RS-GDI op=6 accepted=4294967298 declined=0\n",
    b"RS-GDI op=2 accepted=3 declined=2\n", b"RS-GDI op=2 accepted=19 declined=9 extra\n",
    b"RS-GDI op=5 accepted=2 declined=3\n", b"unrelated line",
    b"RS-GDI op=9 accepted=5 declined=2\n", b"RS-GDI op=10 accepted=60 declined=4\n",
    b"RS-GDI op=11 accepted=9 declined=9\n", b"RS-GDI op=010 accepted=90 declined=8\n",
    b"RS-OUTPUT accepted=11 declined=2\n", b"RS-OUTPUT accepted=1 declined=1\n",
    b"RS-OUTPUT accepted=1 declined=2 extra\n",
    b"RS-SCALE limit=xlate count=2\n", b"RS-SCALE limit=xlate count=3\n",
    b"RS-SCALE limit=halftone count=4294967298\n", b"RS-SCALE limit=xlate count=2 more",
    b"RS-SCALE limit=unknown count=1\n", b"RS-SCALE limit=snapshot count=-1",
    b"RS-DD source-key=2\n", b"RS-DD stretch=7\n", b"RS-DD source-key=4294967296\n",
    b"RS-DD dest-key=3\n", b"RS-DD dual-key=2", b"RS-DD source-key=19 extra\n",
    b"RS-DD other=3\n", b"RS-DD dest-key=-3\n", b"RS-DD dual-key=123456789012345678901\n",
], limits, directdraw) == {"stretch": (21, 6), "colour-key": (4294967298, 0), "oval": (5, 2),
                            "oval-mix": (60, 4), "output": (12, 3)}
assert limits == {"xlate": 5, "halftone": 4294967298}
assert directdraw == {"stretch": 7, "source-key": 4294967298, "dest-key": 3, "dual-key": 2}
assert app["gdi_traffic"]([b"RS-DD source-key=2\n"]) == {}
uploads = {}
assert app["gdi_traffic"]([
    b"RS-DIB top-down batches=7\n", b"RS-DIB top-down batches=1\n",
    b"RS-DIB top-down range=3\n", b"RS-DIB top-down range=4294967295\n",
    b"RS-DIB bottom-up range=1\n", b"RS-DIB bottom-up rows=5\n", b"RS-DIB top-down rows=8\n",
    b"RS-DIB bottom-up batches=2\n", b"RS-DIB top-down batches=-1\n",
    b"RS-DIB side range=1\n", b"RS-DIB top-down region=7\n", b"RS-DIB top-down range=-1\n",
    b"RS-DIB bottom-up rows=1 extra\n", b"RS-DIB bottom-up rows=123456789012345678901\n",
], uploads=uploads) == {}
assert uploads == {("top-down", "batches"): 8, ("top-down", "range"): 4294967298, ("top-down", "rows"): 8,
                   ("bottom-up", "range"): 1, ("bottom-up", "rows"): 5}


def check_processors():
    for count in (1, 2):
        row = dict(requestedProcessors=count, processors=count, apic=True, onlineMask=(1 << count)-1,
                   starts=count-1, requested="automatic", jit=True, runs=2, vm=False, virtualRuns=0,
                   virtualErrors=0, tso=False, boost=0, boostSaved=0, boostLimited=0)
        app["check_execution"](row, "auto", count)
        other = 2 if count == 1 else 1
        for changed in (dict(apic=False), dict(onlineMask=0), dict(onlineMask=(1 << other)-1),
                        dict(processors=other), dict(requestedProcessors=other), dict(starts=other-1)):
            try:
                app["check_execution"](dict(row, **changed), "auto", count)
            except SystemExit as exc:
                assert "online with APIC" in str(exc)
            else:
                raise AssertionError(changed)


check_processors()

# Leave FPS/probe windows intact. A final short read can occur after the
# last complete second, including on a frame already seen by the sampler.
def check_audio_events():
    events = app["audio_events"]
    fast = dict(endFrame=30, audioUnderruns=1, audioDroppedFrames=0)
    ok = dict(fast, endFrame=90, audioUnderruns=0)
    lost = dict(fast, endFrame=150, audioUnderruns=0, audioDroppedFrames=4)
    rows = [fast, ok, lost]
    assert list(events(rows, {}, 30)) == [lost]  # older report
    for end in (150, 159):
        tail = dict(ok, endFrame=end, audioUnderruns=8, audioUnderrunFrames=2000)
        assert list(events(rows, {"partialInterval": tail}, 30)) == [lost, tail]
        assert list(events([], {"partialInterval": tail}, 30)) == [tail]
        assert list(events([], {"partialInterval": tail}, end)) == []
        # Frame and callback counters are sampled independently.
        assert list(events([], {"partialInterval": dict(tail, audioUnderruns=0)}, 30))
    assert not list(events([ok], {"partialInterval": ok}, 0))
    assert rows == [fast, ok, lost]


check_audio_events()

# A child must be able to write well over the pipe and file buffer
# capacities. A single destination keeps byte order and the tail survives
# both a nonzero exit and a failure in the parent.
with TemporaryDirectory() as folder:
    target = Path(folder) / "app.log"
    for timed in (False, True):
        try:
            with app["playback_log"](target, timed, capacity=65536) as out:
                writer = "import os; os.write(2, b'a' * 524288); os.write(1, b'b' * 524288); os.write(2, b'end')"
                status = subprocess.run([sys.executable, "-c", writer + "; raise SystemExit(4)"],
                                        stdout=out, stderr=out, timeout=10)
                assert status.returncode == 4
                raise RuntimeError("timeout")
        except RuntimeError as error:
            assert str(error) == "timeout"
        assert target.read_bytes() == b"a" * 524288 + b"b" * 524288 + b"end"
    try:
        with app["playback_log"](Path(folder), True):
            pass
    except IsADirectoryError:
        pass
    else:
        raise AssertionError("trace write failure was ignored")

# Catch schema drift before spending a full guest run. No application
# log is exported unless each field is known to the report reader.
timing = (root / "Sources/NP2Core/rs/voodoo2/timing8.h").read_text()
record = timing.split('"RS-GPU frame=', 1)[1].split("++t->frame", 1)[0]
emitted = {"frame", *re.findall(r" ([a-z_][a-z0-9_]*)=%", record)}
fields = runpy.run_path(str(root / "Scripts/report-rs-gpu"))["FRAME_FIELDS"]
assert emitted == fields, emitted ^ fields
layout = app["dx8_layout"]
assert layout(0) == layout(2) == (1024, 768, 18)
assert layout(1) == (800, 600, 12)


def cpu_timing():
    sample = app["sample_cpu"]
    child = Mock(pid=17)
    child.poll.return_value = None
    child.wait.side_effect = subprocess.TimeoutExpired("test", 0.1)
    rows = []
    times = Mock()
    times.monotonic.side_effect = [10., 12., 12.1, 14., 14.1, 16., 18.]
    values = Mock(side_effect=[3., 2., 4., 0., 1., 0., 0.])
    with patch.dict(sample.__globals__, time=times, cpu_seconds=values):
        sample(child, 8., rows)
        sample(child, 8., rows)
        assert rows == [(2., 3.), (12.1 - 8., 4.)]
        try:
            sample(child, 8., rows)
        except SystemExit as e:
            assert "backwards" in str(e)
        else:
            raise AssertionError("Persistent CPU time regression accepted")
        child.wait.side_effect = None
        sample(child, 8., rows)  # child becomes waitable after poll
        child.poll.return_value = 0
        sample(child, 8., rows)  # child exited during ps
        assert len(rows) == 2


cpu_timing()


def check_delivery():
    report = app["report_delivery"]
    fields = dict(refreshes=81, idleRefreshes=3, framesPublished=112, uploads=75, sharedFrames=13,
                  framesNotShown=36, draws=74, droppedPresents=5, droppedBusy=2, droppedNoDrawable=3)
    with patch("builtins.print") as printed:
        report(dict(uploads=2))
        printed.assert_called_once_with("Renderer timing", "uploads=2")
        report(dict(fields, device="private"))
        row = printed.call_args.args
        assert row[0] == "Renderer timing" and set(row[1:]) == {f"{k}={v}" for k, v in fields.items()}
        report(dict(fields, presentationWindow=True, windowRefreshes=25, windowDraws=17, windowRetries=4))
        assert printed.call_args.args[:4] == ("Window timing", "windowRefreshes=25", "windowDraws=17",
                                               "windowRetries=4")
    for bad in (dict(droppedPresents=6), dict(uploads=True), dict(sharedFrames=-1),
                dict(framesNotShown=1 << 64), dict(draws="secret")):
        try:
            report(dict(fields, **bad))
        except SystemExit:
            pass
        else:
            raise AssertionError("Invalid renderer counters accepted")


check_delivery()


def check_audio_trims():
    parse = app["audio_trims"]
    first = b"NP2A_AUDIO_DROP 120 800 10 400 23 1 4 19\n"
    second = b"NP2A_AUDIO_DROP 125 850 10 0 14 2 4 10\n"
    assert parse(b"") == []
    assert parse(first+second) == [(120, 800, 10, 400, 23, 1, 4, 19), (125, 850, 10, 0, 14, 2, 4, 10)]
    records = [f"NP2A_AUDIO_DROP {i} {i*10} 10 0 23 1 4 19\n".encode() for i in range(1, 15)]
    assert len(parse(b"".join(records[:13]))) == 13
    for bad in (first+first, second+first, b"".join(records), first[:-4], b"NP2A_AUDIO_DROP\n", first.replace(b" 19", b" 0"),
                first.replace(b"400", b"791"), first.replace(b" 23 ", b" 18446744073709551616 ")):
        try:
            parse(bad)
        except SystemExit:
            continue
        raise AssertionError("accepted an invalid queue trim")


check_audio_trims()


def check_publications():
    check = app["publication_times"]
    totals = {7: (100, 100_000_000), 8: (100, 900)}
    first = b"NP2A_PUBLICATION 7 100 200 100000200 1500 1200 99000200 2000200 5000200 7000200 8000200 98000200 0 1 0 2\n"
    second = b"NP2A_PUBLICATION 8 100000200 100000300 100001200 500 100000400 100000500 0 0 0 0 0 1 0 0 0\n"
    # Force stderr between two writes of a publication line. The app can
    # flush a full stdout buffer midway through one Swift print().
    for timed in (False, True):
        with TemporaryDirectory() as folder:
            path = Path(folder)
            with app["playback_streams"](path, timed) as (output, log):
                os.write(output.fileno(), first[:43])
                os.write(log.fileno(), b"RS-OUTPUT accepted=7 declined=0\n")
                os.write(output.fileno(), first[43:] + second)
            assert (path / "log").read_bytes() == b"RS-OUTPUT accepted=7 declined=0\n"
            assert (path / "stdout").read_bytes() == first + second
            with patch("builtins.print") as recorded:
                check((path / "stdout").read_bytes(), totals)
                assert recorded.call_count == 2
    with patch("builtins.print") as output:
        check(b"", totals)
        output.assert_not_called()
        check(first + second + first, totals)
        assert output.call_count == 2
        row = output.call_args_list[0][0][0]
        assert "lock 3.000, store 2.000, scan 1.000, log 90.000, other 2.999, poll 1.000" in row
        assert "copy=1 flip=0 dirty=1 resized=0 messages=2" in row
        assert "copy=0 flip=1 dirty=0" in output.call_args[0][0]
    for bad in (first, second, first + second + first.replace(b"1500 ", b"500 "),
                first.replace(b" 7 ", b" 9 ") + second, first.replace(b"1200 ", b"10 ") + second,
                first.replace(b"5000200 ", b"9000200 ") + second,
                first.replace(b"98000200 ", b"0 ") + second,
                first + second.replace(b"1 0 0 0", b"2 0 0 0"),
                first + second.replace(b" 500 ", b" 18446744073709551616 "),
                first + b"NP2A_PUBLICATION bad\n" + second):
        try:
            check(bad, totals)
        except SystemExit:
            pass
        else:
            raise AssertionError("Invalid or unrelated frame timings accepted")


check_publications()


def d3d9_pixels(software):
    """Build expected BGR rows, and exercise the boundaries on both sides of the quad."""
    rows = [bytearray.fromhex("403020") * 1024 for _ in range(768)]
    for y in range(320, 448):
        for x in range(448, 576):
            b = 255 if not software or y < 384 else 0
            g = 255 if x < 512 else 0
            r = 255 if software or (x < 512) == (y < 384) else 0
            rows[y][x*3:x*3+3] = bytes((b, g, r))
    check = app["check_d3d9_rows"]
    check(rows, software)
    for x, y in ((0, 0), (447, 320), (448, 320), (511, 383), (512, 384),
                 (575, 447), (576, 447), (575, 448), (1023, 767)):
        rows[y][x*3] ^= 1
        try:
            check(rows, software)
        except SystemExit as failure:
            assert f"line {y} " in str(failure)
        else:
            raise AssertionError((x, y))
        rows[y][x*3] ^= 1
    for invalid, mode in ((rows, not software), (rows[1:], software), (rows+[rows[0]], software)):
        try:
            check(invalid, mode)
        except SystemExit:
            pass
        else:
            raise AssertionError("incorrect D3D9 display accepted")

    # Reject screens from a guest that ignored an unrecognized switch.
    stamped = [row.replace(bytes.fromhex("403020"), bytes.fromhex("705030")) for row in rows]
    wide = [row.replace(bytes.fromhex("403020"), bytes.fromhex("306050")) for row in rows]
    up = [row.replace(bytes.fromhex("403020"), bytes.fromhex("605030")) for row in rows]
    xrgb = [row.replace(bytes.fromhex("403020"), bytes.fromhex("503060")) for row in rows]
    chanvs = [row.replace(bytes.fromhex("403020"), bytes.fromhex("307050")) for row in rows]
    bumpvs = [row.replace(bytes.fromhex("403020"), bytes.fromhex("305070")) for row in rows]
    bumpcube = [row.replace(bytes.fromhex("403020"), bytes.fromhex("607050")) for row in rows]
    bumpvol = [row.replace(bytes.fromhex("403020"), bytes.fromhex("705060")) for row in rows]
    normvs = [row.replace(bytes.fromhex("403020"), bytes.fromhex("506040")) for row in rows]
    mrtgamma = [row.replace(bytes.fromhex("403020"), bytes.fromhex("706030")) for row in rows]
    unormrt = [row.replace(bytes.fromhex("403020"), bytes.fromhex("304070")) for row in rows]
    for image, mode in ((rows, {}), (stamped, {"timestamp": True}),
                        (wide, {"index32": True}), (up, {"index32up": True}), (xrgb, {"xrgb": True}),
                        (unormrt, {"unormrt": True}), (mrtgamma, {"mrtgamma": True}), (normvs, {"normvs": True}), (chanvs, {"chanvs": True}),
                        (bumpvs, {"bumpvs": True}), (bumpcube, {"bumpcube": True}),
                        (bumpvol, {"bumpvol": True})):
        check(image, software, **mode)
        for other in (rows, stamped, wide, up, xrgb, unormrt, mrtgamma, normvs, chanvs, bumpvs, bumpcube, bumpvol):
            if image is other:
                continue
            try:
                check(other, software, **mode)
            except SystemExit:
                pass
            else:
                raise AssertionError("incorrect D3D9 background accepted")

    check = app["check_zcopy_rows"]
    blue = bytes.fromhex("ff0000")
    passed = bytes.fromhex("00ff00" if software else "0000ff")
    rows = [blue * 1024] * 384 + [(passed * 512 + blue * 512)] * 384
    check(rows, software)
    plain = [rows[-1]] * 768
    check(plain, software, masked=False)
    for wrong, masked in ((rows, False), (plain, True)):
        try:
            check(wrong, software, masked=masked)
        except SystemExit as error:
            assert "line 0 " in str(error)
        else:
            raise AssertionError(masked)
    for x, y in ((0, 0), (511, 383), (511, 384), (512, 384), (1023, 767)):
        bad = rows.copy()
        bad[y] = bytearray(bad[y])
        bad[y][3*x] ^= 1
        try:
            check(bad, software)
        except SystemExit as error:
            assert f"line {y} " in str(error)
        else:
            raise AssertionError((x, y))
    for invalid, mode in ((rows, not software), (rows[1:], software), (rows+[rows[-1]], software)):
        try:
            check(invalid, mode)
        except SystemExit:
            pass
        else:
            raise AssertionError("incorrect depth copy display accepted")

    check = app["check_texcopy_rows"]
    rows = list(app["texcopy_rows"](software))
    assert len(rows) == 768 and all(len(row) == 3072 for row in rows)
    assert rows[32][384*3:400*3] == bytes.fromhex("ffff00")*16
    assert rows[511][8*3:12*3] == bytes.fromhex("ff00ff")*4
    assert rows[370][249*3:250*3] == bytes((223,0,32))
    assert rows[375][230*3:231*3] == bytes.fromhex("000000")
    check(rows, software)
    for x, y in ((0,0), (384,32), (639,47), (8,256), (23,511), (226,240),
                 (247,370), (229,375), (797,494), (1023,767)):
        bad = rows.copy()
        bad[y] = bytearray(bad[y])
        bad[y][3*x+2] ^= 1
        try:
            check(bad, software)
        except SystemExit as error:
            assert f"line {y} " in str(error)
        else:
            raise AssertionError((x, y))
    for invalid, mode in ((rows, not software), (rows[1:], software), (rows+[rows[-1]], software)):
        try:
            check(invalid, mode)
        except SystemExit:
            pass
        else:
            raise AssertionError("incorrect texture copy display accepted")

    check = app["check_heap_rows"]
    rows = list(app["heap_rows"](software))
    check(rows, software)
    assert rows[148][196*3:197*3] == bytes((99 if software else 24,36,41))
    assert rows[235][276*3:277*3] == bytes((189 if software else 115,243,16))
    assert rows[619][827*3:828*3] == bytes((198 if software else 123,247,189))
    for x, y in ((0,0), (196,148), (276,235), (827,619), (1023,767)):
        bad = rows.copy()
        bad[y] = bytearray(bad[y])
        bad[y][3*x] ^= 1
        try:
            check(bad, software)
        except SystemExit as error:
            assert f"line {y} " in str(error)
        else:
            raise AssertionError((x, y))

    for scene, colours in (("pair565", ("ff0000", "0000ff", "00ffff", "00ff00")),
                           ("pairaa", ("181cff", "00ffff", "00ff00", "ff0000"))):
        check = app[f"check_{scene}_rows"]
        a, b, c, d = (bytes.fromhex(rgb)*512 for rgb in colours)
        rows = [a+b]*384 + [c+d]*384
        check(rows)
        for x, y in ((0,0), (511,383), (512,383), (511,384), (512,384), (1023,767)):
            bad = rows.copy()
            bad[y] = bytearray(bad[y])
            bad[y][3*x+1] ^= 1
            try:
                check(bad)
            except SystemExit as error:
                assert f"line {y} " in str(error)
            else:
                raise AssertionError((x, y))

    check = app["check_shadow_rows"]
    rows = list(app["shadow_rows"](software))
    check(rows, software)
    assert rows[0][:3] == bytes([48 if software else 175])*3
    assert rows[192][384:387] == bytes([64 if software else 191])*3
    assert rows[767][-3:] == bytes([32 if software else 159])*3
    for x, y in ((0,0), (127,191), (128,192), (255,383), (256,384), (1023,767)):
        bad = rows.copy()
        bad[y] = bytearray(bad[y])
        bad[y][3*x] ^= 1
        try:
            check(bad, software)
        except SystemExit as error:
            assert f"line {y} " in str(error)
        else:
            raise AssertionError((x, y))

    check = app["check_pcfvs_rows"]
    rows = list(app["pcfvs_rows"](software))
    check(rows, software)
    white, red, green = bytes([255])*3, bytes.fromhex("0000ff"), bytes.fromhex("00ff00")
    assert rows[0][341*3:343*3] == (red if software else white) + white
    assert rows[307][:3] == (red if software else white)
    assert rows[308][:3] == (white if software else green)
    assert rows[-1][-3:] == (green if software else bytes(3))
    bad = rows.copy()
    bad[308] = rows[307]
    try:
        check(bad, software)
    except SystemExit as error:
        assert "line 308 " in str(error)
    else:
        raise AssertionError("accepted a shifted shadow")

    check = app["check_pcf_rows"]
    u32 = list(app["pcf_rows"](software, unorm32=True))
    check(u32, software, unorm32=True)
    assert [u32[y][0] for y in (384, 480, 576, 672)] == [128, 64, 255, 191]
    assert [sum(u32[y][i*768] == 255 for i in range(4)) for y in (0, 96, 192, 288)] == [2, 4, 3, 1]
    f24 = list(app["pcf_rows"](software, float24=True))
    check(f24, software, float24=True)
    assert [f24[y][0] for y in (384, 480, 576, 672)] == [255, 64, 128, 191]
    assert [sum(f24[y][i*768] == 255 for i in range(4)) for y in (0, 96, 192, 288)] == [2, 3, 2, 3]
    floating = list(app["pcf_rows"](software, floating=True))
    check(floating, software, floating=True)
    assert [floating[y][0] for y in (384, 480, 576, 672)] == [255, 191, 128, 64]
    assert [sum(floating[y][i*768] == 255 for i in range(4)) for y in (0, 96, 192, 288)] == [3, 2, 3, 2]
    rows = list(app["pcf_rows"](software))
    check(rows, software)
    assert [rows[0][768*i] for i in range(4)] == ([255, 255, 0, 255] if software else [255, 255, 255, 0])
    packed = list(app["pcf_rows"](software, True))
    check(packed, software, True)
    assert [packed[384][768*i] for i in range(4)] == [255, 255, 191, 191]
    assert [packed[480][768*i] for i in range(4)] == [191, 191, 128, 128]
    for wrong, flag in ((rows, True), (packed, False)):
        try:
            check(wrong, software, flag)
        except SystemExit as error:
            assert "line 384 " in str(error)
        else:
            raise AssertionError("accepted a different PCF map")
    assert [rows[y][0] for y in (384, 480, 576, 672)] == [191, 128, 64, 0]
    for x, y in ((0,0), (255,95), (256,96), (511,383), (512,384), (768,576), (1023,767)):
        bad = rows.copy()
        bad[y] = bytearray(bad[y])
        bad[y][3*x+2] ^= 1
        try:
            check(bad, software)
        except SystemExit as error:
            assert f"line {y} " in str(error)
        else:
            raise AssertionError((x, y))

    check = app["check_square_rows"]
    rows = list(app["square_rows"](software))
    bottom = bytes.fromhex("00ff00" if software else "ff00ff")
    assert len(rows) == 768 and all(len(row) == 3072 for row in rows)
    def bgr(color):
        return color.to_bytes(3, "little")
    assert rows[18][3*256:] == bgr(0xffff00) * 768
    assert rows[19][:6] == bgr(0x0000ff) + bgr(0x00ffff) and rows[19][3*256:] == bottom*768
    assert rows[271][3*384:3*400] == bgr(0x0000ff) * 16
    assert rows[447][3*448:3*640] == bgr(0xffff00) * 192
    assert rows[448][3*448:3*640] == bottom*192
    check(rows, software)
    for x, y in ((0,16), (1,18), (255,19), (256,19), (1023,23), (384,256),
                 (400,271), (447,320), (448,447), (448,448), (639,511), (640,512)):
        bad = rows.copy()
        bad[y] = bytearray(bad[y])
        bad[y][3*x] ^= 1
        try:
            check(bad, software)
        except SystemExit as error:
            assert f"line {y} " in str(error)
        else:
            raise AssertionError((x, y))

    check = app["check_rtmip_rows"]
    rows = list(app["rtmip_rows"](software))
    assert len(rows) == 768 and all(len(row) == 3072 for row in rows)
    assert rows[272][3*240:3*248] == bytes.fromhex("0000ff")*8
    assert rows[280][3*248:3*288] == bytes.fromhex("ffffff")*40
    assert rows[304][3*272:3*304] == bytes.fromhex("ff00ff" if software else "00ff00")*32
    assert rows[480][3*752:3*784] == bytes.fromhex("00ffff" if software else "ff0000")*32
    check(rows, software)
    for x, y in ((0,0), (240,272), (248,280), (272,304), (312,351),
                 (639,415), (736,479), (752,480), (783,495), (1023,767)):
        bad = rows.copy()
        bad[y] = bytearray(bad[y])
        bad[y][3*x] ^= 1
        try:
            check(bad, software)
        except SystemExit as error:
            assert f"line {y} " in str(error)
        else:
            raise AssertionError((x, y))
    for invalid, mode in ((rows, not software), (rows[1:], software), (rows+[rows[-1]], software)):
        try:
            check(invalid, mode)
        except SystemExit:
            pass
        else:
            raise AssertionError("incorrect mip target display accepted")


for sw in (False, True):
    # Construct the four tiles as runs rather than duplicating the
    # per-pixel classifier in the guest or screen reader.
    for dx9 in (False, True):
        check = app["check_aa_rows"]
        bg = bytes.fromhex("ff0000")
        rows = [bg * 1024] * 768
        for i in range(64):
            tri = bg * 32 + b"\xff\xff\xff" * (64 - i)
            top = tri + (bytes.fromhex("ff8080") + bg * (i - 1) if i else b"")
            blend = bytes.fromhex("0000ff" if dx9 else "0040bf")
            center = bytes.fromhex("ffff00" if sw else "00ffff") if 16 <= i < 48 else bg
            rows[i + 32] = top + blend * 64 + bg * 864
            rows[i + 96] = tri + bg * (i + 16) + center * 32 + bg * 880
        check(rows, dx9, sw)
        nine = rows.copy()
        for i in range(64):
            top = nine[i+32][:3*96]
            if i:
                top = top[:3*(96-i)] + bytes.fromhex("ff5555") + bg*(i-1)
            nine[i+32] = top + bytes.fromhex("001ce3")*64 + bg*864
        check(nine, dx9, sw, nine=True)
        legacy = nine.copy()
        for i in range(32, 96):
            legacy[i] = nine[i][:3*96] + bytes.fromhex("001ce2")*64 + bg*864
        check(legacy, dx9, sw, nine=True, legacy=True)
        check(rows, dx9, sw, legacy=True)
        for picture, truncate in ((nine, True), (legacy, False)):
            try:
                check(picture, dx9, sw, nine=True, legacy=truncate)
            except SystemExit:
                pass
            else:
                raise AssertionError("Wrong 9x resolve rounding accepted")
        for invalid, expected_nine in ((rows, True), (nine, False)):
            try:
                check(invalid, dx9, sw, nine=expected_nine)
            except SystemExit:
                pass
            else:
                raise AssertionError("Accepted the wrong sample pattern")
        cuts = rows.copy()
        for start, first, last in ((96, 112, 145), (144, 112, 128), (144, 139, 160),
                                   (112, 96, 105), (112, 153, 160), (128, 96, 105), (128, 153, 160)):
            for y in range(start, start+16):
                cuts[y] = cuts[y][:3*first] + b"\xff" * (3*(last-first)) + cuts[y][3*last:]
        check(cuts, dx9, sw, cutouts=True)
        bad = cuts.copy()
        bad[96] = bad[96][:336] + bytes.fromhex("ff8484") + bad[96][339:]
        try:
            check(bad, dx9, sw, cutouts=True)
        except SystemExit as error:
            assert "line 96" in str(error)
        else:
            raise AssertionError("per-sample alpha cutout incorrectly accepted")
        # One sample of the first (magenta) depth pass survived.
        bad = cuts.copy()
        stale = bytes.fromhex("ffbf40" if sw else "40bfff")
        bad[112] = bad[112][:336] + stale + bad[112][339:]
        try:
            check(bad, dx9, sw, cutouts=True)
        except SystemExit as error:
            assert "line 112" in str(error)
        else:
            raise AssertionError("mismatched multisample depth incorrectly accepted")
        bad = cuts.copy()
        bad[128] = bad[128][:312] + bytes.fromhex("ff8080") + bad[128][315:]
        try:
            check(bad, dx9, sw, cutouts=True)
        except SystemExit as error:
            assert "line 128" in str(error)
        else:
            raise AssertionError("per-sample vertex alpha incorrectly accepted")
        # The last window is 512x384 at (265,197). Keep a different
        # desktop colour on all sides and include the final client row.
        desk = bytes.fromhex("363636")
        window = [desk * 1024] * 768
        for y in range(384):
            window[197+y] = desk * 265 + rows[y][:512*3] + desk * 247
        check(window, dx9, sw, True)
        for x, y in ((265, 197), (360, 230), (776, 580)):
            original = window[y]
            k = x * 3
            window[y] = original[:k] + desk + original[k+3:]
            try:
                check(window, dx9, sw, True)
            except SystemExit as failure:
                assert f"line {y}" in str(failure)
            else:
                raise AssertionError((x, y))
            window[y] = original
        for x, y in ((31, 32), (95, 33), (96, 95), (95, 97), (112, 112), (1023, 767)):
            row = rows[y]
            k = x * 3
            rows[y] = row[:k] + bytes([row[k] ^ 1]) + row[k+1:]
            try:
                check(rows, dx9, sw)
            except SystemExit as failure:
                assert f"line {y}" in str(failure)
            else:
                raise AssertionError((x, y))
            rows[y] = row
        for partial, api, vp in ((rows[:-1], dx9, sw), (rows, not dx9, sw), (rows, dx9, not sw)):
            try:
                check(partial, api, vp)
            except SystemExit:
                pass
            else:
                raise AssertionError("incorrect multisample display accepted")

    d3d9_pixels(sw)


with TemporaryDirectory() as folder:
    path = Path(folder)
    for mode, ends, draws in (("zcopy", 66, 348), ("zcopy1", 12, 84), ("zcopy9", 12, 3252), ("zcopy24f", 12, 732), ("zcopy32", 12, 552)):
        for renderer in ("metal", "cpu"):
            for de, dd, df in ((-1, 0, 0), (1, 0, 0), (0, -1, 0), (0, 1, 0), (0, 0, -2), (0, 0, 2), (0, 0, 0)):
                gpu = renderer == "metal"
                faces = 2 * draws + df
                (path / "log").write_text(f"RS8 ends={ends+de} draws={draws+dd} batches={draws if gpu else 0} "
                                          f"metal={faces if gpu else 0} direct={0 if gpu else faces} "
                                          "replays=0 replayed=0 refused=0\n")
                try:
                    app["check_raster"](path, 0, renderer, d3d9=True, **{mode: True})
                except SystemExit as error:
                    assert (de or dd or df) and "Incomplete" in str(error)
                else:
                    assert not (de or dd or df)
    for renderer in ("metal", "cpu"):
        for de, dd, df in ((-1, 0, 0), (1, 0, 0), (0, -1, 0), (0, 1, 0), (0, 0, -2), (0, 0, 2), (0, 0, 0)):
            gpu = renderer == "metal"
            faces = 96 + df
            (path / "log").write_text(f"RS8 ends={24+de} draws={48+dd} batches={48 if gpu else 0} "
                                      f"metal={faces if gpu else 0} direct={0 if gpu else faces} "
                                      "replays=0 replayed=0 refused=0\n")
            for mode in ("timestamp", "index32", "xrgb"):
                try:
                    app["check_raster"](path, 0, renderer, d3d9=True, **{mode: True})
                except SystemExit as error:
                    assert (de or dd or df) and "Incomplete" in str(error)
                else:
                    assert not (de or dd or df)
    for mode, ends, draws in (("mrtgamma", 48, 72), ("unormrt", 30, 96), ("normvs", 36, 384), ("chanvs", 36, 528), ("bumpvs", 36, 288),
                              ("bumpcube", 42, 1848), ("bumpvol", 48, 408)):
        for renderer in ("metal", "cpu"):
            for de, dd, df in ((-1, 0, 0), (1, 0, 0), (0, -1, 0), (0, 1, 0), (0, 0, -2), (0, 0, 2), (0, 0, 0)):
                gpu = renderer == "metal"
                faces = 2*draws + df
                (path / "log").write_text(f"RS8 ends={ends+de} draws={draws+dd} batches={draws if gpu else 0} "
                                          f"metal={faces if gpu else 0} direct={0 if gpu else faces} "
                                          "replays=0 replayed=0 refused=0\n")
                try:
                    app["check_raster"](path, 0, renderer, d3d9=True, **{mode: True})
                except SystemExit as error:
                    assert (de or dd or df) and "Incomplete" in str(error)
                else:
                    assert not (de or dd or df)
    for renderer in ("metal", "cpu"):
        for de, dd, df in ((-1, 0, 0), (1, 0, 0), (0, -1, 0), (0, 1, 0), (0, 0, -2), (0, 0, 2), (0, 0, 0)):
            gpu = renderer == "metal"
            faces = 72 + df
            (path / "log").write_text(f"RS8 ends={18+de} draws={36+dd} batches={36 if gpu else 0} "
                                      f"metal={faces if gpu else 0} direct={0 if gpu else faces} "
                                      "replays=0 replayed=0 refused=0\n")
            try:
                app["check_raster"](path, 0, renderer, d3d9=True, texcopy=True)
            except SystemExit as error:
                assert (de or dd or df) and "Incomplete" in str(error)
            else:
                assert not (de or dd or df)
    for renderer in ("metal", "cpu"):
        for de, dd, df in ((-1, 0, 0), (1, 0, 0), (0, -1, 0), (0, 1, 0), (0, 0, -2), (0, 0, 2), (0, 0, 0)):
            gpu = renderer == "metal"
            faces = 276 + df
            (path / "log").write_text(f"RS8 ends={12+de} draws={138+dd} batches={138 if gpu else 0} "
                                      f"metal={faces if gpu else 0} direct={0 if gpu else faces} "
                                      "replays=0 replayed=0 refused=0\n")
            try:
                app["check_raster"](path, 0, renderer, d3d9=True, rtmip=True)
            except SystemExit as error:
                assert (de or dd or df) and "Incomplete" in str(error)
            else:
                assert not (de or dd or df)
    for probe, count, ends in (("square", 30, 12), ("pair565", 30, 12), ("pairaa", 276, 6),
                               ("shadow", 192, 12), ("pcf", 264, 24), ("pcfvs", 42, 12)):
        for renderer in ("metal", "cpu"):
            for de, dd, df in ((-1, 0, 0), (1, 0, 0), (0, -1, 0), (0, 1, 0), (0, 0, -2), (0, 0, 2), (0, 0, 0)):
                gpu = renderer == "metal"
                faces = (1848 if gpu and probe == "pairaa" else 2*count) + df
                (path / "log").write_text(f"RS8 ends={ends+de} draws={count+dd} batches={count if gpu else 0} "
                                          f"metal={faces if gpu else 0} direct={0 if gpu else faces} "
                                          "replays=0 replayed=0 refused=0\n")
                try:
                    app["check_raster"](path, 0, renderer, d3d9=True, **{probe: True})
                except SystemExit as error:
                    assert (de or dd or df) and "Incomplete" in str(error)
                else:
                    assert not (de or dd or df)
    for renderer in ("metal", "cpu"):
        for de, dd, df in ((-1, 0, 0), (1, 0, 0), (0, -1, 0), (0, 1, 0), (0, 0, -2), (0, 0, 2), (0, 0, 0)):
            gpu = renderer == "metal"
            faces = 1968 + df
            (path / "log").write_text(f"RS8 ends={18+de} draws={984+dd} batches={48 if gpu else 0} "
                                      f"metal={faces if gpu else 0} direct={0 if gpu else faces} "
                                      "replays=0 replayed=0 refused=0\n")
            try:
                app["check_raster"](path, 0, renderer, d3d9=True, heap=True)
            except SystemExit as error:
                assert (de or dd or df) and "Incomplete" in str(error)
            else:
                assert not (de or dd or df)
    for dx9, frames, draws, metal, direct in ((False, 24, 120, 648, 288), (True, 28, 136, 768, 328),
                                              (False, 12, 60, 972, 144), (True, 15, 69, 1113, 165),
                                              (False, 24, 168, 936, 384), (True, 28, 192, 1104, 440),
                                              (True, 32, 148, 836, 356), (True, 34, 154, 870, 370),
                                              (True, 34, 162, 886, 378),
                                              (False, 24, 432, 75528, 25248), (True, 28, 500, 88128, 29448),
                                              (False, 72, 180, 768, 408), (True, 76, 196, 888, 448),
                                              (False, 4, 20, 108, 48), (True, 8, 36, 228, 88),
                                              (True, 0, 36, 228, 88)):
        for renderer in ("metal", "cpu"):
            for n, calls, delta, refused in ((frames, draws, 0, 0), (abs(frames-1), draws, 0, 0),
                                              (frames, draws+1, 0, 0), (frames, draws, -1, 0),
                                              (frames, draws, 0, 1)):
                gpu = renderer == "metal"
                (path / "log").write_text(f"RS8 ends={n} draws={calls} batches={int(gpu)} "
                                          f"metal={metal+delta if gpu else 0} direct={0 if gpu else direct+delta} "
                                          f"replays=0 replayed=0 refused={refused}\n")
                try:
                    app["check_raster"](path, 0, renderer, d3d9=dx9, aa=True, chain=frames > 48,
                                         resolve=draws in (148, 154, 162), centroid=draws == 162,
                                         aatex=draws in (432, 500), aa_stencil=draws in (168, 192), aa9=frames in (12, 15),
                                         resolve_alpha=draws in (154, 162), aawin=frames < 10, aargb=frames == 0)
                except SystemExit:
                    assert (n, calls, delta, refused) != (frames, draws, 0, 0)
                else:
                    assert (n, calls, delta, refused) == (frames, draws, 0, 0)

    for d3d9, frames, draws, faces in ((False, 18, 216, 6912), (True, 24, 48, 96)):
        (path / "log").write_bytes(b"")
        try:
            app["check_raster"](path, 0, "auto", d3d9=d3d9, depth24=True)
        except SystemExit as error:
            assert "Expected one RS8 diagnostic interval" in str(error)
        else:
            raise AssertionError("D24X8 requires a complete log")
        checks = [("lines", 24, 216), ("polygon", 36 if d3d9 else 24, 444 if d3d9 else 252)]
        if d3d9:
            checks.append(("lineaa", 24, 108))
        for mode, packets, expected in checks:
            for calls, extra in ((packets-1, expected), (packets, expected-2),
                                 (packets, expected+2), (packets, expected)):
                (path / "log").write_text(f"RS8 ends={frames+6} draws={draws+calls} batches=6 "
                                          f"metal={faces+extra} direct=0 replays=0 replayed=0 refused=0\n")
                try:
                    app["check_raster"](path, 0, "metal", d3d9=d3d9, **{mode: True})
                except SystemExit as error:
                    assert (calls < packets or extra != expected) and "Incomplete RS8 draw stream" in str(error)
                else:
                    assert calls == packets and extra == expected
        for probe, count, triangles in (("lockz", 6, 2), ("depth24", 30, 2),
                                        ("palette", 96 if d3d9 else 24, 2), ("tween", 72, 2), ("texblend", 216, 2), ("texargs", 216, 2), ("premod", 216, 2),
                                        ("pixel_fog", 48, 16)):
            ends = frames + (18 if probe == "tween" else 24 if d3d9 and probe == "palette" else 6)
            for calls in (0, count - 1, count, count + 1):
                (path / "log").write_text(f"RS8 ends={ends} draws={draws+calls} batches=6 "
                                          f"metal={faces+triangles*calls} direct=0 replays=0 replayed=0 refused=0\n")
                try:
                    app["check_raster"](path, 0, "metal", d3d9=d3d9, **{probe: True})
                except SystemExit as error:
                    assert calls != count and "Incomplete RS8 draw stream" in str(error)
                else:
                    assert calls == count
    # Even internally consistent counters are too short with a lost Reset.
    for renderer in ("cpu", "metal"):
        for ends in (16, 17, 18, 112, 113, 114):
            minimum = 113 if ends >= 112 else 17
            faces = 8192 * ends
            batches, metal, direct = (ends, faces, 0) if renderer == "metal" else (0, 0, faces)
            stream = (f"RS8 ends={ends} draws={128*ends} batches={batches} metal={metal} "
                      f"direct={direct} replays=0 replayed=0 refused=0\n")
            for broken in (stream, stream.replace(f"draws={128*ends}", f"draws={128*ends-1}"),
                           stream.replace(f"={faces} ", f"={faces-1} "), stream.replace("refused=0", "refused=1"),
                           stream.replace("replays=0", "replays=1"), stream.replace("replayed=0", "replayed=1")):
                (path / "log").write_text(broken)
                try:
                    app["check_raster"](path, 0, renderer, d3d9=True, taps=True, taps_all=minimum == 113)
                except SystemExit as error:
                    assert (ends < minimum or broken != stream) and "Incomplete Taps" in str(error), error
                else:
                    assert ends >= minimum and broken == stream
    base_log = "RS8 ends=24 draws=48 batches=24 metal=96 direct=0 replays=0 replayed=0 refused=0\n"
    depth = "RS8 ends=42 draws=60 batches=36 metal=120 direct=0 replays=0 replayed=0 refused=0\n"
    for stream in (depth.replace("ends=42", "ends=41"), depth.replace("draws=60", "draws=59"),
                   depth.replace("metal=120", "metal=118"), depth.replace("refused=0", "refused=1"), depth):
        (path / "log").write_text(stream)
        try:
            app["check_raster"](path, 0, "metal", d3d9=True, d32f=True)
        except SystemExit as error:
            assert stream != depth and "Incomplete" in str(error)
        else:
            assert stream == depth
    counts = "RS8 YUV yuy2=27 uyvy=27 linear=24\n"
    for stream in (base_log, base_log + counts * 2, base_log + counts.replace("27", "26", 1),
                   base_log + counts.replace("uyvy=27", "uyvy=28"), base_log + counts.replace("24", "23"),
                   base_log.replace("ends=24", "ends=25") + counts, base_log + counts):
        (path / "log").write_text(stream)
        try:
            app["check_raster"](path, 0, "metal", d3d9=True, yuv=True)
        except SystemExit as error:
            assert stream != base_log + counts and "Incomplete" in str(error)
        else:
            assert stream == base_log + counts
    for mode, target in (("unorm", (72, 432, 864)), ("snorm", (78, 264, 528)), ("cx", (78, 156, 312)),
                         ("p8", (30, 240, 480)), ("yuvtex", (30, 240, 480)), ("rgbpair", (30, 144, 288)),
                         ("srgbtex", (30, 456, 912)),
                         ("volnpot", (114, 2358, 4716)), ("cubenpot", (78, 4584, 9168)),
                         ("auto16", (216, 1392, 2784)), ("autoch", (504, 3408, 6816)),
                         ("noautoch", (216, 1392, 2784)),
                         ("autowide", (216, 1392, 2784)), ("noautowide", (216, 1392, 2784)),
                         ("autosign", (408, 2736, 5472)), ("noautosign", (216, 1392, 2784)),
                         ("autofp", (312, 2064, 4128)), ("noautofp", (216, 1392, 2784)),
                         ("wrap", (48, 144, 288)), ("wrapfallback", (48, 144, 288)),
                         ("wrap3", (48, 144, 288)), ("wrap3fallback", (48, 144, 288)),
                         ("fixed8", (48, 144, 288)), ("fixed6", (48, 144, 288)), ("fixeduv", (48, 144, 288)),
                         ("volaniso", (60, 120, 240)), ("volfallback", (60, 120, 240)),
                         ("cubeaniso", (42, 168, 6384)), ("psmip", (42, 2352, 4704)), ("sprite", (36, 60, 24672)),
                         ("bumpmip", (48, 72, 144)), ("viewport", (48, 72, 144)),
                         ("fptex", (78, 720, 1440)), ("fprt", (114, 792, 1584)), ("fpmrt", (90, 792, 1584))):
        n, c, t = target
        wrong = [(n-1,c,t), (n,c-1,t), (n,c,t-2)]
        if mode in ("unorm", "snorm", "cx", "p8", "yuvtex", "rgbpair", "srgbtex", "volnpot", "cubenpot", "auto16", "autoch", "noautoch", "autowide", "noautowide", "autofp", "noautofp", "autosign", "noautosign", "cubeaniso", "volaniso", "volfallback", "wrap", "wrapfallback", "wrap3", "wrap3fallback", "fixed8", "fixed6", "fixeduv", "psmip", "sprite", "bumpmip", "viewport"):
            wrong.extend(((n+1,c,t), (n,c+1,t)))
        if mode == "fpmrt":
            wrong.append((114,c,t))  # /fprt with only individual surfaces
        for frames, draws, faces in [*wrong, target]:
            (path / "log").write_text(f"RS8 ends={frames} draws={draws} batches={frames} metal={faces} "
                                      "direct=0 replays=0 replayed=0 refused=0\n")
            try:
                app["check_raster"](path, 0, "metal", d3d9=True, **{mode: True})
            except SystemExit as error:
                assert (frames, draws, faces) != target and "Incomplete RS8 draw stream" in str(error)
            else:
                assert (frames, draws, faces) == target
    for faces in (24672, 49247, 49248):
        (path / "log").write_text(f"RS8 ends=36 draws=60 batches=0 metal=0 direct={faces} "
                                  "replays=0 replayed=0 refused=0\n")
        try:
            app["check_raster"](path, 0, "cpu", d3d9=True, sprite=True)
        except SystemExit as error:
            assert faces != 49248 and "Incomplete RS8 draw stream" in str(error)
        else:
            assert faces == 49248
    for n, ddi9, valid in ((18, False, False), (24, False, True), (25, False, False),
                           (24, True, False), (30, False, False), (30, True, True), (31, True, False)):
        (path / "log").write_text(f"RS8 ends={n} draws={2*n} batches={n} metal={4*n} direct=0 "
                                  "replays=0 replayed=0 refused=0\n")
        try:
            app["check_raster"](path, 0, "metal", d3d9=True, ddi9=ddi9)
        except SystemExit as error:
            assert not valid and "Incomplete RS8 draw stream" in str(error)
        else:
            assert valid
    for n, draws, faces, valid in ((30,60,120,False), (29,66,132,False), (30,65,132,False),
                                   (30,66,130,False), (30,66,132,True), (30,66,134,False)):
        (path / "log").write_text(f"RS8 ends={n} draws={draws} batches={n} metal={faces} direct=0 "
                                  "replays=0 replayed=0 refused=0\n")
        try:
            app["check_raster"](path, 0, "metal", d3d9=True, ddi9=True, surfaces=True)
        except SystemExit as error:
            assert not valid and "Incomplete RS8 draw stream" in str(error)
        else:
            assert valid
    for faces in (132, 144):
        (path / "log").write_text(f"RS8 ends=30 draws=72 batches=0 metal=0 direct={faces} "
                                  "replays=0 replayed=0 refused=0\n")
        try:
            app["check_raster"](path, 0, "cpu", d3d9=True, ddi9=True, surfaces=True, software=True)
        except SystemExit as error:
            assert faces == 132 and "Incomplete RS8 draw stream" in str(error)
        else:
            assert faces == 144
    for draws, faces, valid in ((66, 132, True), (67, 132, False), (66, 144, False), (66, 130, False)):
        (path / "log").write_text(f"RS8 ends=30 draws={draws} batches=0 metal=0 direct={faces} "
                                  "replays=0 replayed=0 refused=0\n")
        try:
            app["check_raster"](path, 0, "cpu", d3d9=True, ddi9=True, surfaces=True, software=True)
        except SystemExit as error:
            assert not valid and "Incomplete RS8 draw stream" in str(error)
        else:
            assert valid
    # A run missing the mirrored texture scenes used to pass with
    # 42 swaps and 75 triangles. Check the actual submission counts.
    for combine, expected in ((False, (84, 69, 153, 9)), (False, (90, 69, 153, 69)),
                              (True, (150, 117, 249, 117)), (False, (120, 99, 213, 9)),
                              (False, (126, 99, 213, 99)), (False, (114, 96, 207, 9)),
                              (False, (120, 96, 207, 96)), (False, (108, 87, 189, 9)),
                              (False, (114, 87, 189, 87)), (False, (72, 54, 144, 54)),
                              (False, (135, 108, 231, 108)), (False, (99, 84, 273, 9)),
                              (False, (105, 84, 273, 84)), (False, (108, 93, 201, 9)),
                              (False, (114, 93, 201, 93))):
        for i in range(4):
            for change in (0, -1, 1):
                values = list(expected)
                values[i] += change
                ends, draws, faces, shaders = values
                (path / "log").write_text(f"RS-GPU frame={draws} ns=1 pixel_shaders={shaders}\n"
                                          f"RS8 ends={ends} draws={draws} batches=3 metal={faces} "
                                          "direct=0 replays=0 replayed=0 refused=0\n")
                try:
                    app["check_raster"](path, 0, "metal", glide=True, mesafx=True,
                                        mesafx_combine=combine, mesafx_s3tc=expected[1] == 99,
                                        mesafx_fxt1=expected[1] == 96, mesafx_ycbcr=expected[1] == 87,
                                        mesafx_rgba=expected[1] == 54, mesafx_large=expected[1] == 108,
                                        mesafx_fog=expected[1] == 84, mesafx_blend=expected[1] == 93)
                except SystemExit:
                    assert change
                else:
                    assert not change
    # A copy to a desktop window has no full-screen flip records.
    for ends, draws, faces in ((27, 27, 72), (26, 27, 72), (27, 28, 72), (27, 27, 70)):
        (path / "log").write_text(f"RS8 ends={ends} draws={draws} batches=15 metal={faces} "
                                  "direct=0 replays=0 replayed=0 refused=0\n")
        complete = (ends, draws, faces) == (27, 27, 72)
        try:
            app["check_raster"](path, 0, "metal", glide=True, mesafx=True, mesafx_window=True)
        except SystemExit:
            assert not complete
        else:
            assert complete

    desktop = [bytes(3 * 1024)] * 768
    colors = bytes((212,129,23)), bytes((217,192,29)), bytes((66,192,247)), bytes((101,64,215)), bytes((124,206,33))
    for y in range(104, 504):
        row = bytearray(desktop[y])
        row[432:2352] = colors[0] * 640
        if 204 <= y < 404:
            left = 1 if y < 304 else 3
            row[672:1392] = colors[left] * 240
            row[1392:2112] = colors[left+1] * 240
        desktop[y] = row
    app["check_mesafx_rows"](desktop, False, True)
    for x, y in ((144, 104), (223, 204), (464, 303), (463, 304), (783, 503)):
        desktop[y][3*x] ^= 1
        try:
            app["check_mesafx_rows"](desktop, False, True)
        except SystemExit:
            pass
        else:
            raise AssertionError("damaged MesaFX window accepted")
        desktop[y][3*x] ^= 1

    for ends, draws, faces, shaders in ((75, 60, 135, 9), (66, 51, 117, 9), (54, 42, 99, 9),
                                        (42, 30, 75, 9), (72, 36, 108, 36), (84, 69, 153, 69), (90, 69, 153, 9),
                                        (144, 117, 249, 117), (150, 117, 249, 69),
                                        (120, 99, 213, 99), (126, 99, 213, 9),
                                        (114, 96, 207, 96), (120, 96, 207, 9),
                                        (108, 87, 189, 87), (114, 87, 189, 9),
                                        (99, 84, 273, 84), (105, 84, 273, 9),
                                        (108, 93, 201, 93), (114, 93, 201, 9)):
        (path / "log").write_text(f"RS-GPU frame={draws} ns=1 pixel_shaders={shaders}\n"
                                  f"RS8 ends={ends} draws={draws} batches=3 metal={faces} "
                                  "direct=0 replays=0 replayed=0 refused=0\n")
        try:
            app["check_raster"](path, 0, "metal", glide=True, mesafx=True,
                                mesafx_rgba=ends == 72,
                                mesafx_combine=draws == 117, mesafx_s3tc=draws == 99,
                                mesafx_fxt1=draws == 96, mesafx_ycbcr=draws == 87,
                                mesafx_fog=draws == 84, mesafx_blend=draws == 93)
        except SystemExit:
            pass
        else:
            raise AssertionError("inconsistent MesaFX trace accepted")

    for flag, valid in (("glide_dxt", (12, 192, 702)), ("glide_video", (12, 186, 702)),
                        ("glide_blend16", (23, 192, 1440)), ("glide_argb1555", (18, 48, 99)), ("glide_ss2", (17, 14, 50)),
                        ("glide_ss2a1", (17, 14, 50)), ("glide_ss2a8", (17, 14, 50)),
                        ("glide_ss4", (25, 17, 106)), ("glide_ss4a1", (25, 17, 106)),
                        ("glide_ss4a8", (25, 17, 106)),
                        ("glide_ss8", (25, 17, 212)), ("glide_ss8a1", (25, 17, 212)),
                        ("glide_ss8a8", (25, 17, 212)),
                        ("glide_rgba", (18, 48, 144)), ("glide_history32", (102, 48, 144)),
                        ("glide_nostipple32", (18, 48, 144)),
                        ("glide_pixel", (45, 159, 534)),
                        ("glide_prefog", (6, 69, 144)), ("glide_aux32", (6, 3, 144)),
                        ("glide_pipe32", (10, 2, 96)), ("glide_big", (12, 228, 894)),
                        ("glide_winbuf", (2, 2, 64)), ("glide_winpipe", (1, 1, 2)),
                        ("glide_buffer", (42, 30, 684)), ("glide_buffer15", (9, 6, 96)), ("glide_tall", (18, 18, 684))):
        e, d, f = valid
        extra = ((e+1, d, f), (e, d+1, f)) if flag == "glide_history32" else ()
        if flag == "glide_winbuf":
            extra = ((4, d, f), (3, d+1, f))
            (path / "log").write_text("RS8 ends=3 draws=2 batches=2 metal=64 direct=0 replays=0 replayed=0 refused=0\n")
            app["check_raster"](path, 0, "metal", glide=True, glide_winbuf=True)
        for ends, draws, faces in (valid, (e, d-1, f), (e-1, d, f), (e, d, f-1), (e, d, f+1), *extra):
            (path / "log").write_text(f"RS8 ends={ends} draws={draws} batches=6 metal={faces} "
                                      "direct=0 replays=0 replayed=0 refused=0\n")
            try:
                app["check_raster"](path, 0, "metal", glide=True, **{flag: True})
            except SystemExit:
                assert (ends, draws, faces) != valid
            else:
                assert (ends, draws, faces) == valid

    for mode, ends, draws, expected in (("glide_ss2", 17, 14, 25), ("glide_ss4", 25, 17, 31),
                                       ("glide_ss8", 25, 17, 31), ("glide_blend16", 23, 192, 384)):
        for faces in (expected - 1, expected, expected + 1, 50, 106):
            (path / "log").write_text(f"RS8 ends={ends} draws={draws} batches=0 metal=0 "
                                      f"direct={faces} replays=0 replayed=0 refused=0\n")
            try:
                app["check_raster"](path, 0, "cpu", glide=True, **{mode: True})
            except SystemExit:
                assert faces != expected
            else:
                assert faces == expected

    # Only the H5 test reads RS8888.3DF. A truncated H5 run may
    # otherwise resemble a successful run of the Glide 2 test.
    for api, expected in ((2, (12, 180, 606)), (3, (12, 192, 702))):
        e, d, f = expected
        for ends, draws, faces in (expected, (e-1, d, f), (e, d-1, f), (e, d, f-1),
                                   (12, 180, 606), (12, 192, 702)):
            (path / "log").write_text(f"RS8 ends={ends} draws={draws} batches=6 metal={faces} "
                                      "direct=0 replays=0 replayed=0 refused=0\n")
            try:
                app["check_raster"](path, 0, "metal", glide=True, glide_3df_api=api)
            except SystemExit:
                assert (ends, draws, faces) != expected
            else:
                assert (ends, draws, faces) == expected

    # An independently calculated chart must distinguish PREFOG_COLOR
    # from SRCCOLOR under fog with the alpha channel masked.
    def blend_band(row):
        band = [bytearray() for _ in range(8)]
        for a, b, tint in zip(bytes.fromhex("8f6bdb"), bytes.fromhex("689ddc"), bytes.fromhex("fcaf37")):
            s = (a, (a + tint) // 2, tint)[row]
            products = (a*b, s*b, s*s, s*(255-s), b*b, b*(255-b),
                        s*255 - b*a, s*(255-0x71) + b*a)
            for col, n in zip(band, products):
                col.append(min(255, max(0, round(n / 255))))
        return b"".join(c * 128 for c in band)

    rows = [line for i in range(3) for line in [blend_band(i)] * 256]
    app["check_glide_prefog"](rows)
    for y in (256, 767):
        wrong = list(rows)
        wrong[y] = rows[y][384:768] + rows[y][384:]
        try:
            app["check_glide_prefog"](wrong)
        except SystemExit:
            pass
        else:
            raise AssertionError("confusing source colour and pre-fog colour went undetected")

    # Independently expand the 565 values used to draw each texture.
    tones = (0x256c, 0x3634, 0x6779, 0xb7db, 0xff56, 0xfd0b, 0xe24a, 0x91af)
    def shade(v):
        b, g, r = v & 31, (v >> 5) & 63, v >> 11
        return bytes(((b << 3) | (b >> 2), (g << 2) | (g >> 4), (r << 3) | (r >> 2)))
    strips = [b"".join(shade(c) * 128 for c in (tones + tones)[i:i+8]) for i in (0, 2, 4)]
    chart = [line for line in strips for _ in range(256)]
    app["check_glide_buffer"](chart)
    for y in (0, 255, 256, 511, 512, 767):
        damaged = list(chart)
        damaged[y] = damaged[y][:1536] * 2
        try:
            app["check_glide_buffer"](damaged)
        except SystemExit:
            pass
        else:
            raise AssertionError("sampling the first texture twice went undetected")

    # The desktop outside the client area has unrelated contents.
    window = [bytes(3072)] * 768
    pink = bytes.fromhex("ff00ff")
    for y in range(130, 354):
        row = bytearray(b"\x19" * (149*3) + pink * 384 + b"\x2a" * (491*3))
        if 162 <= y < 322:
            border = (y - 162) // 40
            for x in range(4):
                left = (213 + x*64)*3
                row[left:left+192] = shade(tones[(x + 2*border) % 8]) * 64
        window[y] = row
    app["check_glide_winbuf"](window)
    for x, y in ((149, 130), (212, 162), (213, 162), (277, 201), (468, 321), (469, 321), (532, 353)):
        damaged = list(window)
        damaged[y] = bytearray(window[y])
        damaged[y][3*x+2] ^= 1
        try:
            app["check_glide_winbuf"](damaged)
        except SystemExit:
            pass
        else:
            raise AssertionError("window texture or border error went undetected")

    # Blending 128/255 red and/or green over blue, once and twice.
    for narrow in (False, True):
        if narrow:
            top = "7b0000 7b0084 7b8200 7b8284"
            bottom = "390000 3900c6 39c300 39c3c6"
        else:
            top = "7f0000 7f0080 7f8000 7f8080"
            bottom = "3f0000 3f00c0 3fc000 3fc0c0"
        client = [bytearray(3072) for _ in range(768)]
        for y in range(225):
            row = client[104+y]
            row[432:1605] = bytes.fromhex("ff0000") * 391
            if 8 <= y < 216:
                colours = top if y < 112 else bottom
                row[444:1596] = b"".join(bytes.fromhex(v) * 96 for v in colours.split())
        client[105][1602:1605] = bytes.fromhex("00ff00")
        client[328][1602:1605] = bytes.fromhex(bottom.split()[1])
        app["check_glide_winpipe"](client, narrow)
        for x, y in ((144, 104), (534, 105), (147, 112), (148, 112), (244, 215), (244, 216), (534, 328)):
            client[y][3*x] ^= 1
            try:
                app["check_glide_winpipe"](client, narrow)
            except SystemExit:
                pass
            else:
                raise AssertionError("window blend or edge error went undetected")
            client[y][3*x] ^= 1

    # Check the three expected stencil outcomes independently.
    pixels = ("f0d764 c1f689 8ff6df 77d7ff 6994ff ab7feb ff91bb ff9b71 "
              "d6bd4a a7dc6f 75dcc5 5dbde5 4f7ae5 9165d1 e577a1 e58157 "
              "bca330 8dc255 5bc2ab 43a3cb 3560cb 774bb7 cb5d87 cb673d").split()
    chart = [b"".join(bytes.fromhex(c) * 128 for c in pixels[i:i+8])
             for i in range(0, 24, 8) for _ in range(256)]
    app["check_glide_pixel"](chart)
    app["check_glide_pixel"](chart, aux32=True)
    app["check_glide_pixel"](chart, pipe32=True)
    for y, x in ((0, 0), (255, 383), (256, 384), (511, 767), (512, 768), (767, 1023)):
        damaged = list(chart)
        row = bytearray(chart[y])
        row[3*x + y % 3] ^= 1
        damaged[y] = row
        try:
            app["check_glide_pixel"](damaged)
        except SystemExit:
            pass
        else:
            raise AssertionError("single-channel stencil chart error went undetected")

    for five, wide, right, half, quarter, three_eighths in (
        (False, False, "ff0000", "840084", "bd0042", "9c0063"),
        (True, False, "ff4200", "842184", "bd3142", "9c2963"),
        (False, True, "ff2000", "801080", "bf1840", "9f1460"),
    ):
        for n, edge in ((2, half), (4, quarter), (8, three_eighths)):
            diagonal = [bytes.fromhex("0000ff") * (767-y) + bytes.fromhex(edge) +
                        bytes.fromhex(right) * (256+y) for y in range(768)]
            app["check_glide_ssaa"](diagonal, five, wide, n)
            for a1, a8, count in ((not five and not wide, five, n), (five, wide, 4 if n == 2 else 2)):
                try:
                    app["check_glide_ssaa"](diagonal, a1, a8, count)
                except SystemExit:
                    pass
                else:
                    raise AssertionError("wrong Glide surface or sample count accepted")
            for y in (0, 384, 767):
                damaged = list(diagonal)
                row = bytearray(diagonal[y])
                row[3*(767-y)] ^= 1
                damaged[y] = row
                try:
                    app["check_glide_ssaa"](damaged, five, wide, n)
                except SystemExit:
                    pass
                else:
                    raise AssertionError("single-channel diagonal error went undetected")

    restored = [bytes.fromhex("ffff00") * 80 + bytes.fromhex("00ffff") * 560] * 160
    restored += [bytes.fromhex("00ffff") * 640] * 320
    app["check_glide_restore"](restored)
    for y, offset in ((0, 0), (159, 239), (159, 240), (160, 0), (479, 1919)):
        damaged = list(restored)
        damaged[y] = bytearray(restored[y])
        damaged[y][offset] ^= 1
        try:
            app["check_glide_restore"](damaged)
        except SystemExit:
            pass
        else:
            raise AssertionError("single-channel restore error went undetected")

    narrow = [b"".join(bytes.fromhex(c) * 80 for c in
                        ("00ffff", "0000ff", "00ff00", "ffff00", "ff0000", "00ff00", "000063", "bd7b42"))] * 480
    app["check_glide_blend16"](narrow)
    for y, offset in ((0, 0), (160, 240), (319, 1679), (479, 1919)):
        damaged = list(narrow)
        damaged[y] = bytearray(damaged[y])
        damaged[y][offset] ^= 1
        try:
            app["check_glide_blend16"](damaged)
        except SystemExit:
            pass
        else:
            raise AssertionError("single-channel blend error went undetected")

    fifteen = [b"".join(bytes.fromhex(c) * 256 for c in ("214aff", "94d639", "ff8439", "42bdff"))] * 768
    app["check_glide_argb1555"](fifteen)
    for y, offset in ((0, 2), (383, 771), (384, 1537), (767, 3071)):
        damaged = list(fifteen)
        row = bytearray(fifteen[y])
        row[offset] ^= 1
        damaged[y] = row
        try:
            app["check_glide_argb1555"](damaged)
        except SystemExit:
            pass
        else:
            raise AssertionError("single-channel A1R5G5B5 error went undetected")

    # The last Glide 3 page displays RGB and the complement in BGR order.
    colours = ("4e3317 4e33f7 4eb917 4eb9f7 6a3317 6a33f7 6ab917 6ab9f7 "
               "6ab9f7 6ab917 6a33f7 6a3317 4eb9f7 4eb917 4e33f7 4e3317").split()
    rgba = [b"".join(bytes.fromhex(c) * 256 for c in colours[i:i+4])
            for i in range(0, 16, 4) for _ in range(192)]
    app["check_glide_rgba"](rgba)
    for y, channel in ((0, 0), (383, 1), (767, 2)):
        damaged = list(rgba)
        row = bytearray(rgba[y])
        row[-3 + channel] ^= 1
        damaged[y] = row
        try:
            app["check_glide_rgba"](damaged)
        except SystemExit:
            pass
        else:
            raise AssertionError("single-channel RGBA error went undetected")

    # The single-precision UV tile has three clipped triangles per
    # scene. Check both the old count and a one-face error as well.
    for faces in (504, 509, 510, 511):
        (path / "log").write_text(f"RS8 ends=12 draws=144 batches=6 metal={faces} "
                                  "direct=0 replays=0 replayed=0 refused=0\n")
        try:
            app["check_raster"](path, 0, "metal", glide=True)
        except SystemExit as error:
            assert faces != 510 and "Incomplete RS8 draw stream" in str(error)
        else:
            assert faces == 510
    for flag, valid in (("glide_stats32", (9, 90, 24, 66, 180)), ("glide_raw32", (9, 165, 24, 66, 180)),
                        ("glide_rawz32", (9, 240, 24, 66, 180)),
                        ("glide_nostats32", (0, 0, 18, 48, 144))):
        for i in range(-1, len(valid)):
            for delta in (-1, 1):
                sample = list(valid)
                if i >= 0:
                    sample[i] += delta
                if 0 <= i < 2 and not valid[i]:
                    sample[:2] = [3, 0]
                starts, reads, ends, draws, faces = sample
                counters = f"RS8 Glide counters starts={starts} reads={reads}\n" if starts else ""
                (path / "log").write_text(counters + f"RS8 ends={ends} draws={draws} batches=6 metal={faces} "
                                          "direct=0 replays=0 replayed=0 refused=0\n")
                try:
                    app["check_raster"](path, 0, "metal", glide=True, **{flag: True})
                except SystemExit:
                    assert i >= 0
                else:
                    assert i < 0
    for api, starts, reads, total in ((2, 9, 18, 546), (3, 9, 90, 546), (21, 18, 12, 12)):
        for count, faces in ((0, total), (reads-1, total), (reads, total-1), (reads, total)):
            counters = f"RS8 Glide counters starts={starts} reads={count}\n" if count else ""
            (path / "log").write_text(counters + f"RS8 ends=24 draws=159 batches=15 metal={faces} "
                                      "direct=0 replays=0 replayed=0 refused=0\n")
            try:
                app["check_raster"](path, 0, "metal", glide=True, glide_early=api == 21, glide_stats_api=api)
            except SystemExit as error:
                assert (count != reads or faces != total) and ("Glide pixel" in str(error) or "Incomplete RS8" in str(error))
            else:
                assert count == reads and faces == total
    for renderer, metal, direct, reads, ok in (
        ("metal", 546, 12, 15, True), ("cpu", 0, 558, 15, True),
        ("metal", 545, 13, 15, False), ("metal", 558, 0, 15, False),
        ("metal", 546, 12, 14, False), ("cpu", 0, 557, 15, False),
    ):
        (path / "log").write_text(f"RS8 Glide counters starts=6 reads={reads}\n"
                                  f"RS8 ends=51 draws=171 batches={21 if metal else 0} "
                                  f"metal={metal} direct={direct} replays=0 replayed=0 refused=0\n")
        try:
            app["check_raster"](path, 0, renderer, glide=True, glide_stipple=True)
        except SystemExit as error:
            assert not ok and ("Glide stipple" in str(error) or "Incomplete RS8" in str(error))
        else:
            assert ok
    for renderer, metal, direct, reads, ends, draws, ok in (
        ("metal", 168, 12, 15, 45, 69, True), ("cpu", 0, 180, 15, 45, 69, True),
        ("metal", 180, 0, 15, 45, 69, False), ("metal", 167, 13, 15, 45, 69, False),
        ("metal", 168, 12, 14, 45, 69, False), ("cpu", 0, 179, 15, 45, 69, False),
        ("metal", 168, 12, 15, 44, 69, False), ("cpu", 0, 180, 15, 46, 69, False),
        ("metal", 168, 12, 15, 45, 68, False), ("cpu", 0, 180, 15, 45, 70, False),
    ):
        (path / "log").write_text(f"RS8 Glide counters starts=6 reads={reads}\n"
                                  f"RS8 ends={ends} draws={draws} batches={57 if metal else 0} "
                                  f"metal={metal} direct={direct} replays=0 replayed=0 refused=0\n")
        try:
            app["check_raster"](path, 0, renderer, glide=True, glide_stipple32=True)
        except SystemExit:
            assert not ok
        else:
            assert ok
    tile = [bytearray(381 * 3) for _ in range(47)]
    for y in range(15, 47):
        for x in range(317, 381):
            if 0x00a7de18 >> (8 * (y & 3) + 7 - (x & 7)) & 1:
                tile[y][3*x:3*x+3] = b"\xff" * 3
    assert app["check_stipple"](tile) == 2048
    tile[15][317 * 3] = 1
    try:
        app["check_stipple"](tile)
    except SystemExit as error:
        assert "Glide stipple pixel (317, 15)" in str(error)
    else:
        raise AssertionError("Accepted wrong stipple pixel")
    for mode, faces in (("glide_key", 714), ("glide_range", 630), ("glide_mirror", 1008)):
        (path / "log").write_text(f"RS8 Glide counters starts=3 reads=0\nRS8 ends=12 draws=312 batches=6 metal={faces} "
                                  "direct=0 replays=0 replayed=0 refused=0\n")
        app["check_raster"](path, 0, "metal", glide=True, **{mode: True})
    for mode, expected in (("glide_range", 606), ("glide_fxt1", 606), ("glide_uma", 702), ("glide_combine", 798)):
        for faces in (510, expected-1, expected, expected+1):
            (path / "log").write_text(f"RS8 ends=18 draws=192 batches=12 metal={faces} "
                                      "direct=0 replays=0 replayed=0 refused=0\n")
            try:
                app["check_raster"](path, 0, "metal", glide=True, **{mode: True})
            except SystemExit as error:
                assert faces != expected and "Incomplete RS8 draw stream" in str(error)
            else:
                assert faces == expected
    for faces in (510, 606, 737, 738, 739):
        (path / "log").write_text(f"RS8 ends=12 draws=240 batches=6 metal={faces} "
                                  "direct=0 replays=0 replayed=0 refused=0\n")
        try:
            app["check_raster"](path, 0, "metal", glide=True, glide_texchroma=True)
        except SystemExit as error:
            assert faces != 738 and "Incomplete RS8 draw stream" in str(error)
        else:
            assert faces == 738
    for faces in (900, 996):
        (path / "log").write_text(f"RS8 ends=12 draws=312 batches=6 metal={faces} "
                                  "direct=0 replays=0 replayed=0 refused=0\n")
        try:
            app["check_raster"](path, 0, "metal", glide=True, glide_mirror=True)
        except SystemExit as error:
            assert faces == 900 and "Incomplete RS8 draw stream" in str(error)
        else:
            assert faces == 996
    for faces in (510, 534, 540):
        (path / "log").write_text(f"RS8 ends=27 draws=147 batches=15 metal={faces} "
                                  "direct=0 replays=0 replayed=0 refused=0\n")
        try:
            app["check_raster"](path, 0, "metal", glide=True, glide_front=True)
        except SystemExit as error:
            assert faces < 540 and "Incomplete RS8 draw stream" in str(error)
        else:
            assert faces == 540
    for early, total, minimum in ((False, 660, 270), (True, 162, 156)):
        for faces, draws in ((total-1, minimum), (total, minimum), (total+1, minimum), (total, minimum-1)):
            (path / "log").write_text(f"RS8 ends=12 draws={draws} batches=6 metal={faces} "
                                      "direct=0 replays=0 replayed=0 refused=0\n")
            try:
                app["check_raster"](path, 0, "metal", glide=True, glide_early=early, glide_mp=True)
            except SystemExit as error:
                assert (faces != total or draws < minimum) and "Incomplete RS8 draw stream" in str(error)
            else:
                assert (faces, draws) == (total, minimum)
    for early, total, minimum in ((False, 564, 144), (True, 66, 30)):
        for faces, draws in ((total-1, minimum), (total, minimum), (total+1, minimum), (total, minimum-1)):
            (path / "log").write_text(f"RS8 ends=12 draws={draws} batches=6 metal={faces} "
                                      "direct=0 replays=0 replayed=0 refused=0\n")
            try:
                app["check_raster"](path, 0, "metal", glide=True, glide_early=early, glide_dither=True)
            except SystemExit as error:
                assert (faces != total or draws < minimum) and "Incomplete RS8 draw stream" in str(error)
            else:
                assert (faces, draws) == (total, minimum)
    for early, total, minimum in ((False, 576, 153), (True, 78, 39)):
        for faces, draws in ((total-1, minimum), (total, minimum), (total+1, minimum), (total, minimum-1)):
            (path / "log").write_text(f"RS8 ends=12 draws={draws} batches=6 metal={faces} "
                                      "direct=0 replays=0 replayed=0 refused=0\n")
            try:
                app["check_raster"](path, 0, "metal", glide=True, glide_early=early, glide_alpha=True)
            except SystemExit as error:
                assert (faces != total or draws < minimum) and "Incomplete RS8 draw stream" in str(error)
            else:
                assert (faces, draws) == (total, minimum)
    # Reject the previous AA stream even if its draw count is high
    # enough. Both origins add 84 triangles, including the AA fringes.
    for api, total, minimum in ((2, 732, 192), (3, 732, 174), (21, 234, 78)):
        for faces, draws in ((total-222, minimum), (total-84, minimum), (total-1, minimum), (total, minimum),
                             (total+1, minimum), (total, minimum-1), (total, minimum+24)):
            (path / "log").write_text(f"RS8 ends=12 draws={draws} batches=6 metal={faces} "
                                      "direct=0 replays=0 replayed=0 refused=0\n")
            try:
                app["check_raster"](path, 0, "metal", glide=True, glide_early=api == 21, glide_aa_api=api)
            except SystemExit as error:
                assert (faces != total or draws < minimum) and "Incomplete RS8 draw stream" in str(error)
            else:
                assert faces == total and draws >= minimum
    for api, ends, total in ((21, 6, 6), (2, 6, 6), (3, 9, 12)):
        for count, draws, faces in ((ends-1, 3, total), (ends, 2, total), (ends, 3, total-1), (ends, 3, total)):
            (path / "log").write_text(f"RS8 ends={count} draws={draws} batches=3 metal={faces} "
                                      "direct=0 replays=0 replayed=0 refused=0\n")
            try:
                app["check_raster"](path, 0, "metal", glide=True, glide_early=api == 21, glide_restore_api=api)
            except SystemExit:
                assert (count, draws, faces) != (ends, 3, total)
            else:
                assert (count, draws, faces) == (ends, 3, total)
    for mode in ("glide_detail", "glide_multibase", "glide_fog"):
        required = {"glide_detail": 894, "glide_multibase": 798, "glide_fog": 822}[mode]
        for faces in (606, 702, required-2, required-1, required, required+1):
            (path / "log").write_text(f"RS8 ends=12 draws=216 batches=6 metal={faces} "
                                      "direct=0 replays=0 replayed=0 refused=0\n")
            try:
                app["check_raster"](path, 0, "metal", glide=True, **{mode: True})
            except SystemExit as error:
                assert faces != required and "Incomplete RS8 draw stream" in str(error)
            else:
                assert faces == required
    for ends, draws, faces in ((41, 156, 546), (48, 155, 546), (48, 156, 544), (48, 156, 546)):
        (path / "log").write_text(f"RS8 ends={ends} draws={draws} batches=24 metal={faces} "
                                  "direct=0 replays=0 replayed=0 refused=0\n")
        try:
            app["check_raster"](path, 0, "metal", glide=True, glide_triple=True)
        except SystemExit as error:
            assert (ends, draws, faces) != (48, 156, 546) and "Incomplete RS8 draw stream" in str(error)
        else:
            assert (ends, draws, faces) == (48, 156, 546)
    sizes = [(320,200),(320,240),(400,256),(400,300),(512,256),(512,384),(640,200),
             (640,350),(640,400),(640,480),(800,600),(856,480),(960,720),(1024,768)]
    records = [f"RS-GPU frame={i*2 + bits//16} ns=1 width={w} height={h} bpp={bits} flip=1 ends=1\n"
               for i, (w, h) in enumerate(sizes) for bits in (16, 32)]
    for bad in (False, True):
        stream = list(records)
        if bad:
            stream[11] = stream[10]
        (path / "log").write_text("".join(stream))
        try:
            app["check_game_modes"](path, False)
        except SystemExit as error:
            assert bad and "Unexpected presentation" in str(error)
        else:
            assert not bad
    for version in (8, 9, 21):
        expected = 42 if version == 21 else 28
        for ends, draw in ((expected, 27), (expected, 28), (expected, 29), (expected-1, 28), (expected+1, 28)):
            (path / "log").write_text(f"RS8 ends={ends} draws={draw} batches=28 metal=56 "
                                      "direct=0 replays=0 replayed=0 refused=0\n")
            try:
                app["check_raster"](path, 0, "metal", game_modes=True, d3d9=version == 9,
                                    glide=version == 21, glide_early=version == 21)
            except SystemExit as error:
                assert (draw != 28 or ends != expected) and "Incomplete mode sweep" in str(error)
            else:
                assert draw == 28 and ends == expected
    for faces in (10, 12, 14):
        (path / "log").write_text(f"RS8 ends=6 draws=6 batches=6 metal={faces} "
                                  "direct=0 replays=0 replayed=0 refused=0\n")
        try:
            app["check_raster"](path, 0, "metal", glide=True, glide_early=True)
        except SystemExit as error:
            assert faces != 12 and "Incomplete RS8 draw stream" in str(error)
        else:
            assert faces == 12
    for faces in (510, 544, 546):
        (path / "log").write_text(f"RS8 ends=18 draws=144 batches=12 metal={faces} "
                                  "direct=0 replays=0 replayed=0 refused=0\n")
        try:
            app["check_raster"](path, 0, "metal", glide=True, glide_aux16=True)
        except SystemExit as error:
            assert faces < 546 and "Incomplete RS8 draw stream" in str(error)
        else:
            assert faces == 546
    for sw, level in ((sw, level) for sw in (False, True) for level in range(13)):
        ps14, vs20, npot, ps20, output, mesh, bias, stencil, rtt, alpha, twoside, address = (
            level >= n for n in range(1, 13))
        extra = 12 * (ps14 + vs20 + 2*npot + output + mesh + bias) + 18*(ps20 + stencil) + 6*rtt
        extra += 3*alpha + 6*(twoside + address)
        draws = (84 if sw else 78) + 2 * extra - 12*ps20 + 36*output + 24*bias + 150*stencil
        draws += (30 if sw else 15)*rtt + (45 if sw else 21)*alpha
        draws += 18*twoside + 36*address
        faces = draws * 2 + 3024*mesh - (21 if sw else 0)*alpha + 36*twoside
        ends = 36 + extra
        for late, off, diff in ((0, 0, 0), (1, 0, 0), (0, -1, 0), (0, 0, -2), (0, 0, 2)):
            n = ends - late
            (path / "log").write_text(f"RS8 ends={n} draws={draws + off} batches=48 metal={faces + diff} "
                                      "direct=0 replays=0 replayed=0 refused=0\n")
            try:
                app["check_raster"](path, 0, "metal", d3d9=True, ddi9=True, surfaces=True,
                                    software=sw, ps13=True, ps14=ps14, vs20=vs20, npot=npot, ps20=ps20,
                                    output=output, mesh=mesh, bias=bias, stencil=stencil, rtt=rtt, alpha=alpha,
                                    twoside=twoside, address=address)
            except SystemExit as error:
                assert (late or off or diff) and "Incomplete RS8 draw stream" in str(error)
            else:
                assert not (late or off or diff)
    for sw, total in ((False, 5388), (True, 5457)):
        for stage in range(19):
            count, mrt, volume, auto, volfmt, blocks, vs2x, ps2b, ps2a, psflow, psdynamic, shared, inst, wide, project, vs30, ps30, hlsl = (stage > i for i in range(18))
            flags = {name: True for name in app["DX9_PROBES"]}
            flags["occlusion"], flags["mrt"], flags["volume"] = count, mrt, volume
            flags["autogen"], flags["volfmt"], flags["blocks"] = auto, volfmt, blocks
            flags["vs2x"], flags["ps2b"], flags["ps2a"], flags["psflow"] = vs2x, ps2b, ps2a, psflow
            flags["psdynamic"], flags["shared"], flags["inst"] = psdynamic, shared, inst
            flags["wide"], flags["project"] = wide, project
            flags["vs30"], flags["ps30"], flags["hlsl"] = vs30, ps30, hlsl
            sm3_frames = 24*vs30 + 102*ps30 + 30*hlsl
            faces = total + 36*count + 48*mrt + 84*volume + 492*auto + 4536*volfmt + 10080*blocks + 576*vs2x + 36*ps2b + 48*(ps2a + psflow + psdynamic + shared)
            faces += 192*inst + 768*wide + 48*project + 2*sm3_frames + (12 if sw else 24)*ps30
            ends = 315 + 36*volume + 66*auto + 54*volfmt + 36*blocks + 18*vs2x + 18*ps2b + 24*(ps2a + psflow + psdynamic + shared)
            ends += 24*(inst + wide + project) + sm3_frames
            draws = 1239 + 42*volume + 246*auto + 2268*volfmt + 5040*blocks + 18*vs2x + 18*ps2b + 24*(ps2a + psflow + psdynamic + shared)
            draws += (60 if sw else 96)*inst + 384*wide + 24*project + sm3_frames + (6 if sw else 12)*ps30
            for direct in (0, 2, 108):
                (path / "log").write_text(f"RS8 ends={ends} draws={draws} "
                                          f"batches=300 metal={faces - direct} "
                                          f"direct={direct} replays=0 replayed=0 refused=0\n")
                try:
                    app["check_raster"](path, 0, "metal", d3d9=True, software=sw, **flags)
                except SystemExit as error:
                    assert direct and "Metal did not commit" in str(error)
                else:
                    assert not direct
    for draws, faces, valid in ((1194, 5472, True), (1239, 5541, True), (1194, 5541, False),
                                (1239, 5472, False), (1193, 5472, False), (1195, 5472, False)):
        (path / "log").write_text(f"RS8 ends=315 draws={draws} batches=336 metal={faces} direct=0 "
                                  "replays=0 replayed=0 refused=0\n")
        try:
            app["check_raster"](path, 0, "metal", d3d9=True, software=True,
                                **{name: name not in ("volume", "autogen", "volfmt", "blocks", "vs2x", "ps2b", "ps2a", "psflow", "psdynamic", "shared", "inst", "wide", "project", "vs30", "ps30", "hlsl")
                                   for name in app["DX9_PROBES"]})
        except SystemExit as error:
            assert not valid and "Incomplete RS8 draw stream" in str(error)
        else:
            assert valid


def event(i):
    return (f"RS-GPU frame={i} ns={i*20_000_000} width=1024 height=768 bpp=32 flip=1 "
            f"ends={i} draws={i*12} metal={i*384} direct=0 refused=0 replays=0 "
            f"submit_ns={i*600} copy_ns={i*100} flush_ns={i*50} "
            f"core_frames={i} outside_ns={i*1000000}\n").encode()


def quality_distances():
    tools = runpy.run_path(str(root / "Scripts/compare-rs-quality"))
    measure = tools["measure"]
    row = bytes(65 * 3)
    observed = bytearray(row)
    observed[:3] = bytes((16, 1, 2))
    observed[192:] = bytes((17, 255, 4))
    y = measure([row, observed], [row, row], 65, 2)
    assert y["pixels"] == 130 and y["max_channel_error"] == 255
    assert y["mean_signed_rgb"] == [6/130, 256/130, 33/130]
    assert y["rgb_mae"] == 295/390 and abs(y["rgb_rmse"]**2 - 65591/390) < 1e-10
    assert y["pixels_above"] == {str(x): 2 if x < 16 else 1 for x in tools["LEVELS"]}
    assert y["first_max_xy"] == [64, 1]
    assert y["worst_64x64"] == {"origin_xy": [64, 0], "above_16": 1}
    z = measure([row], [row], 65, 1)
    assert z["max_channel_error"] == 0 and z["first_max_xy"] is None
    assert z["worst_64x64"] is None and not any(z["pixels_above"].values())
    assert "changes_above" not in y
    # Same count above 16, but an error moved, one colour stayed the
    # same, one changed channel at equal distance, and one grew.
    target = bytes((80, 80, 80)) * 5
    before = bytes((96, 80, 80,  80, 57, 80,  80, 100, 80,  100, 80, 80,  80, 80, 60))
    after = bytes((97, 80, 80,  80, 64, 80,  80, 100, 80,  80, 80, 100,  80, 80, 12))
    paired = measure(iter([after]), iter([target]), 5, 1, baseline=iter([before]))
    changes = paired.pop("changes_above")
    assert paired == measure([after], [target], 5, 1)
    assert changes["16"] == {"new": 1, "cleared": 1, "both": 3, "same_rgb_in_both": 1}
    assert changes["64"] == {"new": 1, "cleared": 0, "both": 0, "same_rgb_in_both": 0}
    reverse = measure([before], [target], 5, 1, baseline=[after])
    for key, counts in changes.items():
        assert counts["new"] + counts["both"] == paired["pixels_above"][key]
        assert counts["cleared"] + counts["both"] == reverse["pixels_above"][key]
        assert counts["same_rgb_in_both"] == int(int(key) < 20)
        assert reverse["changes_above"][key] == {**counts, "new": counts["cleared"], "cleared": counts["new"]}
    for old in ([], [row[:-1]], [row, row]):
        try:
            measure([row], [row], 65, 1, baseline=old)
        except ValueError:
            pass
        else:
            raise AssertionError("invalid baseline accepted")
    for a, b in (([], []), ([row], []), ([row], [row, row]), ([row], [row[1:]])):
        try:
            measure(a, b, 65, 1)
        except ValueError:
            pass
        else:
            raise AssertionError("incomplete image accepted")
    with TemporaryDirectory() as folder:
        folder = Path(folder)
        w = 1024
        prefix = b"\x89PNG\r\n\x1a\n\0\0\0\rIHDR"
        for key, marker in (("none", "I_Reference"), ("9x", "A_Reference"), ("capture", "")):
            h = 832 if marker else 768
            path = folder / f"IQ02{marker}.png"
            path.write_bytes(prefix + struct.pack(">IIBB", w, h, 8, 2))
            def decode(p, width, height):
                assert p == path and (width, height) == (w, h)
                yield from range(h)
            assert list(tools["rows"](folder, 2, key, decode)) == list(range(h-768, h))
            path.write_bytes(prefix + struct.pack(">IIBB", w, h-1, 8, 2))
            try:
                list(tools["rows"](folder, 2, key, decode))
            except ValueError:
                pass
            else:
                raise AssertionError("incorrect reference height accepted")


quality_distances()


def chunk(kind, data):
    return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))


def square_capture():
    # Encode the first row of the guest's StretchRect in RGB, independently
    # of the BGR oracle. Exercise the same PNG decoder as a signed run.
    rgb = bytes.fromhex("0000ff") + bytes.fromhex("00ffff") * 255 + bytes.fromhex("ffff00") * 768
    hdr = struct.pack(">IIBBBBB", 1024, 1, 8, 2, 0, 0, 0)
    with TemporaryDirectory() as folder:
        path = Path(folder) / "row.png"
        path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", hdr) +
                         chunk(b"IDAT", zlib.compress(b"\0" + rgb)) + chunk(b"IEND", b""))
        row, = app["screen_rows"](path, 1024, 1)
        for sw in (False, True):
            assert row == list(app["square_rows"](sw))[16]


if sys.platform == "darwin":
    square_capture()


def quality_images():
    def sample(index):
        hdr = struct.pack(">IIBBBBB", 1024, 768, 8, 2, 0, 0, 0)
        pixels = (b"\0" + bytes([index]) * 3072) * 768
        return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", hdr) +
                chunk(b"IDAT", zlib.compress(pixels)) + chunk(b"IEND", b""))

    save_images = app["save_quality_images"]
    with TemporaryDirectory() as folder:
        result = Path(folder)
        log = result / "gpu.log"
        target = result / "captures"
        expected = []
        events, shots, ends = [], [], 0
        for frame in range(1, 13):
            multi = frame % 3 != 2
            ends += 1 + multi
            events.append(event(frame).replace(f" ends={frame} ".encode(), f" ends={ends} ".encode()))
            if multi:
                name = f"scene-{len(shots)+1}.png"
                shots.append({"render": frame, "ends": ends, "file": name})
                image = sample(frame)
                (result / name).write_bytes(image)
                if frame % 3 == 0:
                    expected.append(image)
        trace = b"".join(events)
        log.write_bytes(trace)
        for bad in (None, shots[1:], shots[::-1], shots+[shots[-1]],
                    *([dict(shots[0], **fields)]+shots[1:] for fields in
                      ({"render": True}, {"render": 2}, {"file": "../scene-1.png"}, {"ends": 1}))):
            try:
                save_images(result, bad, log, target)
            except SystemExit:
                assert not target.exists()
            else:
                raise AssertionError("incomplete or mismatched page list accepted")
        for data in (trace[:-len(events[-1])], trace.replace(b"replays=0", b"replays=1"),
                     trace.replace(b"refused=0", b"refused=1")):
            log.write_bytes(data)
            try:
                save_images(result, shots, log, target)
            except SystemExit:
                assert not target.exists()
            else:
                raise AssertionError("bad quality trace accepted")
        log.write_bytes(trace)
        last = result / "scene-8.png"
        last.write_bytes(expected[-1].replace(b"IHDR\0\0\x04\0", b"IHDR\0\0\x02\0", 1))
        try:
            save_images(result, shots, log, target)
        except SystemExit:
            assert not target.exists()
        else:
            raise AssertionError("resized scene accepted")
        last.write_bytes(expected[-1])
        # The second captured scene can fall back entirely while the
        # other three scenes and the loading screens still use Metal.
        def partial(first, count):
            return b"".join(row if i < first else row.replace(
                f"metal={i*384} direct=0".encode(), f"metal={i*384-count} direct={count}".encode())
                for i, row in enumerate(events, 1))

        log.write_bytes(partial(6, 384))
        try:
            save_images(result, shots, log, target, require_metal=True)
        except SystemExit as error:
            assert "No Metal rasterization" in str(error) and "render 6" in str(error)
            assert not target.exists()
        else:
            raise AssertionError("Metal on loading pages masked a CPU-only scene")
        save_images(result, shots, log, result / "automatic")
        log.write_bytes(partial(6, 1))
        save_images(result, shots, log, target, require_metal=True)
        assert sorted(p.name for p in target.iterdir()) == [f"IQ{i:02}.png" for i in range(1, 5)]
        assert [p.read_bytes() for p in sorted(target.iterdir())] == expected


quality_images()


with TemporaryDirectory() as folder:
    log = Path(folder) / "app"
    final = log.with_suffix(".png")
    track = app["save_black_intervals"]
    black = log.with_suffix(".frames.json")

    def page(i, now, dark, flip=0, render=0):
        return (f"RS-Frame seq={i} ns={now} width=640 height=480 flip={flip} "
                f"render={render} black={dark}\n").encode()

    a = page(1, 5000, 0, 1, 7)
    b = page(2, 6000, 1)
    c = page(3, 30000, 1, 1, 8)
    e = page(4, 1006000, 0, 1, 9)
    # The first flip is black everywhere except the border. An exact
    # black interval begins on the following GDI update.
    edge_log = log.with_suffix(".interior.json")
    tagged = b"".join(row[:-1] + b" interior=%d\n" % flag
                      for row, flag in ((a,1), (b,1), (c,1), (e,0)))
    log.write_bytes(tagged)
    both = track(log, edge_log, 3)
    assert both["black_pages"] == 2 and both["interior_black_pages"] == 3
    assert both["intervals"][0]["start_ns"] == 6000
    assert both["interior_intervals"] == [dict(first=1, start_ns=5000, start_size=[640,480],
                                               previous_render=0, first_render=7, last_render=8,
                                               pages=3, flips=2, end_ns=1006000, duration_ms=1.001, next_render=9)]
    # Display time is deliberately unrelated to the uptime above. The
    # second draw is skipped, the third source is shown twice, the
    # seventh callback is missing, and the ninth draw has no texture.
    # Neither unknown gap can be charged to a dark interval.
    def draw(i, source):
        return f"RS-Window draw={i} source={source}\n".encode()

    def shown(i, ns):
        return f"RS-Window presented={i} ns={ns}\n".encode()

    sources = (1, 2, 3, 3, 4, 5, 6, 7, 0, 8, 9)
    times = (0, -1, 7, 11, 16, 27, None, 39, 45, 49, 57)
    more = b"".join(page(i, 1100000+i, i % 2)[:-1] + b" interior=%d\n" % (i % 2) for i in range(5, 10))
    draws = b"".join(draw(i, s) for i, s in enumerate(sources, 1))
    callbacks = b"".join(shown(i, 10**10 + t*10**6 if t >= 0 else 0)
                         for i, t in reversed(list(enumerate(times, 1))) if t is not None)
    # A publication can finish logging after the draw it supplied.
    stream = draws + tagged + more + callbacks
    window_log = log.with_suffix(".window.json")
    log.write_bytes(b"private/path\n" + stream)
    output = track(log, window_log, 3, window_draws=11, require_window=True)
    assert S_IMODE(window_log.stat().st_mode) == 0o600 and b"private" not in window_log.read_bytes()
    assert output["black_pages"] == 5 and output["window"]["black_pictures"] == 5
    window = output["window"]
    assert (window["draws"], window["shown"], window["unique_sources"]) == (11, 8, 7)
    assert (window["skipped"], window["pending"], window["no_source"]) == (1, 1, 1)
    runs = window["intervals"]
    assert [(v["first"], v["last"], v["duration_ms"], v["gap_at"]) for v in runs] == [
        (3, 4, 9, None), (6, 6, None, 7), (8, 8, None, 9), (11, 11, None, None)]
    assert (runs[0]["first_source"], runs[0]["last_source"], runs[0]["next_source"]) == (3, 3, 4)
    assert window["interior_black_pictures"] == 6 and window["interior_intervals"][0]["duration_ms"] == 16
    assert runs[-1]["end_ns"] is None and runs[-1]["next_source"] is None
    assert window["recovered_sources"] == []
    # First draw skipped, skipped again, then shown twice. A failed
    # redraw after success, or an unknown first attempt, is different.
    # Source zero is a clear. Callbacks arrive out of draw order.
    retries = [(1, 0), (1, 0), (1, 4), (1, 6), (1, 0), (1, 7),
               (2, 0), (0, 8), (2, 11), (3, None), (3, 12), (4, 0)]
    log.write_bytes(tagged + b"".join(draw(i, s) for i, (s, _) in enumerate(retries, 1)) +
                    b"".join(shown(i, ns) for i, (_, ns) in reversed(list(enumerate(retries, 1)))
                             if ns is not None))
    retried = track(log, log.with_suffix(".retry.json"), 3, window_draws=len(retries), require_window=True)
    result = retried["window"]
    assert result["recovered_sources"] == [
        dict(source=1, render=7, first=1, shown=3, ns=4),
        dict(source=2, render=0, first=7, shown=9, ns=11)]
    assert (result["shown"], result["unique_sources"], result["skipped"]) == (5, 3, 5)
    assert (result["no_source"], result["pending"]) == (1, 1)
    assert result["intervals"][0]["gap_at"] == 10
    assert result["interior_intervals"][0]["gap_at"] == 8
    for invalid in [stream.replace(draw(1, 1), b""), stream.replace(draw(3, 3), draw(2, 3)),
                    stream.replace(draw(4, 3), draw(4, 2)), stream.replace(draw(11, 9), draw(11, 10)),
                    stream + shown(1, 0), stream + shown(12, 1), stream + shown(7, 1 << 64),
                    stream + b"RS-Window private\n", stream + b"RS-Window draw=12 source=10 private\n",
                    stream[:-1], stream + shown(7, 10027000000), stream + shown(7, 10042000000),
                    stream.replace(draw(11, 9), draw(11, 1 << 64)), draws + tagged + more,
                    tagged + more, stream + draw(12, 9), callbacks + draws + tagged + more]:
        log.write_bytes(invalid)
        try:
            track(log, black, 3, window_draws=11, require_window=True)
        except SystemExit:
            assert not black.exists()
        else:
            raise AssertionError(invalid)
    # With no window records, old flip traces retain publication-only data.
    log.write_bytes(tagged)
    assert track(log, log.with_suffix(".old.json"), 3, window_draws=5) == both
    for data in [b"", a, a+c, b+a, a+page(2,4000,1), a+page(2,6000,1,0,2),
                 a+b+c+e[:-1], a+b+c+e+b"RS-Frame secret\n", a+b+c+c, tagged + b"RS-Frame private\n",
                 tagged.replace(b"black=1 interior=1", b"black=1 interior=0", 1), tagged.replace(b" interior=1", b"", 1)]:
        log.write_bytes(data)
        try:
            track(log, black, 2)
        except SystemExit:
            assert not black.exists()
        else:
            raise AssertionError(data)
    log.write_bytes(b"private/path\n" + a+b+c+e+page(5, 1007000, 1))
    stats = track(log, black, 3)
    assert S_IMODE(black.stat().st_mode) == 0o600 and b"private" not in black.read_bytes()
    assert stats["black_pages"] == 3 and stats["flips"] == 3 and stats["pages"] == 5
    complete, open_end = stats["intervals"]
    assert complete == dict(first=2, start_ns=6000, start_size=[640,480], previous_render=7,
                            first_render=8, last_render=8, pages=2, flips=1, end_ns=1006000,
                            duration_ms=1., next_render=9)
    assert open_end["duration_ms"] is None and open_end["end_ns"] is None
    try:
        track(log, black, 3)
    except FileExistsError:
        pass
    else:
        raise AssertionError("overwrote an existing screen history")
    # Only the opt-in timing export contains the validated page stream.
    joint = log.with_suffix(".joint.log")
    flip = page(2, 22_000_000, 1, 1, 1).replace(b"640 height=480", b"1024 height=768")
    entries = page(1, 15_000_000, 0) + event(1) + flip
    entries += page(3, 27_000_000, 0) + event(2)
    for suffix in (b"RS-Frame private/path\n", b"RS-Frame \xff\n", page(5, 45_000_000, 0)):
        log.write_bytes(entries + suffix)
        try:
            save(log, joint, include_pages=True)
        except SystemExit:
            assert not joint.exists()
        else:
            raise AssertionError("bad page in combined log")
    for invalid in (entries.replace(b"render=1", b"render=2"),
                    entries.replace(b"ns=22000000", b"ns=18000000"),
                    entries.replace(flip, page(2, 22_000_000, 1, 1, 1)),
                    entries.replace(event(1), event(1).replace(b"flip=1", b"flip=0")),
                    entries + flip.replace(b"seq=2 ns=22", b"seq=4 ns=42")):
        log.write_bytes(invalid)
        try:
            save(log, joint, include_pages=True)
        except SystemExit:
            assert not joint.exists()
        else:
            raise AssertionError("unrelated flip in combined log")
    log.write_bytes(b"private/path\n" + entries)
    assert save(log, joint, include_pages=True) == 2 and joint.read_bytes() == entries
    separate = log.with_suffix(".flips.log")
    assert save(log, separate) == 2 and separate.read_bytes() == event(1) + event(2)

    ordinary = log.with_suffix(".ordinary.json")
    log.write_bytes(page(1, 3000, 1) + page(2, 1003000, 0))
    try:
        track(log, ordinary, 0, required_pages=3)
    except SystemExit:
        assert not ordinary.exists()
    else:
        raise AssertionError("accepted an incomplete frame-store log without flips")
    plain = track(log, ordinary, 0, required_pages=2)
    assert plain["pages"] == 2 and plain["flips"] == 0 and plain["black_pages"] == 1
    interval, = plain["intervals"]
    assert interval["duration_ms"] == 1 and interval["first"] == 1 and interval["next_render"] == 0
    parse = app["extra_shots"]
    assert parse([], 100, None) == {}
    assert parse([f"50={log}=1.png", f"2={log}2.png"], 100, final) == {
        50: Path(f"{log}=1.png"), 2: Path(f"{log}2.png")}
    for items in ([f"0={log}1.png"], [f"100={log}1.png"], [f"1={log}1.log"],
                  [f"22={final}"], [f"10={log}1.png", f"10={log}2.png"],
                  [f"9={log}1.png", f"10={log}1.png"]):
        try:
            parse(items, 100, final)
        except ValueError:
            pass
        else:
            raise AssertionError(items)
    # Timed captures must be in order, without an extra or repeated frame.
    images = [log.parent / f"frame-{i:06d}.png" for i in (7, 19, 100)]
    for image in images:
        image.write_bytes(bytes.fromhex("89504e470d0a1a0a0000000d494844520000040000000300"))
    check = app["check_frames"]
    assert check(log.parent, images, 100, 100, (1024, 768), [19, 7]) == (1024, 768)
    capture = app["check_captures"]
    early, last = log.parent / "early.png", log.parent / "last.png"
    opts = Mock(compare_app=None, expect_size=None, frames=100, final_png=last, rsdx9_tide=False, rsdx9_relief=False, rsdx9_taps=False,
                shot_at={7: early, 19: log.parent / "middle.png"})
    try:
        capture(opts, log.parent, images[:2] + [images[1]], 100)
    except SystemExit:
        assert not early.exists() and not last.exists()
    else:
        raise AssertionError("exported an incomplete capture list")
    assert capture(opts, log.parent, images, 100) == (1024, 768)
    for dest, image in zip([early, opts.shot_at[19], last], images):
        assert dest.read_bytes() == image.read_bytes() and not S_IMODE(dest.stat().st_mode) & 0o077
    early.write_bytes(b"keep")
    try:
        capture(opts, log.parent, images, 100)
    except FileExistsError:
        assert early.read_bytes() == b"keep"
    else:
        raise AssertionError("overwrote a diagnostic capture")
    for invalid in (images[:-1], images[::-1], [images[0], images[0], images[2]]):
        try:
            check(log.parent, invalid, 100, 100, None, [19, 7])
        except SystemExit:
            pass
        else:
            raise AssertionError(invalid)
    # An IQ run can finish all requested frames without rendering a scene.
    # Keep only the requested images, without exposing app error strings.
    read_report = app["playback_report"]
    report = log.parent / "report.json"
    opts.defaults = False
    saved = [log.parent / f"diagnostic-{i}.png" for i in range(3)]
    opts.shot_at, opts.final_png = {7: saved[0], 19: saved[1]}, saved[2]
    session = dict(playbackOnly=True, framesRun=100, machineType="pc9821", configuration="Release",
                   baseDirectoryKind="given", hardDisks=[dict(path=str(log))], screenshots=list(map(str, images)),
                   result="fail", failures=["no timed multi-scene flips", "/private/device"])
    for status, changes in ((3, {}), (-9, {}), (1, {"framesRun": 99}), (1, {"configuration": "Debug"}),
                            (1, {"hardDisks": [dict(path=str(early))]}), (1, {"hardDisks": []}),
                            (1, {"playbackOnly": False}), (1, {"baseDirectoryKind": "temporary"}),
                            (1, {"result": "pass"}), (1, {"screenshots": session["screenshots"][:-1]}),
                            (0, {}), (1, {})):
        report.write_text(json.dumps({**session, **changes}))
        complete = status == 1 and not changes
        try:
            read_report(opts, log.parent, log, 100, status, 12.5)
        except SystemExit as error:
            assert "private" not in str(error)
            if complete:
                assert "no timed multi-scene flips" in str(error) and "status 1" in str(error)
        else:
            raise AssertionError("accepted a failed playback")
        assert all(dest.exists() == complete for dest in saved)
    for dest, image in zip(saved, images):
        assert dest.read_bytes() == image.read_bytes() and not S_IMODE(dest.stat().st_mode) & 0o077
    success = dict(session, result="pass", failures=[])
    report.write_text(json.dumps(success))
    assert read_report(opts, log.parent, log, 100, 0, 12.5) == success
    target = log.with_suffix(".log")
    frames = event(1) + event(2)
    shader_log = log.with_suffix(".shader.log")
    for count in (11, 12, 24):
        shader_log.write_bytes(event(1)[:-1].replace(b"draws=12", b"draws=72") +
                               f" pixel_shaders={count} two_phase=0 shader_depth=0 six_samplers=0\n".encode())
        try:
            app["check_shader_draws"](shader_log, bumpmip=True)
        except SystemExit as error:
            assert count != 12 and "fixed-function bump" in str(error)
        else:
            assert count == 12
    shader_log.write_bytes(event(1)[:-1].replace(b"draws=12", b"draws=102") +
                           b" pixel_shaders=36 two_phase=12 shader_depth=12 six_samplers=6\n")
    app["check_shader_draws"](shader_log)
    shader_log.write_bytes(shader_log.read_bytes().replace(b"six_samplers=6", b"six_samplers=5"))
    try:
        app["check_shader_draws"](shader_log)
    except SystemExit as error:
        assert "Incomplete ps_1_4 shader coverage" in str(error)
    else:
        raise AssertionError("missing six-stage sample")
    for sw in (False, True):
        count = 0 if sw else 24
        shader_log.write_bytes(event(1)[:-1].replace(b"draws=12", b"draws=126") +
                               b" pixel_shaders=60 two_phase=12 shader_depth=12 six_samplers=6" +
                               f" vs20_draws={count}\n".encode())
        app["check_shader_draws"](shader_log, True, sw)
        try:
            app["check_shader_draws"](shader_log, True, not sw)
        except SystemExit as error:
            assert "vs_2_0 draw count" in str(error)
        else:
            raise AssertionError("unexpected vertex processing path")
        count = 0 if sw else 36
        shader_log.write_bytes(event(1)[:-1].replace(b"draws=12", b"draws=198") +
                               b" pixel_shaders=84 two_phase=12 shader_depth=18 six_samplers=6" +
                               f" vs20_draws={count} ps20_draws=24\n".encode())
        app["check_shader_draws"](shader_log, True, sw, True)
        shader_log.write_bytes(shader_log.read_bytes().replace(b"ps20_draws=24", b"ps20_draws=12"))
        try:
            app["check_shader_draws"](shader_log, True, sw, True)
        except SystemExit as error:
            assert "ps_2_0 draw count" in str(error)
        else:
            raise AssertionError("missing paired shaders")
        mesh_log = event(1)[:-1].replace(b"draws=12", b"draws=282") + (
            b" pixel_shaders=108 two_phase=12 shader_depth=18 six_samplers=6" +
            f" vs20_draws={count} ps20_draws=36 object_draws={0 if sw else 24}\n".encode())
        shader_log.write_bytes(mesh_log)
        app["check_shader_draws"](shader_log, True, sw, True, True)
        try:
            app["check_shader_draws"](shader_log, True, sw, True, True, True)
        except SystemExit as error:
            assert "coverage" in str(error)
        else:
            raise AssertionError("missing clip shader")
        shader_log.write_bytes(mesh_log.replace(b"pixel_shaders=108",
                                                b"pixel_shaders=120" if sw else b"pixel_shaders=114"))
        app["check_shader_draws"](shader_log, True, sw, True, True, True)
        shader_log.write_bytes(shader_log.read_bytes().replace(b"vs20_draws=36", b"vs20_draws=144"))
        app["check_shader_draws"](shader_log, True, sw, True, True, True, True)
        multi = shader_log.read_bytes().replace(
            b"pixel_shaders=120" if sw else b"pixel_shaders=114",
            b"pixel_shaders=144" if sw else b"pixel_shaders=138")
        shader_log.write_bytes(multi)
        try:
            app["check_shader_draws"](shader_log, True, sw, True, True, True, True, True)
        except SystemExit as error:
            assert "ps_2_0 draw count" in str(error)
        else:
            raise AssertionError("missing MRT shader")
        shader_log.write_bytes(multi.replace(b"ps20_draws=36", b"ps20_draws=60"))
        app["check_shader_draws"](shader_log, True, sw, True, True, True, True, True)
        volume = multi.replace(b"pixel_shaders=144" if sw else b"pixel_shaders=138",
                               b"pixel_shaders=174" if sw else b"pixel_shaders=168")
        shader_log.write_bytes(volume.replace(b"ps20_draws=36", b"ps20_draws=90"))
        app["check_shader_draws"](shader_log, True, sw, True, True, True, True, True, True)
        shader_log.write_bytes(shader_log.read_bytes().replace(b"vs20_draws=144", b"vs20_draws=162"))
        app["check_shader_draws"](shader_log, True, sw, True, True, True, True, True, True, True)
        extended = shader_log.read_bytes().replace(b"pixel_shaders=174" if sw else b"pixel_shaders=168",
                                                   b"pixel_shaders=192" if sw else b"pixel_shaders=186")
        extended = extended.replace(b"ps20_draws=90", b"ps20_draws=108")
        shader_log.write_bytes(extended)
        try:
            app["check_shader_draws"](shader_log, True, sw, True, True, True, True, True, True, True, True)
        except SystemExit as error:
            assert "shader coverage" in str(error)
        else:
            raise AssertionError("missing ps_2_b depth writes")
        shader_log.write_bytes(extended.replace(b"shader_depth=18", b"shader_depth=24"))
        app["check_shader_draws"](shader_log, True, sw, True, True, True, True, True, True, True, True)
        for rt in (False, True):
            pixels = 744 if rt else 672
            for vs_count, ps_count in ((144,pixels), (142,pixels), (144,pixels-1)):
                v = 0 if sw else vs_count
                shader_log.write_bytes(event(1)[:-1].replace(b"draws=12", b"draws=792" if rt else b"draws=720") +
                                       f" pixel_shaders={pixels+12} two_phase=0 shader_depth=0 six_samplers=0".encode() +
                                       f" vs20_draws={v} ps20_draws={ps_count} object_draws=0\n".encode())
                try:
                    app["check_shader_draws"](shader_log, software=sw, fptex=not rt, fprt=rt)
                except SystemExit as error:
                    assert "lookup count" in str(error) and (ps_count != pixels or v == 142)
                else:
                    assert ps_count == pixels and v == (0 if sw else 144)
        for mode, count, vs_count in (("normvs", 336, 336), ("chanvs", 480, 480), ("bumpvs", 240, 240),
                                     ("bumpcube", 1800, 1440), ("bumpvol", 360, 240)):
            for dv, dp, da in ((0,0,0), (-1,0,0), (0,-1,0), (0,0,-1)):
                vertices = (0 if sw else vs_count) - dv
                shader_log.write_bytes(event(1)[:-1].replace(b"draws=12", f"draws={count+48}".encode()) +
                                       f" pixel_shaders={count+12+da} two_phase=0 shader_depth=0 six_samplers=0".encode() +
                                       f" vs20_draws={vertices} ps20_draws={count+dp} object_draws=0\n".encode())
                try:
                    app["check_shader_draws"](shader_log, software=sw, **{mode: True})
                except SystemExit as error:
                    assert "lookup count" in str(error) and (dv or dp or da)
                else:
                    assert dv == dp == da == 0
        # Six modes. /ps30 includes fixed-function and pixel-only draws
        # alongside paired shaders and two extra offscreen MRT strips.
        for stage, pixels, vertex, ps in ((0, 264, 282, 180), (1, 288, 306, 204),
                                          (2, 366, 366, 282), (3, 396, 396, 312)):
            flags = dict(vs20=True, software=sw, ps20=True, mesh=True, clip=True, formats=True,
                         mrt=True, volume=True, vs2x=True, ps2b=True, ps2a=True, psflow=True,
                         psdynamic=True, shared=True, inst=True, project=True,
                         vs30=stage >= 1, ps30=stage >= 2, hlsl=stage >= 3)
            trace = event(1)[:-1].replace(b"draws=12", b"draws=9582") + (
                f" pixel_shaders={pixels + 6*sw} two_phase=12 shader_depth=24 six_samplers=6"
                f" vs20_draws={0 if sw else vertex} ps20_draws={ps} object_draws={0 if sw else 24}\n".encode())
            shader_log.write_bytes(trace)
            app["check_shader_draws"](shader_log, **flags)
            shader_log.write_bytes(trace.replace(f"ps20_draws={ps}".encode(), f"ps20_draws={ps-6}".encode()))
            try:
                app["check_shader_draws"](shader_log, **flags)
            except SystemExit as error:
                assert "ps_2_0 draw count" in str(error)
            else:
                raise AssertionError("missing pixel shader draws")
        shader_log.write_bytes(mesh_log.replace(b"object_draws=", b"object_draws=1"))
        try:
            app["check_shader_draws"](shader_log, True, sw, True, True)
        except SystemExit as error:
            assert "indexed mesh draw count" in str(error)
        else:
            raise AssertionError("wrong multipass vertex path")
    timed = b"".join(event(i)[:-1] + f" guest_ns={16_000_000*i} between_guest_ns=0\n".encode()
                     for i in (1, 2))
    mode = b"RS-GPU mode_after=2 refused=0\n"
    for invalid in (b"", b"no presentation\n", event(2), event(1) + event(3),
                    timed.replace(b" between_guest_ns=0", b""),
                    timed.replace(b"guest_ns=32000000", b"guest_ns=1"),
                    timed.replace(b"between_guest_ns=0", b"between_guest_ns=1", 1),
                    frames + mode[:-1], frames + mode.replace(b"after=2", b"after=3"),
                    event(1)[:-1] + b" vs20_draws=13\n",
                    event(1)[:-1] + b" ps20_draws=1\n",
                    event(1)[:-1] + b" pixel_shaders=1 two_phase=0 shader_depth=0 six_samplers=0 ps20_draws=2\n",
                    frames + event(3)[:-1] + b" account=123\n",
                    frames + event(3)[:-1] + b" path=/private\n",
                    frames + event(3).replace(b"draws=36", b"draws=24"),
                    frames + event(3).replace(b"metal=", b"direct=")):
        log.write_bytes(invalid)
        try:
            save(log, target)
        except SystemExit:
            assert not target.exists()
        else:
            raise AssertionError("incomplete or invalid export")
    # Startup counters identify CPU draws while the Metal setup group
    # still owns the pipelines, without exposing other application output.
    busy = event(1)[:-1] + b" pending_maps=4 first_pending_ns=15000000 first_map_ns=0\n"
    busy = busy.replace(b"metal=384 direct=0", b"metal=0 direct=384")
    ready = event(2)[:-1] + b" pending_maps=5 first_pending_ns=15000000 first_map_ns=29000000\n"
    ready = ready.replace(b"metal=768 direct=0", b"metal=384 direct=384")
    for i, (payload, message) in enumerate(((busy, "No successful workspace mapping by the last recorded frame"),
                                            (busy + ready, "First pending request to first successful map: 14.000 ms"))):
        output = log.with_suffix(f".setup{i}.log")
        log.write_bytes(b"unrelated /private/local/path\n" + payload)
        with patch("builtins.print") as status:
            assert save(log, output) == i + 1
            status.assert_any_call(message)
            assert "/private/" not in str(status.call_args_list)
        assert output.read_bytes() == payload
    cpu_log = log.with_suffix(".cpu.log")
    cpu = frames.replace(b"metal=384 direct=0", b"metal=0 direct=384").replace(
        b"metal=768 direct=0", b"metal=0 direct=768")
    log.write_bytes(cpu + mode)
    assert save(log, cpu_log, cpu_only=True) == 2 and cpu_log.read_bytes() == cpu + mode
    mixed = cpu.replace(b" core_frames=", b" commands=1 measured=0 encoding_ns=0 waiting_ns=0 gpu_ns=0 core_frames=")
    for i, bad in enumerate((frames, mixed, cpu.replace(b"metal=0", b"metal=1"),
                             frames.replace(b"metal=384", b"metal=0").replace(b"metal=768", b"metal=0"),
                             cpu.replace(b"replays=0", b"replays=1"), cpu.replace(b"refused=0", b"refused=1"),
                             cpu + mode.replace(b"refused=0", b"refused=1"))):
        saved = log.with_suffix(f".bad-cpu-{i}.log")
        log.write_bytes(bad)
        try:
            save(log, saved, cpu_only=True)
        except SystemExit as error:
            assert "direct CPU draws" in str(error) and saved.read_bytes() == bad
        else:
            raise AssertionError("accepted incomplete CPU playback")
    with_board = log.with_suffix(".board.log")
    log.write_bytes(timed + mode)
    assert save(log, with_board) == 2
    assert with_board.read_bytes() == timed + mode and S_IMODE(with_board.stat().st_mode) == 0o600
    window_log = log.with_suffix(".window.log")
    visible = b"".join(event(i)[:-1] + f" thread_ns={i*8000000}\n".encode()
                       + f"RS-Metal queue={i} ns={i*10000000} window=1\n".encode()
                       + f"RS-Metal presented={i} ns={i*10000000+1000}\n".encode()
                       + f"RS-Metal complete={i} ns={i*10000000+10}\n".encode() for i in (1, 2))
    visible = visible.replace(b" thread_ns=", b" seek_ns=0 read_ns=0 write_ns=0 trace_ns=0 thread_ns=")
    log.write_bytes(visible + mode)
    assert save(log, window_log) == 2
    assert window_log.read_bytes() == visible + mode
    log.write_bytes(b"guest path\xff\n" + frames + b"RS-GPU adapter private-name\n" + mode)
    assert save(log, target) == 2
    assert target.read_bytes() == frames + mode
    assert S_IMODE(target.stat().st_mode) == 0o600
    log.write_bytes(event(1))
    try:
        save(log, target)
    except FileExistsError:
        assert target.read_bytes() == frames + mode
    else:
        raise AssertionError("overwrote an existing trace")
    # All incompatible inputs must fail before a disk is read or an app is started.
    cmd = [sys.executable, root / "Scripts/test-rs-app-win2000", "--disk", log,
           "--display", "rs-gpu", "--desktop-16-fd", "10000", "--llvm-mingw", folder]
    dummy = log.with_suffix(".hdi")
    dummy.touch()
    window_args = ["--disk", str(dummy), "--display", "rs-gpu"]
    base_args = [*window_args, "--flips", "--gpu-log", str(log.with_suffix(".screen.log"))]
    assert app["options"](window_args).cpus is None
    assert app["options"]([*window_args, "--gdi-counts"]).gdi_counts
    key = app["options"]([*window_args, "--rskey-fd", "14000", "--llvm-mingw", folder])
    assert key.probe_frame == 14000 and key.expect_size == (1024, 768) and not key.rskey_565
    key16 = app["options"]([*window_args, "--rskey-fd", "14000", "--rskey-565", "--llvm-mingw", folder])
    assert key16.rskey_565 and key16.probe_frame == 14000 and key16.expect_size == (640, 480)
    for mode in ("--rskey-mirror", "--rskey-no-mirror"):
        reflected = app["options"]([*window_args, "--rskey-fd", "14000", mode, "--rskey-565", "--llvm-mingw", folder])
        assert reflected.rskey_mirror == (mode == "--rskey-mirror")
        assert reflected.rskey_no_mirror == (mode == "--rskey-no-mirror")
    for flags in ([], ["--rskey-mirror"]):
        args = app["options"]([*window_args, "--rskey-fd", "14000", "--rskey-stretch",
                               *flags, "--llvm-mingw", folder])
        assert args.rskey_stretch and args.rskey_mirror == bool(flags)
    for switch in ("--rskey-dest", "--rskey-both"):
        args = app["options"]([*window_args, "--rskey-fd", "14000", "--rskey-stretch",
                               "--rskey-mirror", "--rskey-565", switch, "--llvm-mingw", folder])
        assert args.rskey_dest == (switch == "--rskey-dest") and args.rskey_both == (switch == "--rskey-both")
        assert args.rskey_stretch and args.rskey_mirror and args.rskey_565
    samples = app["dd_positions"]
    assert samples(5, 4, 7, mirror=False, vertical=False) == [5, 5, 6, 6, 7, 8, 8]
    assert samples(3, 4, 7, mirror=False, vertical=True) == [3, 3, 4, 5, 5, 6, 6]
    assert samples(0, 63, 5, mirror=False, vertical=True) == [6, 19, 31, 44, 56]
    assert samples(0, 63, 5, mirror=True, vertical=False) == [0, 12, 25, 37, 50]
    for display in ("rs-gpu", "npdisp"):
        for name in app["GDI_PROBES"]:
            gdi = app["options"](["--disk", str(dummy), "--display", display, "--pci",
                                  f"--rs{name}-fd", "14000", f"--rs{name}-no-host"])
            assert gdi.probe_frame == 14000 and gdi.gdi_probe == name
            assert getattr(gdi, f"rs{name}_no_host") and gdi.expect_size == (1024, 768)
    for extras in (["--rstext-no-host"], ["--rstext-fd", "14000", "--keys", "100:0+3"],
                   ["--rskey-fd", "14000"], ["--rskey-fd", "14000", "--display", "npdisp", "--llvm-mingw", folder],
                   ["--rskey-mirror"], ["--rskey-no-mirror"], ["--rskey-stretch"], ["--rskey-both"],
                   ["--rskey-fd", "14000", "--rskey-both", "--rskey-dest", "--display", "rs-gpu", "--llvm-mingw", folder],
                   ["--rskey-fd", "14000", "--rskey-both", "--rskey-no-mirror", "--display", "rs-gpu", "--llvm-mingw", folder],
                   ["--rskey-fd", "14000", "--rskey-stretch", "--rskey-no-mirror", "--display", "rs-gpu", "--llvm-mingw", folder],
                   ["--rskey-fd", "14000", "--rskey-mirror", "--rskey-no-mirror", "--display", "rs-gpu", "--llvm-mingw", folder],
                   ["--rskey-565"], ["--rskey-565", "--rskey-fd", "14000", "--display", "rs-gpu",
                                     "--llvm-mingw", folder, "--expect-size", "1024x768"],
                   ["--rsomix-no-host"], ["--rsbmix-no-host"], ["--rslmix-no-host"], ["--rsrop-no-host"], ["--rsupload-no-host"], ["--rsupload-fd", "14000", "--rsbox-fd", "14100"],
                   ["--rsscale-fd", "14000", "--rsfx-no-host"],
                   ["--rsindex-fd", "14000", "--rsscale-no-host"],
                   ["--rsfx-fd", "14000", "--rsscale-fd", "14100"],
                   ["--rsfx-fd", "0"], ["--rsscale-no-host"], ["--display", "native", "--gdi-counts"],
                   ["--display", "native", "--rstext-fd", "14000"]):
        bad = subprocess.run([sys.executable, root / "Scripts/test-rs-app-win2000",
                              "--disk", dummy, *extras], capture_output=True)
        assert bad.returncode == 2, bad.stderr
    for count in (1, 2):
        assert app["options"]([*window_args, "--cpus", str(count)]).cpus == count
    for extras in (["--cpus", "0"], ["--cpus", "4"], ["--cpus", "1", "--defaults"],
                   ["--cpus", "1", "--compare-app", folder]):
        bad = subprocess.run([sys.executable, root / "Scripts/test-rs-app-win2000",
                              "--disk", dummy, *extras], capture_output=True)
        assert bad.returncode == 2 and (b"--cpus:" in bad.stderr or
                                        b"CPU and memory options" in bad.stderr), bad.stderr
    for sw in (False, True):
        for mode, minimum in (("tide", 4200), ("relief", 4200), ("taps", 5280), ("taps-all", 22560)):
            probe = [*window_args, "--rsdx9-fd", "13000", "--llvm-mingw", folder,
                     f"--rsdx9-{mode}", *(["--rsdx9-sw"] if sw else [])]
            full = mode == "taps-all"
            if full:
                mode = "taps"
            demo = app["options"]([*probe, "--frames", str(13000 + minimum)])
            bad = subprocess.run([sys.executable, root / "Scripts/test-rs-app-win2000",
                                  *probe, "--frames", str(13000 + minimum - 1)], capture_output=True)
            assert bad.returncode == 2 and f"allow at least {minimum} frames".encode() in bad.stderr
            assert demo.rsdx9_sw == sw and demo.rsdx9_mode == mode
            schedule = list(app["demo_frames"](demo.frames, taps=mode == "taps", taps_all=full))
            assert len(schedule) == (113 if full else 17 if mode == "taps" else 11) and schedule[-1] == demo.frames
            assert schedule[0] == 15400
            assert app["captures_at"](demo) == schedule[:-1]
            keys = app["demo_keys"](13000, demo.frames, sw, mode, taps_all=full)
            assert keys.startswith(app["launch"](13000, "a", mode+".exe /still"+("sw" if sw else "")))
            key = "right" if full else "left"
            assert keys.endswith(f"{schedule[-2]+30}:{key}+5")
            if full:
                assert keys.count(":right+5") == 103
                assert app["tap_steps"](True)[-96:] == tuple(("right", 0, i % 96) for i in range(1, 97))
    iq = log.parent / "iq"
    assert app["options"]([*base_args, "--quality-images", str(iq)]).quality_images == iq
    for renderer in ("cpu", "metal"):
        iq_args = [*base_args, "--quality-images", str(iq), "--renderer", renderer]
        assert app["options"](iq_args).rsdx8_renderer == renderer
    valid_black = log.with_suffix(".black.json")
    assert app["options"]([*base_args, "--black-log", str(valid_black)]).black_log == valid_black
    for cfg in (window_args, ["--disk", str(dummy), "--defaults"]):
        plain = app["options"]([*cfg, "--black-log", str(valid_black)])
        assert plain.black_log == valid_black and not plain.flips and not plain.gpu_log
        observed = app["options"]([*cfg, "--black-log", str(valid_black), "--presentation-window"])
        assert observed.presentation_window and not observed.flips and not observed.gpu_log
    assert app["options"]([*base_args, "--renderer", "cpu"]).rsdx8_renderer == "cpu"
    for invalid in ([*base_args, "--renderer", "metal"], [*window_args, "--renderer", "cpu", "--flips"],
                    [*window_args, "--renderer", "cpu", "--gpu-log", str(log.with_suffix(".capture.log"))],
                    [*base_args, "--renderer", "cpu", "--rsdx8-keep"]):
        bad = subprocess.run([sys.executable, root / "Scripts/test-rs-app-win2000", *invalid],
                             capture_output=True, env={**os.environ, "LC_ALL": "C"})
        assert bad.returncode == 2 and (b"--renderer requires" in bad.stderr or
                                        b"require --rsdx8-fd" in bad.stderr), bad.stderr
    default = app["options"](base_args)
    assert not default.texture_heap
    assert app["options"]([*window_args, "--texture-heap"]).texture_heap
    for invalid in (["--disk", str(dummy), "--display", "native", "--texture-heap"],
                    [*window_args, "--rsdx9-shadow"],
                    [*window_args, "--rsdx9-pcf"],
                    [*window_args, "--rsdx9-pcf32"],
                    [*window_args, "--rsdx9-nopcf32"],
                    [*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder,
                     "--rsdx9-pcf32", "--rsdx9-pcf32f"],
                    [*window_args, "--rsdx9-pcf24f"],
                    [*window_args, "--rsdx9-nopcf24f"],
                    [*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder,
                     "--rsdx9-pcf24f", "--rsdx9-pcf32f"],
                    [*window_args, "--rsdx9-pcf32f"],
                    [*window_args, "--rsdx9-nopcf32f"],
                    [*window_args, "--rsdx9-pcfpacked"],
                    [*window_args, "--rsdx9-nopcfpacked"],
                    [*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder,
                     "--rsdx9-pcfpacked", "--rsdx9-nopcfpacked"],
                    [*window_args, "--rsdx9-pcfvs"],
                    [*window_args, "--rsdx9-heap"],
                    [*window_args, "--rsdx9-fd", "13000", "--llvm-mingw", folder,
                     "--rsdx9-heap", "--rsdx9-tide"]):
        bad = subprocess.run([*cmd[:2], *invalid], capture_output=True)
        assert bad.returncode == 2
    assert default.subpixel_bits is None and default.raster_profile is None
    assert default.mip_lod is None and default.texture_filter is None
    sample_log = log.with_suffix(".sample.log")
    for key, label in (("mip_lod", "mip selection"), ("texture_filter", "texture filter"),
                       ("raster_profile", "raster profile")):
        flag = "--" + key.replace("_", "-")
        for mode, other in (("standard", "legacy"), ("legacy", "standard")):
            args = app["options"]([*base_args, flag, mode, "--subpixel-bits", "4"])
            assert getattr(args, key) == mode and args.subpixel_bits == 4
            line = f"RS-GPU {key}={mode}\n".encode("ascii")
            sample_log.write_bytes(b"other output\n" + line * 2)
            app["check_" + key](sample_log, mode)
            for payload in (b"", line + f"RS-GPU {key}={other}\n".encode("ascii")):
                sample_log.write_bytes(payload)
                try:
                    app["check_" + key](sample_log, mode)
                except SystemExit as error:
                    assert label in str(error)
                else:
                    raise AssertionError(f"unconfirmed {label}")
        for invalid in ([*window_args, flag, "unknown"],
                        ["--disk", str(dummy), "--display", "native", flag, "legacy"]):
            bad = subprocess.run([*cmd[:2], *invalid], capture_output=True)
            assert bad.returncode == 2 and flag.encode("ascii") in bad.stderr
    args = app["options"]([*base_args, "--texture-filter", "legacy", "--mip-lod", "standard"])
    assert args.texture_filter == "legacy" and args.mip_lod == "standard"
    args = app["options"]([*base_args, "--texture-filter", "standard", "--subpixel-bits", "8",
                           "--raster-profile", "legacy"])
    assert args.raster_profile == "legacy" and args.subpixel_bits == 8
    assert args.texture_filter == "standard" and args.mip_lod is None
    # Confirm overrides and inherited defaults together on an ordinary, untrained run.
    sample_log.write_bytes(b"RS-GPU raster_profile=legacy\nRS-GPU subpixel_bits=8\n"
                           b"RS-GPU mip_lod=legacy\nRS-GPU texture_filter=standard\n")
    app["check_raster_options"](sample_log, args)
    app["check_raster_options"](sample_log, default)
    for mode, bits in (("legacy", 4), ("standard", 8)):
        preset = app["options"]([*base_args, "--raster-profile", mode])
        sample_log.write_bytes((f"RS-GPU raster_profile={mode}\nRS-GPU subpixel_bits={bits}\n"
                                f"RS-GPU mip_lod={mode}\nRS-GPU texture_filter={mode}\n").encode())
        app["check_raster_options"](sample_log, preset)
        try:
            app["check_raster_options"](sample_log, args)
        except SystemExit as error:
            assert ("subpixel grid" if mode == "legacy" else "raster profile") in str(error)
        else:
            raise AssertionError("accepted an incompatible preset or ignored an override")
    grid_log = log.with_suffix(".grid.log")
    for bits in (4, 8):
        args = app["options"]([*base_args, "--subpixel-bits", str(bits)])
        assert args.subpixel_bits == bits
        line = f"RS-GPU subpixel_bits={bits}\n".encode("ascii")
        grid_log.write_bytes(b"other output\n" + line * 2)
        app["check_subpixel_grid"](grid_log, bits)
        for payload in (b"", line + f"RS-GPU subpixel_bits={12-bits}\n".encode("ascii")):
            grid_log.write_bytes(payload)
            try:
                app["check_subpixel_grid"](grid_log, bits)
            except SystemExit as error:
                assert "subpixel grid" in str(error)
            else:
                raise AssertionError("unconfirmed subpixel grid")
    for invalid in ([*window_args, "--subpixel-bits", "0"],
                    ["--disk", str(dummy), "--display", "native", "--subpixel-bits", "4"]):
        bad = subprocess.run([*cmd[:2], *invalid], capture_output=True)
        assert bad.returncode == 2 and b"--subpixel-bits" in bad.stderr
    assert not default.clone_only and app["options"]([*base_args, "--clone-only"]).clone_only
    assert default.playback_timeout is None and default.timeout == 720
    slow = app["options"]([*base_args, "--playback-timeout", "2400"])
    assert slow.playback_timeout == 2400 and slow.timeout == 2460
    assert app["options"]([*base_args, "--playback-timeout", "2400", "--timeout", "3000"]).timeout == 3000
    failed = Path(folder) / "private-output.log"
    failed.write_bytes(b"RS-GPU frame=789 ns=1 width=320\nselftest: timed out before frame 793\n"
                       b"RS-GPU frame=80 /private/pic.png\n/private/path\nselftest: timeout\n")
    message = app["playback_failure"](failed, 3, 920.19)
    assert "watchdog" in message and "before frame 793" in message and "presentation 789" in message
    assert "private" not in message and "920.2 s" in message
    assert "signal 9" in app["playback_failure"](failed, -9, 45)
    assert "without a report" in app["playback_failure"](failed, 0, 45)
    assert "test log missing" in app["playback_failure"](Path(folder) / "missing", 2, 45)
    probe9 = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder,
                             "--renderer", "cpu", "--rsdx9-sw"])
    assert probe9.rsdx9_fd == probe9.probe_frame == 13900
    assert probe9.expect_size == (1024, 768) and probe9.rsdx8_renderer == "cpu"
    assert probe9.rsdx9_sw and not probe9.rsdx8_mode and not probe9.glide_fd
    assert not probe9.rsdx9_ddi9
    surface9 = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder,
                               "--rsdx9-sw", "--rsdx9-surfaces"])
    assert surface9.rsdx9_surfaces and surface9.rsdx9_sw and surface9.rsdx9_ddi9
    probe13 = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder, "--rsdx9-ps13"])
    assert probe13.rsdx9_ps13 and probe13.rsdx9_surfaces and probe13.rsdx9_ddi9 and not probe13.rsdx9_sw
    assert not probe13.rsdx9_ps14
    probe14 = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder,
                              "--rsdx9-ps14", "--rsdx9-sw"])
    assert probe14.rsdx9_ps14 and probe14.rsdx9_ps13 and probe14.rsdx9_surfaces and probe14.rsdx9_ddi9
    assert not probe14.rsdx_unused_c7
    for api, scene in (("rsdx8", "ps"), ("rsdx9", "ps14")):
        for suffix in ([], [f"--{api}-sw"]):
            stale = app["options"]([*base_args, f"--{api}-fd", "13900", "--llvm-mingw", folder,
                                    f"--{api}-{scene}", "--rsdx-unused-c7", *suffix])
            assert stale.rsdx_unused_c7 and getattr(stale, api + "_mode") == scene
    assert probe14.rsdx9_sw
    assert not probe14.rsdx9_vs20 and not probe14.rsdx9_npot
    odd = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder,
                          "--rsdx9-npot", "--rsdx9-sw"])
    assert odd.rsdx9_npot and odd.rsdx9_vs20 and odd.rsdx9_ps14 and odd.rsdx9_ddi9 and odd.rsdx9_sw
    assert not odd.rsdx9_ps20
    pixel = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder, "--rsdx9-ps20"])
    assert pixel.rsdx9_ps20 and pixel.rsdx9_npot and pixel.rsdx9_vs20 and pixel.rsdx9_ps14 and pixel.rsdx9_ddi9
    assert not pixel.rsdx9_output
    output = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder, "--rsdx9-output"])
    assert output.rsdx9_output and output.rsdx9_ps20 and output.rsdx9_ddi9
    assert not output.rsdx9_mesh
    mesh = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder, "--rsdx9-mesh"])
    assert mesh.rsdx9_mesh and mesh.rsdx9_output and mesh.rsdx9_ps20 and mesh.rsdx9_ddi9
    assert mesh.rsdx9_mode == "mesh" and not mesh.rsdx9_bias
    assert surface9.rsdx9_mode == "surface" and probe9.rsdx9_mode == ""
    bias = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder,
                           "--rsdx9-bias", "--rsdx9-mesh", "--rsdx9-sw"])
    assert bias.rsdx9_mode == "bias" and bias.rsdx9_sw
    assert bias.rsdx9_mesh and bias.rsdx9_ps20 and not bias.rsdx9_stencil
    stencil = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder,
                              "--rsdx9-stencil", "--rsdx9-bias", "--rsdx9-sw"])
    assert stencil.rsdx9_mode == "stencil" and stencil.rsdx9_sw
    assert stencil.rsdx9_bias and not stencil.rsdx9_rtt
    rtt = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder, "--rsdx9-rtt"])
    assert rtt.rsdx9_mode == "rtt" and not rtt.rsdx9_sw
    assert rtt.rsdx9_stencil and not rtt.rsdx9_alpha
    alpha = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder,
                            "--rsdx9-alpha", "--rsdx9-sw"])
    assert alpha.rsdx9_mode == "alpha" and alpha.rsdx9_sw
    assert alpha.rsdx9_rtt and not alpha.rsdx9_twoside
    sides = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder, "--rsdx9-twoside"])
    assert sides.rsdx9_mode == "twoside" and not sides.rsdx9_sw
    assert not sides.rsdx9_address
    for name in ("d24x4s4", "d15s1", "nod15s1"):
        st = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder,
                             "--rsdx9-" + name, "--rsdx9-sw"])
        assert st.rsdx9_mode == name and st.rsdx9_sw
        assert st.rsdx9_twoside and st.rsdx9_stencil and st.rsdx9_ddi9 and not st.rsdx9_address
    for mode in ("d32f", "nod32f", "d24fs8", "nod24fs8"):
        fp = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder,
                            "--rsdx9-" + mode, "--rsdx9-sw"])
        assert fp.rsdx9_mode == mode and fp.rsdx9_sw and not fp.rsdx9_lockz
    for mode in ("zcopy", "zcopy1", "zcopy9", "zcopy24f", "noaa24f", "zcopy32", "nod32"):
        zcopy = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder,
                                "--rsdx9-" + mode, "--rsdx9-sw"])
        assert zcopy.rsdx9_mode == mode and zcopy.rsdx9_sw and not zcopy.rsdx9_aa
    texcopy = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder,
                              "--rsdx9-texcopy", "--rsdx9-sw"])
    assert texcopy.rsdx9_mode == "texcopy" and texcopy.rsdx9_sw and not texcopy.rsdx9_aa
    stamp = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder,
                           "--rsdx9-timestamp", "--rsdx9-sw"])
    assert stamp.rsdx9_mode == "timestamp" and stamp.rsdx9_sw and not stamp.rsdx9_aa
    wide = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder,
                          "--rsdx9-index32", "--rsdx9-sw"])
    assert wide.rsdx9_mode == "index32" and wide.rsdx9_sw and not wide.rsdx9_aa
    up = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder,
                        "--rsdx9-index32up", "--rsdx9-sw"])
    assert up.rsdx9_mode == "index32up" and up.rsdx9_sw and not up.rsdx9_index32
    xrgb = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder,
                          "--rsdx9-xrgb", "--rsdx9-sw"])
    assert xrgb.rsdx9_mode == "xrgb" and xrgb.rsdx9_sw and not xrgb.rsdx9_aa
    missing_fd = subprocess.run([sys.executable, root / "Scripts/test-rs-app-win2000", *base_args,
                                 "--rsdx9-mrtgamma"], capture_output=True, env={**os.environ, "LC_ALL": "C"})
    assert missing_fd.returncode == 2 and b"--rsdx9-mrtgamma requires --rsdx9-fd" in missing_fd.stderr
    gamma = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder,
                           "--rsdx9-mrtgamma", "--rsdx9-sw"])
    assert gamma.rsdx9_mode == "mrtgamma" and gamma.rsdx9_sw and not gamma.rsdx9_aa
    rt = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder,
                        "--rsdx9-unormrt", "--rsdx9-sw"])
    cv = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder,
                         "--rsdx9-chanvs", "--rsdx9-sw"])
    assert cv.rsdx9_mode == "chanvs" and cv.rsdx9_sw and not cv.rsdx9_aa
    bv = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder,
                         "--rsdx9-bumpvs", "--rsdx9-sw"])
    assert bv.rsdx9_mode == "bumpvs" and bv.rsdx9_sw and not bv.rsdx9_aa
    bc = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder,
                         "--rsdx9-bumpcube", "--rsdx9-sw"])
    assert bc.rsdx9_mode == "bumpcube" and bc.rsdx9_sw and not bc.rsdx9_aa
    volume_vs = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder,
                                "--rsdx9-bumpvol", "--rsdx9-sw"])
    assert volume_vs.rsdx9_mode == "bumpvol" and volume_vs.rsdx9_sw and not volume_vs.rsdx9_aa
    nv = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder,
                        "--rsdx9-normvs", "--rsdx9-sw"])
    assert nv.rsdx9_mode == "normvs" and nv.rsdx9_sw and not nv.rsdx9_aa
    assert rt.rsdx9_mode == "unormrt" and rt.rsdx9_sw and not rt.rsdx9_aa
    heap = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder,
                          "--rsdx9-heap", "--rsdx9-sw"])
    assert heap.texture_heap and heap.rsdx9_mode == "heap" and heap.rsdx9_sw and not heap.rsdx9_aa
    shadow = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder,
                            "--rsdx9-shadow", "--rsdx9-sw"])
    assert shadow.texture_heap and shadow.rsdx9_mode == "shadow" and shadow.rsdx9_sw and not shadow.rsdx9_aa
    pcf = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder,
                          "--rsdx9-pcf", "--rsdx9-sw"])
    assert not pcf.texture_heap and pcf.rsdx9_mode == "pcf" and pcf.rsdx9_sw and not pcf.rsdx9_aa
    for mode in ("pcfpacked", "nopcfpacked", "pcf32f", "nopcf32f", "pcf24f", "nopcf24f", "pcf32", "nopcf32"):
        probe = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder,
                                "--rsdx9-" + mode, "--rsdx9-sw"])
        assert probe.rsdx9_mode == mode and probe.rsdx9_sw and not probe.texture_heap
    pcfvs = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder,
                          "--rsdx9-pcfvs", "--rsdx9-sw"])
    assert not pcfvs.texture_heap and pcfvs.rsdx9_mode == "pcfvs" and pcfvs.rsdx9_sw and not pcfvs.rsdx9_aa
    square = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder,
                            "--rsdx9-square", "--rsdx9-sw"])
    assert square.rsdx9_mode == "square" and square.rsdx9_sw and not square.rsdx9_aa
    for name in ("pair565", "pairaa"):
        pair = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder,
                               f"--rsdx9-{name}", "--rsdx9-sw"])
        assert pair.rsdx9_mode == name and pair.rsdx9_sw and not pair.rsdx9_aa
    rtmip = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder,
                              "--rsdx9-rtmip", "--rsdx9-sw"])
    assert rtmip.rsdx9_mode == "rtmip" and rtmip.rsdx9_sw and not rtmip.rsdx9_aa
    addr = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder, "--rsdx9-address"])
    assert addr.rsdx9_mode == "address" and addr.rsdx9_twoside
    assert not addr.rsdx9_channels
    channels = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder, "--rsdx9-channels"])
    assert channels.rsdx9_mode == "channels" and channels.rsdx9_address
    assert not channels.rsdx9_srgb
    srgb = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder, "--rsdx9-srgb"])
    assert srgb.rsdx9_mode == "srgb" and srgb.rsdx9_channels
    assert not srgb.rsdx9_lod
    lod = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder, "--rsdx9-lod"])
    assert lod.rsdx9_mode == "lod" and lod.rsdx9_srgb
    assert not lod.rsdx9_aniso
    aniso = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder, "--rsdx9-aniso"])
    assert aniso.rsdx9_mode == "aniso" and aniso.rsdx9_lod
    assert not aniso.rsdx9_scanout
    scan = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder, "--rsdx9-scanout"])
    assert scan.rsdx9_mode == "scanout" and scan.rsdx9_aniso and not scan.rsdx9_clip
    clip9 = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder, "--rsdx9-clip"])
    assert clip9.rsdx9_mode == "clip" and clip9.rsdx9_scanout and not clip9.rsdx9_formats
    packed = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder, "--rsdx9-formats"])
    assert packed.rsdx9_mode == "formats" and packed.rsdx9_clip and not packed.rsdx9_event
    event = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder, "--rsdx9-event"])
    assert event.rsdx9_mode == "event" and event.rsdx9_formats and not event.rsdx9_occlusion
    occlusion = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder, "--rsdx9-occlusion"])
    assert occlusion.rsdx9_mode == "occlusion"
    assert all(getattr(occlusion, "rsdx9_" + name) == (name not in ("mrt", "volume", "autogen", "volfmt", "blocks", "vs2x", "ps2b", "ps2a", "psflow", "psdynamic", "shared", "inst", "wide", "project", "vs30", "ps30", "hlsl"))
               for name in app["DX9_PROBES"])
    mrt = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder, "--rsdx9-mrt"])
    assert mrt.rsdx9_mode == "mrt" and not mrt.rsdx9_volume and mrt.rsdx9_mrt and mrt.rsdx9_occlusion
    volume = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder, "--rsdx9-volume"])
    assert volume.rsdx9_mode == "volume" and not volume.rsdx9_autogen and volume.rsdx9_mrt
    auto = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder, "--rsdx9-autogen"])
    assert auto.rsdx9_mode == "autogen" and auto.rsdx9_volume and not auto.rsdx9_volfmt
    vfmt = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder, "--rsdx9-volfmt"])
    assert vfmt.rsdx9_mode == "volfmt" and vfmt.rsdx9_autogen and not vfmt.rsdx9_blocks
    blocks = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder, "--rsdx9-blocks"])
    assert blocks.rsdx9_mode == "blocks" and blocks.rsdx9_volfmt and not blocks.rsdx9_vs2x
    vs2x = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder, "--rsdx9-vs2x"])
    assert vs2x.rsdx9_mode == "vs2x" and vs2x.rsdx9_blocks and not vs2x.rsdx9_ps2b
    ps2b = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder, "--rsdx9-ps2b"])
    assert ps2b.rsdx9_mode == "ps2b" and ps2b.rsdx9_vs2x and not ps2b.rsdx9_ps2a
    ps2a = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder, "--rsdx9-ps2a"])
    assert ps2a.rsdx9_mode == "ps2a" and ps2a.rsdx9_ps2b and not ps2a.rsdx9_psflow
    psflow = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder, "--rsdx9-psflow"])
    assert psflow.rsdx9_mode == "psflow" and psflow.rsdx9_ps2a and not psflow.rsdx9_psdynamic
    dyn = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder, "--rsdx9-psdynamic"])
    assert dyn.rsdx9_mode == "psdynamic" and dyn.rsdx9_psflow and not dyn.rsdx9_shared
    shared = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder, "--rsdx9-shared"])
    assert shared.rsdx9_mode == "shared" and shared.rsdx9_psdynamic and not shared.rsdx9_inst
    inst = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder, "--rsdx9-inst"])
    assert inst.rsdx9_mode == "inst" and inst.rsdx9_shared and not inst.rsdx9_wide
    wide = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder, "--rsdx9-wide"])
    assert wide.rsdx9_mode == "wide" and wide.rsdx9_inst and not wide.rsdx9_project
    project = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder, "--rsdx9-project"])
    assert project.rsdx9_mode == "project" and project.rsdx9_wide and not project.rsdx9_vs30
    vs30 = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder, "--rsdx9-vs30"])
    assert vs30.rsdx9_mode == "vs30" and vs30.rsdx9_project and not vs30.rsdx9_ps30
    ps30 = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder, "--rsdx9-ps30"])
    assert ps30.rsdx9_mode == "ps30" and ps30.rsdx9_vs30 and not ps30.rsdx9_hlsl
    hlsl = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder, "--rsdx9-hlsl"])
    assert hlsl.rsdx9_mode == "hlsl" and all(getattr(hlsl, "rsdx9_" + name) for name in app["DX9_PROBES"])
    base_scan = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder,
                                 "--rsdx9-raster", "--rsdx9-sw"])
    assert base_scan.rsdx9_mode == "raster" and base_scan.rsdx9_sw
    fp = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder, "--rsdx9-fptex", "--rsdx9-sw"])
    assert fp.rsdx9_mode == "fptex" and fp.rsdx9_sw and not fp.rsdx9_ddi9
    unorm = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder, "--rsdx9-unorm", "--rsdx9-sw"])
    assert unorm.rsdx9_mode == "unorm" and unorm.rsdx9_sw and not unorm.rsdx9_ddi9
    snorm = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder, "--rsdx9-snorm", "--rsdx9-sw"])
    cx = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder, "--rsdx9-cx"])
    assert cx.rsdx9_mode == "cx" and not cx.rsdx9_sw and not cx.rsdx9_ddi9
    p8 = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder, "--rsdx9-p8", "--rsdx9-sw"])
    yuv = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder, "--rsdx9-yuv", "--rsdx9-sw"])
    assert yuv.rsdx9_mode == "yuv" and yuv.rsdx9_sw and not yuv.rsdx9_surfaces and not yuv.rsdx9_ddi9
    odd = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder, "--rsdx9-volnpot", "--rsdx9-sw"])
    assert odd.rsdx9_mode == "volnpot" and odd.rsdx9_sw and not odd.rsdx9_volume and not odd.rsdx9_ddi9
    for mode in ("yuvtex", "rgbpair", "srgbtex", "sprite", "psmip", "bumpmip", "viewport", "auto16", "autoch", "noautoch", "autowide", "noautowide", "autofp", "noautofp", "autosign", "noautosign", "cubeaniso", "volaniso", "volfallback", "wrap", "wrapfallback", "wrap3", "wrap3fallback", "fixed8", "fixed6", "fixeduv"):
        probe = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder, "--rsdx9-" + mode])
        assert probe.rsdx9_mode == mode and not probe.rsdx9_aa
    cube = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder, "--rsdx9-cubenpot"])
    assert cube.rsdx9_mode == "cubenpot" and not cube.rsdx9_sw and not cube.rsdx9_autogen and not cube.rsdx9_ddi9
    assert p8.rsdx9_mode == "p8" and p8.rsdx9_sw and not p8.rsdx9_palette and not p8.rsdx9_ddi9
    assert snorm.rsdx9_mode == "snorm" and snorm.rsdx9_sw and not snorm.rsdx9_ddi9
    rt = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder, "--rsdx9-fprt"])
    assert rt.rsdx9_mode == "fprt" and not rt.rsdx9_sw and not rt.rsdx9_ddi9
    mixed = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder,
                            "--rsdx9-fpmrt", "--rsdx9-sw"])
    assert mixed.rsdx9_mode == "fpmrt" and mixed.rsdx9_fpmrt and mixed.rsdx9_sw and not mixed.rsdx9_ddi9
    assert not any(getattr(base_scan, "rsdx9_" + name) for name in app["DX9_PROBES"])
    for version in (8, 9):
        opt = f"--rsdx{version}-"
        depth = app["options"]([*base_args, opt + "fd", "13900", "--llvm-mingw", folder, opt + "lockz", opt + "sw"])
        assert getattr(depth, f"rsdx{version}_mode") == "lockz" and getattr(depth, f"rsdx{version}_sw")
        d24 = app["options"]([*base_args, opt + "fd", "13900", "--llvm-mingw", folder, opt + "d24x8", opt + "sw"])
        assert getattr(d24, f"rsdx{version}_mode") == "d24x8" and getattr(d24, f"rsdx{version}_sw")
        pal = app["options"]([*base_args, opt + "fd", "13900", "--llvm-mingw", folder, opt + "palette", opt + "sw"])
        assert getattr(pal, f"rsdx{version}_mode") == "palette" and getattr(pal, f"rsdx{version}_sw")
        blend = app["options"]([*base_args, opt + "fd", "13900", "--llvm-mingw", folder, opt + "texblend", opt + "sw"])
        assert getattr(blend, f"rsdx{version}_mode") == "texblend" and getattr(blend, f"rsdx{version}_sw")
        operands = app["options"]([*base_args, opt + "fd", "13900", "--llvm-mingw", folder, opt + "texargs", opt + "sw"])
        assert getattr(operands, f"rsdx{version}_mode") == "texargs" and getattr(operands, f"rsdx{version}_sw")
        premod = app["options"]([*base_args, opt + "fd", "13900", "--llvm-mingw", folder, opt + "premod", opt + "sw"])
        assert getattr(premod, f"rsdx{version}_mode") == "premod" and getattr(premod, f"rsdx{version}_sw")
        tween = app["options"]([*base_args, opt + "fd", "13900", "--llvm-mingw", folder, opt + "tween", opt + "sw"])
        assert getattr(tween, f"rsdx{version}_mode") == "tween" and getattr(tween, f"rsdx{version}_sw")
        aax = app["options"]([*base_args, opt + "fd", "13900", "--llvm-mingw", folder, opt + "aax8", opt + "sw"])
        assert getattr(aax, f"rsdx{version}_mode") == "aax8" and getattr(aax, f"rsdx{version}_sw")
        assert version == 8 or aax.rsdx9_aa
        for name in ("aas4", "aas1"):
            aas = app["options"]([*base_args, opt + "fd", "13900", "--llvm-mingw", folder, opt + name, opt + "sw"])
            assert getattr(aas, f"rsdx{version}_mode") == name and getattr(aas, f"rsdx{version}_sw")
            assert version == 8 or aas.rsdx9_aa
        nine = app["options"]([*base_args, opt + "fd", "13900", "--llvm-mingw", folder, opt + "aa9", opt + "sw"])
        assert getattr(nine, f"rsdx{version}_mode") == "aa9" and getattr(nine, f"rsdx{version}_sw")
        assert version == 8 or nine.rsdx9_aa
        fog = app["options"]([*base_args, opt + "fd", "13900", "--llvm-mingw", folder, opt + "fog", opt + "sw"])
        assert getattr(fog, f"rsdx{version}_mode") == "fog" and getattr(fog, f"rsdx{version}_sw")
        assert not any(getattr(fog, "rsdx9_" + name) for name in app["DX9_PROBES"])
        for probe in (("lines", "polygon", "lineaa") if version == 9 else ("lines", "polygon")):
            edge = app["options"]([*base_args, opt + "fd", "13900", "--llvm-mingw", folder, opt + probe, opt + "sw"])
            assert getattr(edge, f"rsdx{version}_mode") == probe and getattr(edge, f"rsdx{version}_sw")
        tx = app["options"]([*base_args, opt + "fd", "13900", "--llvm-mingw", folder, opt + "aatex", opt + "sw"])
        assert getattr(tx, f"rsdx{version}_mode") == "aatex" and getattr(tx, f"rsdx{version}_sw")
        win = app["options"]([*window_args, opt + "fd", "13900", "--llvm-mingw", folder, opt + "aawin", opt + "sw"])
        assert getattr(win, f"rsdx{version}_mode") == "aawin" and getattr(win, f"rsdx{version}_sw")
        assert not any(getattr(depth, "rsdx9_" + name) for name in app["DX9_PROBES"])
    res = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder, "--rsdx9-resolve"])
    assert res.rsdx9_aa and res.rsdx9_mode == "resolve"
    chain = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder, "--rsdx9-chain"])
    assert chain.rsdx9_aa and chain.rsdx9_mode == "chain"
    chain = app["options"]([*base_args, "--rsdx8-fd", "13900", "--llvm-mingw", folder, "--rsdx8-chain", "--rsdx8-sw"])
    assert chain.rsdx8_sw and chain.rsdx8_mode == "chain"
    res = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder, "--rsdx9-resolve-alpha"])
    assert res.rsdx9_aa and res.rsdx9_resolve and res.rsdx9_mode == "resolvealpha"
    res = app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder,
                          "--rsdx9-centroid", "--rsdx9-sw"])
    assert res.rsdx9_aa and res.rsdx9_resolve and res.rsdx9_resolve_alpha and res.rsdx9_sw
    assert res.rsdx9_mode == "centroid"
    rgb = app["options"]([*window_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder, "--rsdx9-aargb"])
    assert rgb.rsdx9_aa and rgb.rsdx9_aawin and rgb.rsdx9_mode == "aargb"
    assert sum(app["dx9_counts"]({name: True for name in app["DX9_PROBES"]}).values()) == 789-24
    assert app["options"]([*base_args, "--rsdx9-fd", "13900", "--llvm-mingw", folder,
                           "--rsdx9-ddi9"]).rsdx9_ddi9
    assert not app["options"](base_args).presentation_window
    mirror = app["options"]([*base_args, "--glide-fd", "13900", "--llvm-mingw", folder,
                             "--glide-api", "3", "--glide-mirror"])
    assert mirror.glide_mirror and mirror.glide_api == 3
    early = app["options"]([*base_args, "--glide-fd", "13900", "--llvm-mingw", folder,
                            "--glide-api", "21"])
    assert early.glide_api == 21 and not early.glide_mode
    live = app["options"]([*base_args, "--glide-fd", "13900", "--llvm-mingw", folder,
                           "--glide-api", "21", "--glide-read"])
    assert live.glide_mode == "read" and live.glide_read and not live.game_modes
    for version in ("21", "3"):
        smooth = app["options"]([*base_args, "--glide-fd", "13900", "--llvm-mingw", folder,
                                 "--glide-api", version, "--glide-smooth"])
        assert smooth.glide_smooth and smooth.glide_api == int(version) and smooth.glide_mode == "smooth"
    for extra in (["2"], ["21", "--glide-fog"], ["3", "--glide-3df"]):
        bad = subprocess.run([*cmd[:2], *base_args, "--glide-fd", "13900", "--glide-api",
                              *extra, "--glide-smooth"], capture_output=True)
        assert bad.returncode == 2 and b"--glide-smooth requires" in bad.stderr, bad.stderr
    for version in ("21", "2", "3"):
        files = app["options"]([*base_args, "--glide-fd", "13900", "--llvm-mingw", folder,
                                "--glide-api", version, "--glide-3df"])
        assert files.glide_mode == "3df" and files.glide_3df and files.glide_api == int(version)
    bad = subprocess.run([*cmd[:2], *base_args, "--glide-fd", "13900", "--glide-api", "21",
                          "--glide-3df", "--glide-modes"], capture_output=True)
    assert bad.returncode == 2 and b"--glide-modes requires" in bad.stderr, bad.stderr
    for api in (8, 9, 21):
        prefix = f"--rsdx{api}" if api != 21 else "--glide"
        extra = ["--glide-api", "21"] if api == 21 else [prefix + "-sw"]
        sweep = app["options"]([*base_args, prefix + "-fd", "13900", "--llvm-mingw", folder,
                                *extra, prefix + "-modes"])
        assert sweep.game_modes and getattr(sweep, prefix[2:] + "_mode") == "modes"
    depth = app["options"]([*base_args, "--glide-fd", "13900", "--llvm-mingw", folder, "--glide-depth"])
    assert depth.glide_depth and depth.glide_api == 2
    gamma = app["options"]([*base_args, "--glide-fd", "13900", "--llvm-mingw", folder, "--glide-gamma"])
    assert gamma.glide_gamma and gamma.glide_api == 2
    lodg = app["options"]([*base_args, "--glide-fd", "13900", "--llvm-mingw", folder, "--glide-lod"])
    assert lodg.glide_lod and not lodg.glide_gamma and not lodg.glide_depth
    for version in ("2", "3"):
        detail = app["options"]([*base_args, "--glide-fd", "13900", "--llvm-mingw", folder,
                                 "--glide-api", version, "--glide-detail"])
        assert detail.glide_detail and detail.glide_mode == "detail" and not detail.glide_lod
        multiple = app["options"]([*base_args, "--glide-fd", "13900", "--llvm-mingw", folder,
                                   "--glide-api", version, "--glide-multibase"])
        assert multiple.glide_multibase and multiple.glide_mode == "multibase" and not multiple.glide_detail
        fog = app["options"]([*base_args, "--glide-fd", "13900", "--llvm-mingw", folder,
                              "--glide-api", version, "--glide-fog"])
        assert fog.glide_fog and fog.glide_mode == "fog" and not fog.glide_multibase
    ncc = app["options"]([*base_args, "--glide-fd", "13900", "--llvm-mingw", folder, "--glide-ncc"])
    assert ncc.glide_mode == "ncc" and not ncc.glide_lod and not ncc.glide_pair
    palette = app["options"]([*base_args, "--glide-fd", "13900", "--llvm-mingw", folder,
                              "--glide-api", "3", "--glide-palette"])
    assert palette.glide_mode == "palette" and not palette.glide_ncc
    unit = app["options"]([*base_args, "--glide-fd", "13900", "--llvm-mingw", folder,
                           "--glide-api", "3", "--glide-pointcast"])
    assert unit.glide_mode == "pointcast" and not unit.glide_palette and not unit.glide_ncc
    compressed = app["options"]([*base_args, "--glide-fd", "13900", "--llvm-mingw", folder,
                                 "--glide-api", "3", "--glide-fxt1"])
    assert compressed.glide_mode == "fxt1" and not compressed.glide_texchroma
    dxt = app["options"]([*base_args, "--glide-fd", "13900", "--llvm-mingw", folder,
                          "--glide-api", "3", "--glide-dxt"])
    assert dxt.glide_mode == "dxt" and not dxt.glide_fxt1
    video = app["options"]([*base_args, "--glide-fd", "13900", "--llvm-mingw", folder,
                            "--glide-api", "3", "--glide-video"])
    assert video.glide_mode == "video" and not video.glide_dxt
    rgba = app["options"]([*base_args, "--glide-fd", "13900", "--llvm-mingw", folder,
                           "--glide-api", "3", "--glide-rgba"])
    assert rgba.glide_mode == "rgba" and not rgba.glide_video
    fifteen = app["options"]([*base_args, "--glide-fd", "13900", "--llvm-mingw", folder,
                              "--glide-api", "3", "--glide-argb1555"])
    assert fifteen.glide_mode == "argb1555" and not fifteen.glide_rgba
    for probe in ("blend16", "ss2", "ss2a1", "ss2a8", "ss4", "ss4a1", "ss4a8", "ss8", "ss8a1", "ss8a8"):
        ssaa = app["options"]([*base_args, "--glide-fd", "13900", "--llvm-mingw", folder,
                               "--glide-api", "3", "--glide-" + probe])
        assert ssaa.glide_mode == probe and not ssaa.glide_argb1555
        assert ssaa.expect_size == ((640, 480) if probe == "blend16" else (1024, 768))
    pixel = app["options"]([*base_args, "--glide-fd", "13900", "--llvm-mingw", folder,
                            "--glide-api", "3", "--glide-pixel"])
    assert pixel.glide_mode == "pixel" and not pixel.glide_rgba
    prefog = app["options"]([*base_args, "--glide-fd", "13900", "--llvm-mingw", folder,
                             "--glide-api", "3", "--glide-prefog"])
    assert prefog.glide_mode == "prefog" and not prefog.glide_pixel
    aux32 = app["options"]([*base_args, "--glide-fd", "13900", "--llvm-mingw", folder,
                            "--glide-api", "3", "--glide-aux32"])
    assert aux32.glide_mode == "aux32" and not aux32.glide_prefog
    pipeline = app["options"]([*base_args, "--glide-fd", "13900", "--llvm-mingw", folder,
                               "--glide-api", "3", "--glide-pipe32"])
    assert pipeline.glide_mode == "pipe32" and not pipeline.glide_aux32
    for mode in ("buffer", "buffer15", "nobuffer", "tall", "notall"):
        target = app["options"]([*base_args, "--glide-fd", "16100", "--llvm-mingw", folder,
                                  "--glide-api", "3", "--glide-" + mode])
        assert target.glide_mode == mode and getattr(target, "glide_" + mode)
        assert (target.glide_buffer + target.glide_buffer15 + target.glide_nobuffer +
                target.glide_tall + target.glide_notall) == 1
    shared = app["options"]([*base_args, "--glide-fd", "13900", "--llvm-mingw", folder,
                             "--glide-api", "3", "--glide-uma"])
    assert shared.glide_mode == "uma" and not shared.glide_fxt1
    large = app["options"]([*base_args, "--glide-fd", "16100", "--llvm-mingw", folder,
                            "--glide-api", "3", "--glide-big"])
    assert large.glide_mode == "big" and not large.glide_uma
    bad = subprocess.run([sys.executable, root / "Scripts/test-rs-app-win2000", *base_args,
                          "--llvm-mingw", folder, "--glide-fd", "16100", "--glide-api", "3",
                          "--glide-big", "--glide-uma"], capture_output=True,
                         env={**os.environ, "LC_ALL": "C"})
    assert bad.returncode == 2 and b"without other Glide probes" in bad.stderr
    env = app["options"]([*base_args, "--glide-fd", "13900", "--llvm-mingw", folder,
                          "--glide-api", "3", "--glide-mesafx", str(Path(__file__)), "--glide-mesafx-combine"])
    assert env.glide_mesafx_combine and not env.glide_mode and env.glide_mesafx.is_file()
    blocks = app["options"]([*base_args, "--glide-fd", "16100", "--llvm-mingw", folder,
                             "--glide-api", "3", "--glide-mesafx", str(Path(__file__)), "--glide-mesafx-s3tc"])
    assert blocks.glide_mesafx_s3tc and not blocks.glide_mesafx_combine and not blocks.glide_mode
    fxt = app["options"]([*base_args, "--glide-fd", "16100", "--llvm-mingw", folder,
                          "--glide-api", "3", "--glide-mesafx", str(Path(__file__)), "--glide-mesafx-fxt1"])
    assert fxt.glide_mesafx_fxt1 and not fxt.glide_mesafx_s3tc and not fxt.glide_mode
    video_texture = app["options"]([*base_args, "--glide-fd", "16100", "--llvm-mingw", folder,
                                    "--glide-api", "3", "--glide-mesafx", str(Path(__file__)), "--glide-mesafx-ycbcr"])
    assert video_texture.glide_mesafx_ycbcr and not video_texture.glide_mode
    large_gl = app["options"]([*base_args, "--glide-fd", "16100", "--llvm-mingw", folder,
                               "--glide-api", "3", "--glide-mesafx", str(Path(__file__)), "--glide-mesafx-large"])
    assert large_gl.glide_mesafx_large and not large_gl.glide_mode
    rgba = app["options"]([*base_args, "--glide-fd", "16100", "--llvm-mingw", folder,
                           "--glide-api", "3", "--glide-mesafx", str(Path(__file__)), "--glide-mesafx-rgba"])
    assert rgba.glide_mesafx_rgba and not rgba.glide_mode
    winbuf = [*window_args, "--glide-fd", "16100", "--llvm-mingw", folder, "--glide-api", "3", "--glide-winbuf"]
    winpipe = [*winbuf[:-1], "--glide-winpipe"]
    pipeline = app["options"](winpipe)
    assert pipeline.glide_mode == "winpipe" and pipeline.glide_winpipe and not pipeline.glide_winbuf
    winpipe16 = [*winbuf[:-1], "--glide-winpipe16"]
    narrow = app["options"](winpipe16)
    assert narrow.glide_mode == "winpipe16" and narrow.glide_winpipe16 and not narrow.glide_winpipe
    window = app["options"](winbuf)
    assert window.glide_mode == "winbuf" and window.glide_winbuf and not window.glide_buffer
    for invalid in (["--flips"], ["--gpu-log", str(log.with_suffix(".winbuf.log"))]):
        bad = subprocess.run([sys.executable, root / "Scripts/test-rs-app-win2000", *winbuf, *invalid],
                             capture_output=True, env={**os.environ, "LC_ALL": "C"})
        assert bad.returncode == 2 and b"Windowed Glide uses blits" in bad.stderr, bad.stderr
        for opts in (winpipe, winpipe16):
            bad = subprocess.run([sys.executable, root / "Scripts/test-rs-app-win2000", *opts, *invalid],
                                 capture_output=True, env={**os.environ, "LC_ALL": "C"})
            assert bad.returncode == 2 and b"Windowed Glide uses blits" in bad.stderr, bad.stderr
    mesa_window = [*window_args, "--glide-fd", "16100", "--llvm-mingw", folder,
                   "--glide-api", "3", "--glide-mesafx", str(Path(__file__)), "--glide-mesafx-window"]
    window = app["options"](mesa_window)
    assert window.glide_mesafx_window and not window.glide_mesafx_rgba and not window.glide_mode
    for invalid in (["--flips"], ["--gpu-log", str(log.with_suffix(".mesa.log"))]):
        bad = subprocess.run([sys.executable, root / "Scripts/test-rs-app-win2000", *mesa_window, *invalid],
                             capture_output=True, env={**os.environ, "LC_ALL": "C"})
        assert bad.returncode == 2 and b"Windowed MesaFX uses blits" in bad.stderr, bad.stderr
    fog = app["options"]([*base_args, "--glide-fd", "16100", "--llvm-mingw", folder,
                          "--glide-api", "3", "--glide-mesafx", str(Path(__file__)), "--glide-mesafx-fog"])
    assert fog.glide_mesafx_fog and not fog.glide_mesafx_rgba and not fog.glide_mode
    blend = app["options"]([*base_args, "--glide-fd", "16100", "--llvm-mingw", folder,
                            "--glide-api", "3", "--glide-mesafx", str(Path(__file__)), "--glide-mesafx-blend"])
    assert blend.glide_mesafx_blend and not blend.glide_mesafx_fog and not blend.glide_mode
    for ext in ("combine", "nocombine"):
        h5 = app["options"]([*base_args, "--glide-fd", "13900", "--llvm-mingw", folder,
                             "--glide-api", "3", "--glide-" + ext])
        assert h5.glide_mode == ext and h5.glide_combine != h5.glide_nocombine
    bad = subprocess.run([*cmd[:2], *base_args, "--glide-fd", "13900", "--glide-api", "3",
                          "--glide-combine", "--glide-nocombine"], capture_output=True)
    assert bad.returncode == 2 and b"--glide-nocombine requires" in bad.stderr, bad.stderr
    chroma = app["options"]([*base_args, "--glide-fd", "13900", "--llvm-mingw", folder,
                             "--glide-api", "3", "--glide-range"])
    assert chroma.glide_mode == "range" and not chroma.glide_palette
    tex = app["options"]([*base_args, "--glide-fd", "13900", "--llvm-mingw", folder,
                          "--glide-api", "3", "--glide-texchroma"])
    assert tex.glide_mode == "texchroma" and not tex.glide_range
    history = app["options"]([*base_args, "--glide-fd", "13900", "--llvm-mingw", folder,
                              "--glide-api", "3", "--glide-history"])
    assert history.glide_mode == "history" and not history.glide_scanout
    wide_history = app["options"]([*base_args, "--glide-fd", "13900", "--llvm-mingw", folder,
                                   "--glide-api", "3", "--glide-history32"])
    assert wide_history.glide_mode == "history32" and not wide_history.glide_history
    old = app["options"]([*base_args, "--glide-fd", "13900", "--llvm-mingw", folder,
                          "--glide-api", "3", "--glide-nohistory32"])
    assert old.glide_mode == "nohistory32" and not old.glide_history32
    for opt in ("stats32", "nostats32", "stipple32", "nostipple32", "raw32", "noraw32", "rawz32", "norawz32"):
        parsed = app["options"]([*base_args, "--glide-fd", "13900", "--llvm-mingw", folder,
                                 "--glide-api", "3", "--glide-" + opt])
        assert parsed.glide_mode == opt and not parsed.glide_stats
    bad = subprocess.run([*cmd[:2], *base_args, "--glide-fd", "13900", "--glide-api", "3",
                          "--glide-history32", "--glide-rgba"], capture_output=True)
    assert bad.returncode == 2 and b"--glide-history32 requires" in bad.stderr, bad.stderr
    bad = subprocess.run([*cmd[:2], *base_args, "--glide-fd", "13900", "--glide-api", "3",
                          "--glide-range", "--glide-texchroma"], capture_output=True)
    assert bad.returncode == 2 and b"--glide-texchroma requires" in bad.stderr, bad.stderr
    bad = subprocess.run([*cmd[:2], *base_args, "--glide-fd", "13900", "--glide-api", "3",
                          "--glide-palette", "--glide-range"], capture_output=True)
    assert bad.returncode == 2 and b"--glide-range requires" in bad.stderr, bad.stderr
    legacy = app["options"]([*base_args, "--glide-fd", "13900", "--llvm-mingw", folder, "--glide-legacy"])
    assert legacy.glide_mode == "legacy" and legacy.glide_api == 2 and not legacy.glide_pair
    for api in (2, 3, 21):
        restore = app["options"]([*base_args, "--glide-fd", "13900", "--llvm-mingw", folder,
                                  "--glide-api", str(api), "--glide-restore"])
        assert restore.glide_restore and restore.glide_api == api and restore.glide_mode == "restore"
        assert restore.expect_size == (640, 480)
    front = app["options"]([*base_args, "--glide-fd", "13900", "--llvm-mingw", folder, "--glide-front"])
    assert front.glide_front and not front.glide_scanout
    triple = app["options"]([*base_args, "--glide-fd", "13900", "--llvm-mingw", folder, "--glide-triple"])
    assert triple.glide_mode == "triple" and not triple.glide_front
    assert front.glide_mode == "front"
    lfb = app["options"]([*base_args, "--glide-fd", "13900", "--llvm-mingw", folder, "--glide-lfb"])
    assert lfb.glide_mode == "lfb" and not lfb.glide_front
    aux = app["options"]([*base_args, "--glide-fd", "13900", "--llvm-mingw", folder, "--glide-aux16"])
    assert aux.glide_mode == "aux16" and not aux.glide_lfb
    pipe = app["options"]([*base_args, "--glide-fd", "13900", "--llvm-mingw", folder, "--glide-pipe"])
    assert pipe.glide_mode == "pipe" and not pipe.glide_aux16
    assert app["glide_gamma_rgb"](0, 2) == (0, 0, 0)
    assert app["glide_gamma_rgb"](0xffff, 3) == (255, 255, 255)
    assert app["glide_gamma_rgb"](0x4108, 3) == (106, 20, 11)
    mips = app["options"]([*base_args, "--rsdx8-fd", "13900", "--llvm-mingw", folder, "--rsdx8-channels"])
    assert mips.rsdx8_mode == "channels"
    bias = app["options"]([*base_args, "--rsdx8-fd", "13900", "--llvm-mingw", folder, "--rsdx8-lod"])
    assert bias.rsdx8_mode == "lod"
    af = app["options"]([*base_args, "--rsdx8-fd", "13900", "--llvm-mingw", folder, "--rsdx8-aniso"])
    assert af.rsdx8_mode == "aniso"
    for version in ("8", "9"):
        fd = "--rsdx" + version
        for sw in (False, True):
            af = app["options"]([*base_args, fd + "-fd", "13900", "--llvm-mingw", folder,
                                 fd + "-cubeaniso", *([fd + "-sw"] if sw else [])])
            assert getattr(af, "rsdx" + version + "_mode") == "cubeaniso"
            assert getattr(af, "rsdx" + version + "_sw") == sw
            seam = app["options"]([*base_args, fd + "-fd", "13900", "--llvm-mingw", folder,
                                   fd + "-wrap", *([fd + "-sw"] if sw else [])])
            assert getattr(seam, "rsdx" + version + "_mode") == "wrap"
            assert getattr(seam, "rsdx" + version + "_sw") == sw
    edge = app["options"]([*base_args, "--rsdx8-fd", "13900", "--llvm-mingw", folder, "--rsdx8-edge"])
    assert edge.rsdx8_mode == "edge"
    proj8 = app["options"]([*base_args, "--rsdx8-fd", "13900", "--llvm-mingw", folder,
                            "--rsdx8-project", "--rsdx8-sw"])
    assert proj8.rsdx8_mode == "project" and proj8.rsdx8_sw
    dynamic = app["options"]([*base_args, "--rsdx8-fd", "13900", "--llvm-mingw", folder,
                               "--rsdx8-dynamic", "--rsdx8-sw"])
    assert dynamic.rsdx8_mode == "dynamic" and dynamic.rsdx8_sw
    tail = app["options"]([*base_args, "--rsdx8-fd", "13900", "--llvm-mingw", folder,
                           "--rsdx8-dxttail", "--rsdx8-sw"])
    assert tail.rsdx8_mode == "dxttail" and tail.rsdx8_sw
    scan8 = app["options"]([*base_args, "--rsdx8-fd", "13900", "--llvm-mingw", folder, "--rsdx8-scanout"])
    assert scan8.rsdx8_mode == "scanout"
    for version in ("3", "21"):
        bad = subprocess.run([*cmd[:2], *base_args, "--glide-fd", "13900", "--glide-api", version,
                              "--glide-legacy"], capture_output=True)
        assert bad.returncode == 2 and b"--glide-legacy requires --glide-api 2" in bad.stderr, bad.stderr
    for version in ("2", "21"):
        mp = app["options"]([*base_args, "--glide-fd", "13900", "--llvm-mingw", folder,
                             "--glide-api", version, "--glide-mp"])
        assert mp.glide_mp and mp.glide_api == int(version) and mp.glide_mode == "mp"
    bad = subprocess.run([*cmd[:2], *base_args, "--glide-fd", "13900", "--glide-api", "3",
                          "--glide-mp"], capture_output=True)
    assert bad.returncode == 2 and b"--glide-mp requires --glide-api 2 or 21" in bad.stderr
    fog21 = app["options"]([*base_args, "--glide-fd", "13900", "--llvm-mingw", folder,
                            "--glide-api", "21", "--glide-fog"])
    assert fog21.glide_api == 21 and fog21.glide_mode == "fog"
    for version in ("2", "21", "3"):
        a = app["options"]([*base_args, "--glide-fd", "13900", "--llvm-mingw", folder,
                            "--glide-api", version, "--glide-aa"])
        assert a.glide_aa and a.glide_api == int(version) and a.glide_mode == "aa"
        p = app["options"]([*base_args, "--glide-fd", "13900", "--llvm-mingw", folder,
                            "--glide-api", version, "--glide-stats"])
        assert p.glide_stats and p.glide_mode == "stats" and p.glide_api == int(version)
        d = app["options"]([*base_args, "--glide-fd", "13900", "--llvm-mingw", folder,
                            "--glide-api", version, "--glide-dither"])
        assert d.glide_dither and d.glide_api == int(version) and d.glide_mode == "dither"
        alpha = app["options"]([*base_args, "--glide-fd", "13900", "--llvm-mingw", folder,
                                "--glide-api", version, "--glide-alpha"])
        assert alpha.glide_alpha and alpha.glide_api == int(version) and alpha.glide_mode == "alpha"
    stipple = app["options"]([*base_args, "--glide-fd", "13900", "--llvm-mingw", folder,
                              "--glide-api", "3", "--glide-stipple"])
    assert stipple.glide_stipple and stipple.glide_mode == "stipple"
    for mode in ("key", "lfb", "triple", "multibase"):
        bad = subprocess.run([*cmd[:2], *base_args, "--glide-fd", "13900", "--glide-api", "21",
                              "--glide-" + mode], capture_output=True)
        assert bad.returncode == 2 and b"--glide-api 21 uses" in bad.stderr, bad.stderr
    for other in ("--glide-buffer15", "--glide-winbuf", "--glide-winpipe", "--glide-winpipe16", "--glide-nobuffer", "--glide-uma", "--glide-tall", "--glide-notall"):
        bad = subprocess.run([*cmd[:2], *base_args, "--glide-fd", "16100", "--glide-api", "3",
                              "--glide-buffer", other], capture_output=True,
                             env={**os.environ, "LC_ALL": "C"})
        assert bad.returncode == 2 and b"without other Glide probes" in bad.stderr, bad.stderr
    for version in ([], ["--glide-api", "2"], ["--glide-api", "21"]):
        bad = subprocess.run([*cmd[:2], *base_args, "--glide-fd", "13900", *version, "--glide-mirror"],
                             capture_output=True, env={**os.environ, "LC_ALL": "C"})
        assert bad.returncode == 2 and b"--glide-mirror requires" in bad.stderr, bad.stderr
    bad = subprocess.run([*cmd[:2], *base_args, "--glide-fd", "13900", "--glide-gamma", "--glide-depth"],
                         capture_output=True, env={**os.environ, "LC_ALL": "C"})
    assert bad.returncode == 2 and b"--glide-gamma requires" in bad.stderr, bad.stderr
    bad = subprocess.run([*cmd[:2], *base_args, "--glide-fd", "13900", "--glide-lod", "--glide-gamma"],
                         stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    assert bad.returncode == 2 and b"--glide-lod requires" in bad.stderr, bad.stderr
    bad = subprocess.run([*cmd[:2], *base_args, "--glide-fd", "13900", "--glide-front", "--glide-scanout"],
                         capture_output=True, env={**os.environ, "LC_ALL": "C"})
    assert bad.returncode == 2 and b"--glide-front requires" in bad.stderr, bad.stderr
    bad = subprocess.run([*cmd[:2], *base_args, "--glide-fd", "13900", "--glide-front", "--glide-triple"],
                         capture_output=True)
    assert bad.returncode == 2 and b"--glide-triple requires" in bad.stderr, bad.stderr
    bad = subprocess.run([*cmd[:2], *base_args, "--glide-fd", "13900", "--glide-lfb", "--glide-front"],
                         stderr=subprocess.PIPE)
    assert bad.returncode == 2 and b"--glide-lfb requires" in bad.stderr, bad.stderr
    bad = subprocess.run([*cmd[:2], *base_args, "--glide-fd", "13900", "--glide-lfb", "--glide-aux16"],
                         capture_output=True)
    assert bad.returncode == 2 and b"--glide-aux16 requires" in bad.stderr, bad.stderr
    bad = subprocess.run([*cmd[:2], *base_args, "--glide-fd", "13900", "--glide-aux16", "--glide-pipe"],
                         capture_output=True)
    assert bad.returncode == 2 and b"--glide-pipe requires" in bad.stderr, bad.stderr
    assert app["options"]([*base_args, "--presentation-window"]).presentation_window
    delayed = app["options"]([*base_args, "--presentation-window", "--presentation-start", "75"])
    assert delayed.presentation_start == 75
    assert app["options"]([*base_args, "--keys", "17993:return,17998:up+1",
                           "--mouse", "17993:L,17998:r+1,17999:@3/2,17999:0/-1"]).keys
    for option, events in (("--keys", "17994:up"), ("--keys", "12500:up+8,17700:return+300"),
                           ("--mouse", "17999:L+1"), ("--mouse", "17994:r"),
                           ("--mouse", "18000:@12/34"), ("--mouse", "18000:-4/3")):
        bad = subprocess.run([*cmd[:2], *base_args, option, events], capture_output=True)
        assert bad.returncode == 2 and b"ends outside frames" in bad.stderr, bad.stderr
    bad = subprocess.run([*cmd[:2], *base_args, "--glide-api", "3", "--glide-fd", "13900", "--llvm-mingw", folder,
                          "--glide-ss2", "--glide-ss4"], capture_output=True)
    assert bad.returncode == 2 and b"--glide-ss4 requires" in bad.stderr, bad.stderr
    bad = subprocess.run([*cmd[:2], *base_args, "--glide-api", "3", "--glide-fd", "13900", "--llvm-mingw", folder,
                          "--glide-ss4", "--glide-ss8"], capture_output=True)
    assert bad.returncode == 2 and b"--glide-ss8 requires" in bad.stderr, bad.stderr
    for extra, key in [
        (["--presentation-start", "1"], b"requires --presentation-window"),
        (["--playback-timeout", "0"], b"--playback-timeout requires"),
        (["--playback-timeout", "4294967296"], b"--playback-timeout requires"),
        (["--presentation-window", "--presentation-start", "0"], b"a positive frame"),
        (["--presentation-window", "--presentation-start", "12000", "--frames", "12000"], b"a positive frame"),
        (["--black-log", "a.log"], b"--black-log requires"),
        (["--black-log", str(ordinary)], b"--black-log requires"),
        (["--black-log", str(valid_black), "--compare-app", str(folder)], b"require a single app"),
        (["--quality-images", folder], b"--quality-images requires"),
        (["--presentation-window"], b"requires --flips and --gpu-log"),
        (["--presentation-window", "--flips"], b"requires --flips and --gpu-log"),
        ([], b"requires --display rs-gpu"),
        (["--mouse", "11499:L+2"], b"at least 1500 frames"),
        (["--mouse", "12500:L+2,11100:@0/0"], b"at least 1500 frames"),
        (["--mouse", "12500:L+2", "--voodoo2", "1"], b"integrated GPU"),
        (["--mouse", "12500:L+2", "--rsdx8-fd", "10000"], b"not allowed"),
        (["--rsdx9-fd", "10000"], b"not allowed"),
        (["--rsdx9-sw"], b"--rsdx9-sw requires"),
        (["--rsdx9-ddi9"], b"--rsdx9-ddi9 requires"),
        (["--rsdx9-surfaces"], b"--rsdx9-surfaces requires"),
        (["--rsdx9-ps13"], b"--rsdx9-ps13 requires"),
        (["--rsdx9-ps14"], b"--rsdx9-ps14 requires"),
        (["--rsdx-unused-c7"], b"--rsdx-unused-c7 requires"),
        (["--rsdx9-vs20"], b"--rsdx9-vs20 requires"),
        (["--rsdx9-npot"], b"--rsdx9-npot requires"),
        (["--rsdx9-ps20"], b"--rsdx9-ps20 requires"),
        (["--rsdx9-output"], b"--rsdx9-output requires"),
        (["--rsdx9-mesh"], b"--rsdx9-mesh requires"),
        (["--rsdx9-bias"], b"--rsdx9-bias requires"),
        (["--rsdx9-stencil"], b"--rsdx9-stencil requires"),
        (["--rsdx9-rtt"], b"--rsdx9-rtt requires"),
        (["--rsdx9-alpha"], b"--rsdx9-alpha requires"),
        (["--rsdx9-twoside"], b"--rsdx9-twoside requires"),
        (["--rsdx9-address"], b"--rsdx9-address requires"),
        (["--rsdx9-channels"], b"--rsdx9-channels requires"),
        (["--rsdx9-srgb"], b"--rsdx9-srgb requires"),
        (["--rsdx9-lod"], b"--rsdx9-lod requires"),
        (["--rsdx9-aniso"], b"--rsdx9-aniso requires"),
        (["--rsdx9-scanout"], b"--rsdx9-scanout requires"),
        (["--glide-history"], b"--glide-history requires"),
        (["--glide-history32"], b"--glide-history32 requires"),
        (["--glide-nohistory32"], b"--glide-nohistory32 requires"),
        (["--glide-stats32"], b"--glide-stats32 requires"),
        (["--glide-nostats32"], b"--glide-nostats32 requires"),
        (["--glide-stipple32"], b"--glide-stipple32 requires"),
        (["--glide-nostipple32"], b"--glide-nostipple32 requires"),
        (["--glide-raw32"], b"--glide-raw32 requires"),
        (["--glide-noraw32"], b"--glide-noraw32 requires"),
        (["--glide-rawz32"], b"--glide-rawz32 requires"),
        (["--glide-norawz32"], b"--glide-norawz32 requires"),
        (["--glide-stats"], b"--glide-stats requires"),
        (["--glide-stipple"], b"--glide-stipple requires"),
        (["--glide-front"], b"--glide-front requires"),
        (["--glide-triple"], b"--glide-triple requires"),
        (["--glide-lfb"], b"--glide-lfb requires"),
        (["--glide-aux16"], b"--glide-aux16 requires"),
        (["--glide-pipe"], b"--glide-pipe requires"),
        (["--rsdx9-clip"], b"--rsdx9-clip requires"),
        (["--rsdx9-formats"], b"--rsdx9-formats requires"),
        (["--rsdx9-event"], b"--rsdx9-event requires"),
        (["--rsdx9-occlusion"], b"--rsdx9-occlusion requires"),
        (["--rsdx9-mrt"], b"--rsdx9-mrt requires"),
        (["--rsdx9-raster"], b"--rsdx9-raster requires"),
        (["--rsdx9-unorm"], b"--rsdx9-unorm requires"),
        (["--rsdx9-yuv"], b"--rsdx9-yuv requires"),
        (["--rsdx9-viewport"], b"--rsdx9-viewport requires"),
        (["--rsdx9-zcopy"], b"--rsdx9-zcopy requires"),
        (["--rsdx9-zcopy1"], b"--rsdx9-zcopy1 requires"),
        (["--rsdx9-zcopy32"], b"--rsdx9-zcopy32 requires"),
        (["--rsdx9-nod32"], b"--rsdx9-nod32 requires"),
        (["--rsdx9-zcopy24f"], b"--rsdx9-zcopy24f requires"),
        (["--rsdx9-noaa24f"], b"--rsdx9-noaa24f requires"),
        (["--rsdx9-zcopy9"], b"--rsdx9-zcopy9 requires"),
        (["--rsdx9-texcopy"], b"--rsdx9-texcopy requires"),
        (["--rsdx9-timestamp"], b"--rsdx9-timestamp requires"),
        (["--rsdx9-pairaa"], b"--rsdx9-pairaa requires"),
        (["--rsdx9-pairaa", "--rsdx9-pair565"], b"without other Direct3D 9 scenes"),
        (["--rsdx9-pair565"], b"--rsdx9-pair565 requires"),
        (["--rsdx9-pair565", "--rsdx9-shadow"], b"without other Direct3D 9 scenes"),
        (["--rsdx9-square"], b"--rsdx9-square requires"),
        (["--rsdx9-rtmip"], b"--rsdx9-rtmip requires"),
        (["--rsdx9-bumpmip"], b"--rsdx9-bumpmip requires"),
        (["--rsdx9-sprite"], b"--rsdx9-sprite requires"),
        (["--rsdx9-wrap"], b"--rsdx9-wrap requires"),
        (["--rsdx9-wrapfallback"], b"--rsdx9-wrapfallback requires"),
        (["--rsdx9-wrap3"], b"--rsdx9-wrap3 requires"),
        (["--rsdx9-wrap3fallback"], b"--rsdx9-wrap3fallback requires"),
        (["--rsdx9-fixed8"], b"--rsdx9-fixed8 requires"),
        (["--rsdx9-fixed6"], b"--rsdx9-fixed6 requires"),
        (["--rsdx9-fixeduv"], b"--rsdx9-fixeduv requires"),
        (["--rsdx9-volaniso"], b"--rsdx9-volaniso requires"),
        (["--rsdx9-volfallback"], b"--rsdx9-volfallback requires"),
        (["--rsdx9-cubeaniso"], b"--rsdx9-cubeaniso requires"),
        (["--rsdx9-noautoch"], b"--rsdx9-noautoch requires"),
        (["--rsdx9-noautowide"], b"--rsdx9-noautowide requires"),
        (["--rsdx9-noautosign"], b"--rsdx9-noautosign requires"),
        (["--rsdx9-noautofp"], b"--rsdx9-noautofp requires"),
        (["--rsdx9-autoch"], b"--rsdx9-autoch requires"),
        (["--rsdx9-autowide"], b"--rsdx9-autowide requires"),
        (["--rsdx9-autosign"], b"--rsdx9-autosign requires"),
        (["--rsdx9-autofp"], b"--rsdx9-autofp requires"),
        (["--rsdx9-auto16"], b"--rsdx9-auto16 requires"),
        (["--rsdx9-cubenpot"], b"--rsdx9-cubenpot requires"),
        (["--rsdx9-volnpot"], b"--rsdx9-volnpot requires"),
        (["--rsdx9-srgbtex"], b"--rsdx9-srgbtex requires"),
        (["--rsdx9-rgbpair"], b"--rsdx9-rgbpair requires"),
        (["--rsdx9-yuvtex"], b"--rsdx9-yuvtex requires"),
        (["--rsdx9-p8"], b"--rsdx9-p8 requires"),
        (["--rsdx9-cx"], b"--rsdx9-cx requires"),
        (["--rsdx9-snorm"], b"--rsdx9-snorm requires"),
        (["--rsdx9-fptex"], b"--rsdx9-fptex requires"),
        (["--rsdx9-fprt"], b"--rsdx9-fprt requires"),
        (["--rsdx9-fpmrt"], b"--rsdx9-fpmrt requires"),
        (["--rsdx9-lockz"], b"--rsdx9-lockz requires"),
        (["--rsdx9-d24fs8"], b"--rsdx9-d24fs8 requires"),
        (["--rsdx9-nod24fs8"], b"--rsdx9-nod24fs8 requires"),
        (["--rsdx9-d32f"], b"--rsdx9-d32f requires"),
        (["--rsdx9-nod32f"], b"--rsdx9-nod32f requires"),
        (["--rsdx9-d24x4s4"], b"--rsdx9-d24x4s4 requires"),
        (["--rsdx9-d15s1"], b"--rsdx9-d15s1 requires"),
        (["--rsdx9-nod15s1"], b"--rsdx9-nod15s1 requires"),
        (["--rsdx9-aas1"], b"--rsdx9-aas1 requires"),
        (["--rsdx9-d24x8"], b"--rsdx9-d24x8 requires"),
        (["--rsdx9-palette"], b"--rsdx9-palette requires"),
        (["--rsdx9-texblend"], b"--rsdx9-texblend requires"),
        (["--rsdx9-texargs"], b"--rsdx9-texargs requires"),
        (["--rsdx9-premod"], b"--rsdx9-premod requires"),
        (["--rsdx9-tween"], b"--rsdx9-tween requires"),
        (["--rsdx9-polygon"], b"--rsdx9-polygon requires"),
        (["--rsdx9-lineaa"], b"--rsdx9-lineaa requires"),
        (["--rsdx9-lines"], b"--rsdx9-lines requires"),
        (["--rsdx9-fog"], b"--rsdx9-fog requires"),
        (["--rsdx9-aa"], b"--rsdx9-aa requires"),
        (["--rsdx9-aatex"], b"--rsdx9-aatex requires"),
        (["--rsdx8-aatex"], b"require --rsdx8-fd"),
        (["--rsdx9-chain"], b"--rsdx9-chain requires"),
        (["--rsdx9-modes"], b"--rsdx9-modes requires"),
        (["--glide-modes"], b"--glide-modes requires"),
        (["--glide-restore"], b"--glide-restore requires"),
        (["--glide-read"], b"--glide-read requires"),
        (["--glide-smooth"], b"--glide-smooth requires"),
        (["--rsdx9-resolve"], b"--rsdx9-resolve requires"),
        (["--rsdx9-aawin"], b"--rsdx9-aawin requires"),
        (["--glide-depth"], b"--glide-depth requires"),
        (["--glide-gamma"], b"--glide-gamma requires"),
        (["--glide-lod"], b"--glide-lod requires"),
        (["--glide-detail"], b"--glide-detail requires"),
        (["--glide-fog"], b"--glide-fog requires"),
        (["--glide-aa"], b"--glide-aa requires"),
        (["--glide-dither"], b"--glide-dither requires"),
        (["--glide-mp"], b"--glide-mp requires"),
        (["--glide-alpha"], b"--glide-alpha requires"),
        (["--glide-multibase"], b"--glide-multibase requires"),
        (["--glide-ncc"], b"--glide-ncc requires"),
        (["--glide-3df"], b"--glide-3df requires"),
        (["--glide-palette"], b"--glide-palette requires"),
        (["--glide-pointcast"], b"--glide-pointcast requires"),
        (["--glide-fxt1"], b"--glide-fxt1 requires"),
        (["--glide-dxt"], b"--glide-dxt requires"),
        (["--glide-video"], b"--glide-video requires"),
        (["--glide-argb1555"], b"--glide-argb1555 requires"),
        (["--glide-blend16"], b"--glide-blend16 requires"),
        (["--glide-ss2"], b"--glide-ss2 requires"),
        (["--glide-ss2a1"], b"--glide-ss2a1 requires"),
        (["--glide-ss2a8"], b"--glide-ss2a8 requires"),
        (["--glide-ss4"], b"--glide-ss4 requires"),
        (["--glide-ss4a1"], b"--glide-ss4a1 requires"),
        (["--glide-ss4a8"], b"--glide-ss4a8 requires"),
        (["--glide-ss8"], b"--glide-ss8 requires"),
        (["--glide-ss8a1"], b"--glide-ss8a1 requires"),
        (["--glide-ss8a8"], b"--glide-ss8a8 requires"),
        (["--glide-rgba"], b"--glide-rgba requires"),
        (["--glide-pixel"], b"--glide-pixel requires"),
        (["--glide-prefog"], b"--glide-prefog requires"),
        (["--glide-aux32"], b"--glide-aux32 requires"),
        (["--glide-pipe32"], b"--glide-pipe32 requires"),
        (["--glide-buffer"], b"--glide-buffer requires"),
        (["--glide-winbuf"], b"--glide-winbuf requires"),
        (["--glide-winpipe"], b"--glide-winpipe requires"),
        (["--glide-winpipe16"], b"--glide-winpipe16 requires"),
        (["--glide-buffer15"], b"--glide-buffer15 requires"),
        (["--glide-nobuffer"], b"--glide-nobuffer requires"),
        (["--glide-tall"], b"--glide-tall requires"),
        (["--glide-notall"], b"--glide-notall requires"),
        (["--glide-uma"], b"--glide-uma requires"),
        (["--glide-big"], b"--glide-big requires"),
        (["--glide-mesafx-window"], b"--glide-mesafx-window requires"),
        (["--glide-mesafx-window", "--glide-mesafx-rgba"], b"not allowed"),
        (["--glide-mesafx-rgba"], b"--glide-mesafx-rgba requires"),
        (["--glide-mesafx-rgba", "--glide-mesafx-combine"], b"not allowed"),
        (["--glide-mesafx-large"], b"--glide-mesafx-large requires"),
        (["--glide-mesafx-large", "--glide-mesafx-rgba"], b"not allowed"),
        (["--glide-mesafx-ycbcr"], b"--glide-mesafx-ycbcr requires"),
        (["--glide-mesafx-ycbcr", "--glide-mesafx-fxt1"], b"not allowed"),
        (["--glide-mesafx-fxt1"], b"--glide-mesafx-fxt1 requires"),
        (["--glide-mesafx-fxt1", "--glide-mesafx-s3tc"], b"not allowed"),
        (["--glide-mesafx-s3tc"], b"--glide-mesafx-s3tc requires"),
        (["--glide-mesafx-s3tc", "--glide-mesafx-combine"], b"not allowed"),
        (["--glide-mesafx-combine"], b"--glide-mesafx-combine requires"),
        (["--glide-mesafx-blend"], b"--glide-mesafx-blend requires"),
        (["--glide-mesafx-blend", "--glide-mesafx-fog"], b"not allowed"),
        (["--glide-mesafx-fog"], b"--glide-mesafx-fog requires"),
        (["--glide-mesafx-fog", "--glide-mesafx-rgba"], b"not allowed"),
        (["--glide-combine"], b"--glide-combine and --glide-nocombine require"),
        (["--glide-nocombine"], b"--glide-combine and --glide-nocombine require"),
        (["--glide-range"], b"--glide-range requires"),
        (["--glide-texchroma"], b"--glide-texchroma requires"),
        (["--glide-legacy"], b"--glide-legacy requires"),
        (["--glide-mirror"], b"--glide-mirror requires"),
    ]:
        bad = subprocess.run([*cmd, *extra], capture_output=True,
                             env={**os.environ, "LC_ALL": "C"})
        assert bad.returncode == 2 and key in bad.stderr, bad.stderr
    for extra, key in [
        (["--mouse", "12500:L+2"], b"--mouse requires"),
        (["--keys", "12500:return+4"], b"--keys requires"),
        (["--rsdx8-keep"], b"no Direct3D 8 scene"),
        (["--rsdx8-dynamic"], b"no Direct3D 8 scene"),
        (["--rsdx8-dxttail"], b"no Direct3D 8 scene"),
        (["--rsdx8-aa"], b"no Direct3D 8 scene"),
        (["--rsdx8-chain"], b"no Direct3D 8 scene"),
        (["--rsdx8-modes"], b"no Direct3D 8 scene"),
        (["--expect-size", "800x600"], b"--rsdx9-fd requires"),
        (["--rsdx9-timestamp", "--rsdx9-square"], b"without other Direct3D 9 scenes"),
        (["--rsdx9-timestamp", "--rsdx9-index32"], b"without other Direct3D 9 scenes"),
        (["--rsdx9-index32", "--rsdx9-index32up"], b"without other Direct3D 9 scenes"),
        (["--rsdx9-chanvs", "--rsdx9-normvs"], b"without other Direct3D 9 scenes"),
        (["--rsdx9-bumpvol", "--rsdx9-bumpcube"], b"without other Direct3D 9 scenes"),
        (["--rsdx9-bumpcube", "--rsdx9-bumpvs"], b"without other Direct3D 9 scenes"),
        (["--rsdx9-bumpvs", "--rsdx9-chanvs"], b"without other Direct3D 9 scenes"),
        (["--rsdx9-mrtgamma", "--rsdx9-fpmrt"], b"without other Direct3D 9 scenes"),
        (["--rsdx9-unormrt", "--rsdx9-normvs"], b"without other Direct3D 9 scenes"),
        (["--rsdx9-unormrt", "--rsdx9-unorm"], b"without other Direct3D 9 scenes"),
        (["--rsdx9-index32", "--rsdx9-xrgb"], b"without other Direct3D 9 scenes"),
        (["--rsdx9-square", "--rsdx9-rtmip"], b"without other Direct3D 9 scenes"),
        (["--rsdx9-raster", "--rsdx9-scanout"], b"--rsdx9-raster requires"),
        (["--rsdx9-lockz", "--rsdx9-raster"], b"--rsdx9-lockz requires"),
        (["--rsdx9-polygon", "--rsdx9-lines"], b"--rsdx9-polygon requires"),
        (["--rsdx9-lineaa", "--rsdx9-polygon"], b"--rsdx9-lineaa requires"),
        (["--rsdx9-lines", "--rsdx9-fog"], b"--rsdx9-lines requires"),
        (["--rsdx9-fog", "--rsdx9-lockz"], b"--rsdx9-fog requires"),
        (["--rsdx9-d24x4s4", "--rsdx9-twoside"], b"--rsdx9-d24x4s4 requires"),
        (["--rsdx9-d24x4s4", "--rsdx9-d24x8"], b"--rsdx9-d24x8 requires"),
        (["--rsdx9-d24x4s4", "--rsdx9-d15s1"], b"--rsdx9-d15s1 requires"),
        (["--rsdx9-d15s1", "--rsdx9-nod15s1"], b"--rsdx9-nod15s1 requires"),
        (["--rsdx9-d15s1", "--rsdx9-twoside"], b"--rsdx9-d15s1 requires"),
        (["--rsdx9-d32f", "--rsdx9-lockz"], b"--rsdx9-d32f requires"),
        (["--rsdx9-d32f", "--rsdx9-nod32f"], b"--rsdx9-nod32f requires"),
        (["--rsdx9-d24fs8", "--rsdx9-nod24fs8"], b"--rsdx9-nod24fs8 requires"),
        (["--rsdx9-d24fs8", "--rsdx9-d24x8"], b"--rsdx9-d24x8 requires"),
        (["--rsdx9-d24x8", "--rsdx9-lockz"], b"--rsdx9-d24x8 requires"),
        (["--rsdx9-palette", "--rsdx9-d24x8"], b"--rsdx9-palette requires"),
        (["--rsdx9-fog", "--rsdx9-vs2x"], b"--rsdx9-fog requires"),
        (["--rsdx9-lockz", "--rsdx9-ddi9"], b"--rsdx9-lockz requires"),
        (["--rsdx9-unorm", "--rsdx9-channels"], b"--rsdx9-unorm requires"),
        (["--rsdx9-srgbtex", "--rsdx9-rgbpair"], b"--rsdx9-srgbtex requires"),
        (["--rsdx9-rgbpair", "--rsdx9-yuvtex"], b"--rsdx9-rgbpair requires"),
        (["--rsdx9-yuvtex", "--rsdx9-yuv"], b"--rsdx9-yuvtex requires"),
        (["--rsdx9-yuvtex", "--rsdx9-p8"], b"--rsdx9-yuvtex requires"),
        (["--rsdx9-yuv", "--rsdx9-p8"], b"--rsdx9-yuv requires"),
        (["--rsdx9-viewport", "--rsdx9-sprite"], b"--rsdx9-viewport requires"),
        (["--rsdx9-zcopy", "--rsdx9-lockz"], b"--rsdx9-zcopy requires"),
        (["--rsdx9-zcopy1", "--rsdx9-zcopy"], b"--rsdx9-zcopy1 requires"),
        (["--rsdx9-zcopy32", "--rsdx9-nod32"], b"--rsdx9-nod32 requires"),
        (["--rsdx9-zcopy24f", "--rsdx9-noaa24f"], b"--rsdx9-noaa24f requires"),
        (["--rsdx9-zcopy9", "--rsdx9-zcopy1"], b"--rsdx9-zcopy9 requires"),
        (["--rsdx9-texcopy", "--rsdx9-zcopy"], b"--rsdx9-texcopy requires"),
        (["--rsdx9-rtmip", "--rsdx9-texcopy"], b"--rsdx9-rtmip requires"),
        (["--rsdx9-bumpmip", "--rsdx9-sprite"], b"--rsdx9-bumpmip requires"),
        (["--rsdx9-sprite", "--rsdx9-psmip"], b"--rsdx9-sprite requires"),
        (["--rsdx9-wrap", "--rsdx9-wrapfallback"], b"--rsdx9-wrapfallback requires"),
        (["--rsdx9-wrap", "--rsdx9-wrap3"], b"--rsdx9-wrap3 requires"),
        (["--rsdx9-wrap3", "--rsdx9-wrap3fallback"], b"--rsdx9-wrap3fallback requires"),
        (["--rsdx9-wrap", "--rsdx9-fixed8"], b"--rsdx9-fixed8 requires"),
        (["--rsdx9-fixed8", "--rsdx9-fixed6"], b"--rsdx9-fixed6 requires"),
        (["--rsdx9-fixed8", "--rsdx9-fixeduv"], b"--rsdx9-fixeduv requires"),
        (["--rsdx9-volaniso", "--rsdx9-volfallback"], b"--rsdx9-volfallback requires"),
        (["--rsdx9-cubeaniso", "--rsdx9-cubenpot"], b"--rsdx9-cubeaniso requires"),
        (["--rsdx9-auto16", "--rsdx9-autoch"], b"--rsdx9-autoch requires"),
        (["--rsdx9-auto16", "--rsdx9-autowide"], b"--rsdx9-autowide requires"),
        (["--rsdx9-auto16", "--rsdx9-autosign"], b"--rsdx9-autosign requires"),
        (["--rsdx9-autofp", "--rsdx9-autosign"], b"--rsdx9-autosign requires"),
        (["--rsdx9-auto16", "--rsdx9-autofp"], b"--rsdx9-autofp requires"),
        (["--rsdx9-autowide", "--rsdx9-autosign"], b"--rsdx9-autosign requires"),
        (["--rsdx9-autowide", "--rsdx9-autofp"], b"--rsdx9-autofp requires"),
        (["--rsdx9-autoch", "--rsdx9-autowide"], b"--rsdx9-autowide requires"),
        (["--rsdx9-autoch", "--rsdx9-autosign"], b"--rsdx9-autosign requires"),
        (["--rsdx9-autoch", "--rsdx9-autofp"], b"--rsdx9-autofp requires"),
        (["--rsdx9-autoch", "--rsdx9-noautoch"], b"--rsdx9-noautoch requires"),
        (["--rsdx9-autowide", "--rsdx9-noautowide"], b"--rsdx9-noautowide requires"),
        (["--rsdx9-autosign", "--rsdx9-noautosign"], b"--rsdx9-noautosign requires"),
        (["--rsdx9-autofp", "--rsdx9-noautofp"], b"--rsdx9-noautofp requires"),
        (["--rsdx9-autoch", "--rsdx9-autogen"], b"--rsdx9-autoch requires"),
        (["--rsdx9-autowide", "--rsdx9-autogen"], b"--rsdx9-autowide requires"),
        (["--rsdx9-autosign", "--rsdx9-autogen"], b"--rsdx9-autosign requires"),
        (["--rsdx9-autofp", "--rsdx9-autogen"], b"--rsdx9-autofp requires"),
        (["--rsdx9-auto16", "--rsdx9-autogen"], b"--rsdx9-auto16 requires"),
        (["--rsdx9-auto16", "--rsdx9-cubenpot"], b"--rsdx9-auto16 requires"),
        (["--rsdx9-cubenpot", "--rsdx9-volnpot"], b"--rsdx9-cubenpot requires"),
        (["--rsdx9-cubenpot", "--rsdx9-autogen"], b"--rsdx9-cubenpot requires"),
        (["--rsdx9-volnpot", "--rsdx9-volume"], b"--rsdx9-volnpot requires"),
        (["--rsdx9-volnpot", "--rsdx9-yuv"], b"--rsdx9-volnpot requires"),
        (["--rsdx9-yuv", "--rsdx9-surfaces"], b"--rsdx9-yuv requires"),
        (["--rsdx9-p8", "--rsdx9-palette"], b"--rsdx9-p8 requires"),
        (["--rsdx9-p8", "--rsdx9-cx"], b"--rsdx9-p8 requires"),
        (["--rsdx9-cx", "--rsdx9-snorm"], b"--rsdx9-cx requires"),
        (["--rsdx9-snorm", "--rsdx9-unorm"], b"--rsdx9-snorm requires"),
        (["--rsdx9-fptex", "--rsdx9-ps20"], b"--rsdx9-fptex requires"),
        (["--rsdx9-fptex", "--rsdx9-fprt"], b"--rsdx9-fprt requires"),
        (["--rsdx9-fprt", "--rsdx9-fpmrt"], b"--rsdx9-fpmrt requires"),
        (["--rsdx9-aa", "--rsdx9-lockz"], b"--rsdx9-aa requires"),
        (["--rsdx9-aa9", "--rsdx9-aa"], b"--rsdx9-aa9 requires"),
        (["--rsdx9-aa9", "--rsdx9-aas4"], b"--rsdx9-aas4 requires"),
        (["--rsdx9-aas4", "--rsdx9-aa"], b"--rsdx9-aas4 requires"),
        (["--rsdx9-aas4", "--rsdx9-d24x4s4"], b"--rsdx9-aas4 requires"),
        (["--rsdx9-aas1", "--rsdx9-d15s1"], b"--rsdx9-aas1 requires"),
        (["--rsdx9-aas1", "--rsdx9-aas4"], b"--rsdx9-aas1 requires"),
        (["--rsdx9-aas4", "--rsdx9-aax8"], b"--rsdx9-aas4 requires"),
        (["--rsdx9-aax8", "--rsdx9-aa"], b"--rsdx9-aax8 requires"),
        (["--rsdx9-aax8", "--rsdx9-resolve"], b"--rsdx9-resolve requires"),
        (["--rsdx9-aatex", "--rsdx9-aa"], b"--rsdx9-aatex requires"),
        (["--rsdx9-aatex", "--rsdx9-resolve"], b"--rsdx9-resolve requires"),
        (["--rsdx9-aa", "--rsdx9-ddi9"], b"--rsdx9-aa requires"),
        (["--rsdx9-aa", "--rsdx9-chain"], b"--rsdx9-chain requires"),
        (["--rsdx9-aa", "--rsdx9-modes"], b"--rsdx9-modes requires"),
        (["--rsdx9-chain", "--rsdx9-aawin"], b"--rsdx9-aawin requires"),
        (["--rsdx9-resolve", "--rsdx9-lockz"], b"--rsdx9-resolve requires"),
        (["--rsdx9-resolve-alpha", "--rsdx9-aawin"], b"--rsdx9-resolve requires"),
        (["--rsdx9-aa", "--rsdx9-aawin"], b"--rsdx9-aawin requires"),
        (["--rsdx9-aawin", "--flips"], b"Windowed AA uses blits"),
        (["--rsdx9-taps"], b"Taps uses windowed blits"),
        (["--rsdx9-taps", "--rsdx9-relief"], b"without other Direct3D 9 scenes"),
        (["--rsdx9-tide"], b"Tide uses windowed blits"),
        (["--rsdx9-tide", "--rsdx9-normvs"], b"without other Direct3D 9 scenes"),
        (["--rsdx9-relief"], b"Relief uses windowed blits"),
        (["--rsdx9-tide", "--rsdx9-relief"], b"without other Direct3D 9 scenes"),
        (["--fast-until", "14000"], b"end fast forward"),
    ]:
        bad = subprocess.run([sys.executable, root / "Scripts/test-rs-app-win2000", *base_args,
                              "--rsdx9-fd", "13900", "--llvm-mingw", folder, *extra],
                             capture_output=True, env={**os.environ, "LC_ALL": "C"})
        assert bad.returncode == 2 and key in bad.stderr, bad.stderr
# One wrong pixel anywhere on a tile, the wrong control channel, and
# a stale phase marker must all fail, even with the other panels intact.
def check_taps():
    check = app["check_taps_frame"]
    rows = [bytearray((55,38,19)*1024) for _ in range(768)]
    def fill(x, y, w, h, bgr):
        for j in range(y, y+h):
            rows[j][x*3:(x+w)*3] = bytes(bgr)*w
    for x, y in ((232,185), (536,185), (232,409)):
        fill(x, y, 256, 192, (0,255,0))
    fill(536,409,256,192,(0,0,255))
    fill(728,389,64,8,(255,255,255))
    fill(240,381,8,8,(255,255,255))
    check(rows, 3, 1)
    for x, y in ((232,185), (791,376), (378,532), (791,600), (728,389), (240,388), (240,389), (240,397)):
        for component in range(3):
            i = x*3 + component
            rows[y][i] ^= 1
            try:
                check(rows, 3, 1)
            except SystemExit:
                pass
            else:
                raise AssertionError(f"Bad Taps pixel accepted at {x},{y}")
            rows[y][i] ^= 1
    for control in ((0,1), (3,0), (3,33), (3,65), (3,96)):
        try:
            check(rows, *control)
        except SystemExit:
            continue
        raise AssertionError("Stale Taps frame accepted")
    for phase in range(96):
        fill(232,381,256,24,(55,38,19))
        fill(232 + 8*(phase%32),381 + 8*(phase//32),8,8,(255,255,255))
        check(rows, 3, phase)


check_taps()

# Distinguish a successful reset from an old image still visible on screen.
sea = [(130, 50, 9)]*1800 + [(151, 209, 235)]*200
height = [(k%256,)*3 for k in range(2000)]
normal = [(255, i//256, i%256) for i in range(2000)]
wire = [(221, 230, 38)]*500 + [(20, 10, 10)]*1500
shifted = [(151, 70, 20)]*2000
views = [sea, height, normal, wire, sea, shifted, sea, sea, sea, shifted, sea]
app["check_tide_views"](views)
for i, broken in enumerate(views):
    changed = views.copy()
    changed[i] = shifted if broken == sea else sea
    try:
        app["check_tide_views"](changed)
    except SystemExit:
        pass
    else:
        raise AssertionError(f"bad Tide frame {i} accepted")
# The lit image becomes brighter only on the occluded edges. Ensure
# that a missing pass, a stale phase or an inverted shadow is rejected.
def medal(v):
    return [(170, 136, 42+v)]*1200 + [(27, 135, 160+v)]*800


shadow = medal(0)
open_lit = [(200, 166, 72)]*80 + shadow[80:]
offset = medal(3)[:1000] + open_lit[1000:]
normal = medal(6)
step = medal(9)
views = [shadow, open_lit, offset, normal, shadow, step, shadow, shadow, shadow, step, shadow]
app["check_relief_views"](views)
for i, broken in enumerate(views):
    changed = views.copy()
    changed[i] = step if broken == shadow else shadow
    try:
        app["check_relief_views"](changed)
    except SystemExit:
        pass
    else:
        raise AssertionError(f"bad Relief frame {i} accepted")
for other in ([(10, 20, 0)]*80 + shadow[80:], medal(30), normal, []):
    try:
        app["check_relief_views"]([shadow, other, *views[2:]])
    except SystemExit:
        pass
    else:
        raise AssertionError("bad self-shadow accepted")
print("signed-app RS-GPU layouts and private timing exports OK")
