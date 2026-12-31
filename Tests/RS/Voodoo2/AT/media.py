"""Prepare throwaway DOS media from local inputs. No automatic downloads.
Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
"""
from pathlib import Path
import re
import runpy
import struct
import subprocess
import zipfile

AT = Path(__file__).resolve().parent
DOS = runpy.run_path(str(AT.parents[3] / "Scripts/test-rs-dos"))
B = DOS["B"]


def check(file, expected):
    if B["disk_hash"](file) != expected:
        raise ValueError(f"Unexpected image or archive version: {file.name}")
    return file


def optical(tmp, source):
    if source.suffix.lower() != ".zip":
        return source
    iso = tmp / "disc.iso"
    with zipfile.ZipFile(source) as z:
        image = z.getinfo("R3Dv1_00_24.img")
        if image.file_size != 643208496:
            raise ValueError("Expected the Orchid Mode 1 CD")
        with z.open(image) as src, iso.open("xb") as out:
            for i in range(image.file_size // 2352):
                sector = src.read(2352)
                if sector[:12] != b"\0" + b"\xff" * 10 + b"\0" or sector[15] != 1:
                    raise ValueError(f"Expected Mode 1 in sector {i}")
                out.write(sector[16:2064])
    return iso


def data_disk(file):
    # A new non-system FAT16 volume. Cylinder zero contains the PC-98
    # partition table. The guest always boots from its own FreeDOS floppy.
    sectors = 8 * 17
    size = 1200 * sectors * 512
    header = struct.pack("<8I", 0, 0, 4096, size, 512, 17, 8, 1200)
    partition = struct.pack("<BBBBBBHBBHBBH16s", 0xa1, 0xa1, 0, 0, 0, 0, 1, 0, 0, 1,
                            16, 7, 1199, b"RS Glide data   ")
    start = 4096 + sectors * 512
    bpb = struct.pack("<3s8sHBHBHHBHHHIIBBBI11s8s", b"\xeb\xfe\x90", b"RS DOS  ", 512, 4, 2,
                      2, 512, 0, 0xf8, 160, 17, 8, sectors, sectors * 1199, 0x80, 0, 0x29, 1,
                      b"NO NAME    ", b"FAT16   ")
    with file.open("xb") as f:
        f.truncate(4096 + size)
        f.write(header)
        f.seek(4096 + 4)
        f.write(b"IPL1")
        # FreeDOS(98) probes byte 254, even with 512-byte sectors.
        f.seek(4096 + 254)
        f.write(b"\x55\xaa")
        f.seek(4096 + 510)
        f.write(b"\x55\xaa" + partition)
        f.seek(start)
        f.write(bpb)
        f.seek(start + 510)
        f.write(b"\x55\xaa")
        for fat in (2, 162):
            f.seek(start + fat * 512)
            f.write(b"\xf8\xff\xff\xff")


def english_install(iso):
    # Read the publisher's English copy list. Never run shell text or
    # external programs from the CD. Rebuild only validated DOS filenames.
    src = subprocess.check_output(["7zz", "x", "-so", iso, "FTLRCING/INSTALL.INI"])
    lines = src.decode("latin1").splitlines()
    start = lines.index("@Installing")
    commands = ["@echo off"]
    for line in lines[start + 1:]:
        if line == "[Standard;English]":
            continue
        if line.startswith("["):
            break
        if not line:
            continue
        if line.lower().split() in (["md", "replays"], ["md", "fatdata"]):
            commands.append(" ".join(line.lower().split()))
            continue
        parts = line.lower().split()
        if len(parts) not in (2, 3) or parts[0] != "copy" or not parts[1].startswith("%sourcepath%\\"):
            raise ValueError(f"Unexpected copy list: {line}")
        name = parts[1][13:]
        if not re.fullmatch(r"(fatdata\\)?[a-z0-9_.*]+", name) or ".." in name:
            raise ValueError("Unsupported CD path")
        dest = " FATDATA\\" if name.startswith("fatdata\\") else ""
        commands.append("copy /y R:\\FTLRCING\\" + name + dest + " >NUL")
    if len(commands) != 31:
        raise ValueError("Unexpected English installation")
    return batch(commands + ["echo File copy complete"])


def batch(lines):
    return ("\r\n".join(lines) + "\r\n").encode("ascii")


def boot_media(tmp, iso, freedos, patacd, shsucdx, settings):
    check(iso, "aa7b9cfff183d29661fd2b53d7abf081734685a7df5641576543f142e17d0d83")
    check(patacd, "151988902d7e5ea83288df9a2b28faf33b066305020d83fa05c1788c32334dbf")
    check(shsucdx, "28a3bb4c28a9b253b8374cb77e648adf54e49c3f50295690d27f4731956e49ff")
    base = check(freedos, B["SYSTEMS"]["freedos"]).read_bytes()
    values = settings.read_text(encoding="ascii").splitlines()
    if (not values or values[-1].upper() != "FATAL.EXE /FX480" or
            any(not re.fullmatch(r"SET (SST|FX_GLIDE)_[A-Z0-9_]+=(0x[0-9a-fA-F]+|[0-9]+)", v)
                for v in values[:-1])):
        raise ValueError("Expected the Orchid SST environment variables and /fx480 command only")
    with zipfile.ZipFile(patacd) as cd, zipfile.ZipFile(shsucdx) as ext:
        files = {b"PATACD  SYS": cd.read("patacd.sys"), b"SHSUCDX COM": ext.read("BIN/shsucdx.com"),
                 b"RSVBE   COM": B["assemble_text"](AT / "vbe.S"), b"FX      BAT": batch(values),
                 b"COPYDATABAT": english_install(iso)}
    config = batch(["DOS=HIGH,UMB", "FILES=44", "BUFFERS=12", "LASTDRIVE=Z", r"DEVICE=386\HIMEMX.EXE",
                    "DEVICE=PATACD.SYS /D:CD101"])
    prefix = ["@ECHO OFF", "SET TZ=JST-9", "SHSUCDX /D:CD101,R"]

    def write(target, lines):
        def setup(update, add):
            update(b"FDCONFIGSYS", lambda old: config)
            update(b"AUTOEXECBAT", lambda old: batch(prefix + lines) + b"\x1a")
            for name, payload in files.items():
                add(name, payload)
        path = tmp / target
        path.write_bytes(DOS["floppy"](base, setup))
        return path

    copy = write("copy.hdm", [r"if not exist C:\NUL goto end", "C:", "md FATAL", r"cd \FATAL",
                              r"call A:\COPYDATA.BAT", ":end"])
    boot = write("play.hdm", ["SET DOS16M=1", "RSVBE.COM", "C:", r"cd \FATAL", r"call A:\FX.BAT"])
    return copy, boot
