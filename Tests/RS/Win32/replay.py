#!/usr/bin/env python3
"""Exercise the Windows replay verifier without a guest disk or an installed OS.
Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
"""
import errno
from pathlib import Path
import re
import runpy
import struct
import sys
import tempfile
from unittest.mock import patch
import zipfile

ROOT = Path(__file__).resolve().parents[3]
driver = runpy.run_path(str(ROOT / "Scripts/benchmark-rs-win2000"))
check = driver["check_replay"]
halt_records = driver["halt_records"]
order = driver["balanced_order"]
assert order(1) == [False, True, True, False]
assert order(3) == order(1) + [True, False, False, True] + order(1)


def storage_inputs():
    probe = driver["data_probe"]
    assert probe("E:") == b"@echo off\r\nsetlocal\r\nset TMP=E:\\\r\nset TEMP=E:\\\r\nA:\\RSDESK.EXE\r\n"
    for drive in ("A:", "C:", "E", "E:\\", "E:\r\n", "D:&pause", "E: "):
        try:
            probe(drive)
        except ValueError:
            continue
        raise SystemExit("Accepted an invalid drive")
    with tempfile.TemporaryDirectory() as folder:
        system = Path(folder, "system.hdi")
        system.touch()
        path = Path(folder, "data.hdi")
        validate = driver["data_image"]
        def bad(image):
            try:
                validate(image, system)
            except ValueError:
                return
            raise SystemExit("Accepted an invalid data image")
        bad(system)
        path.write_bytes(b"x")
        bad(path)
        with path.open("wb") as f:
            f.write(struct.pack("<8I", 0, 0, 4096, 1048576, 512, 32, 8, 8))
            f.truncate(4096 + 1048576)
        assert validate(path, system) == path.resolve()
        duplicate = driver["SETUP"]["duplicate_hdi"]
        copy = Path(folder, "複製 1.hdi")
        path.chmod(0o400)
        # Strict mode stops before a full copy, including when the
        # source and the temporary directory are on different volumes.
        def cross_device(*_):
            raise OSError(errno.EXDEV, "simulated cross-device clone")
        strict = Path(folder, "厳密な複製.hdi")
        with patch.dict(duplicate.__globals__, {"clone_hdi": cross_device}):
            try:
                duplicate(path, strict, clone_only=True)
            except OSError as exc:
                assert exc.errno == errno.EXDEV
            else:
                raise SystemExit("Fell back to a full disk copy")
        assert not strict.exists()
        if sys.platform == "darwin":
            try:
                duplicate(path, strict, clone_only=True)
            except OSError as exc:
                if exc.errno != errno.ENOTSUP:
                    raise
            else:
                assert strict.stat().st_mode & 0o777 == 0o600 and not strict.samefile(path)
                assert strict.read_bytes() == path.read_bytes()
                with strict.open("r+b") as f:
                    f.write(b"copy")
                assert path.read_bytes()[:4] == bytes(4)
                assert path.stat().st_mode & 0o777 == 0o400
                try:
                    duplicate(path, strict, clone_only=True)
                except FileExistsError:
                    assert strict.read_bytes()[:4] == b"copy"
                else:
                    raise SystemExit("Overwrote a disk clone")
        duplicate(path, copy)
        assert copy.stat().st_mode & 0o777 == 0o600 and not path.samefile(copy)
        assert copy.read_bytes() == path.read_bytes()
        with copy.open("r+b") as f:
            f.write(b"test")
        assert path.read_bytes()[:4] == bytes(4) and path.stat().st_mode & 0o777 == 0o400
        for existing in (copy, path, system):
            try:
                duplicate(path, existing)
            except FileExistsError:
                continue
            raise SystemExit("Overwrote an existing HDI")
        assert copy.read_bytes()[:4] == b"test"
        path.chmod(0o600)
        with path.open("r+b") as f:
            f.seek(24)
            f.write(struct.pack("<2I", 16, 4))
        bad(path)
        with path.open("r+b") as f:
            f.seek(24)
            f.write(struct.pack("<2I", 8, 8))
            f.truncate(4096 + 1048575)
        bad(path)


def kit_inputs():
    win = driver["WIN"]
    media = win["MEDIA"]
    read, write = media["read_disk"], media["floppy"]
    files = {"W2K": {"INSTALL.BAT": b"local", "NPMOUSE.SYS": bytes(range(256)) * 7},
             "README.TXT": b"test"}
    disk = write(files)
    assert len(disk) == 1232 * 1024 and disk[1024:3072] == disk[3072:5120]
    assert read(disk) == files
    kit = media["setup_disk"]({"CHECK.BAT": b"test"}, {"NPMOUSE.HDM": disk})
    tree = read(kit)
    assert tree["NPMOUSE"] == files and b"W2K\\INSTALL.BAT" in tree["MOUSE.BAT"]
    guide = tree["START.TXT"].decode("cp932")
    assert "MOUSE.BAT" in guide and "NPDISP" not in guide

    # Exercise the guest-side staging layout with inert files. No Microsoft
    # files and no execution of third-party code are required for this test.
    class Archive:
        def read(self, key):
            return key.encode("ascii")

    audio = {name + ".HDM": media["audio_tools"](name, Archive())
             for name in ("SB16WDM", "MPUWDM")}
    combined = read(media["setup_disk"]({}, audio))
    for folder, system, destination in (("SB16WDM", "ctlsb16", "RSSB16"), ("MPUWDM", "msmpu401", "RSMPU")):
        files = combined[folder]
        assert files == read(audio[folder + ".HDM"])
        assert all(not k.endswith(".SYS") for k in files)
        batch = files["PREP.BAT"].decode("ascii").splitlines()
        assert f"if exist C:\\{destination} goto exists" in batch
        for name in (system, "portcls"):
            assert f'expand "%cab%" -F:{name}.sys .' in batch
        for alias, data in files.items():
            if alias != "PREP.BAT":
                original = data.decode("ascii").split("/")[1]
                assert f'copy "%~dp0{alias}" {original} >nul' in batch
        assert all(not line.lower().startswith(("patch", "call", "start", "del", "ren")) for line in batch)
    assert "MOUSE.BAT" not in combined
    assert b"SB16WDM\\PREP.BAT" in combined["SB16.BAT"]
    assert b"MPUWDM\\PREP.BAT" in combined["MPU.BAT"]
    assert "MPU.BAT" not in tree and "SB16.BAT" not in tree

    def invalid(fn, *args):
        try:
            fn(*args)
        except ValueError:
            return
        raise SystemExit("Accepted bad PC-98 driver media")
    invalid(write, {"BAD/FILE": b"bad"})
    invalid(write, {"BIG.BIN": bytes(1222 * 1024)})
    invalid(write, {"DIR": {f"F{i}": b"x" for i in range(31)}})
    invalid(read, disk[:-1])
    damaged = bytearray(disk)
    damaged[1024] ^= 1
    invalid(read, damaged)
    # Make cluster 2 point back to itself, in both copies of the FAT.
    for offset in (1024, 3072):
        struct.pack_into("<H", disk, offset + 3, 2)
    invalid(read, disk)
    with tempfile.TemporaryDirectory() as d:
        path = Path(d) / "fake.zip"
        with zipfile.ZipFile(path, "w") as z:
            z.writestr("npmouse/npmouse.hdm", write(files))
        invalid(win["driver_disk"], path)
        for size in (29175, 32623):
            with zipfile.ZipFile(path, "w") as z:
                z.writestr("MPUPC98II_W2K/patch.bat", b"fake")
            with path.open("ab") as f:
                f.truncate(size)
            invalid(win["driver_disk"], path)


def main():
    kit_inputs()
    storage_inputs()
    # The first RTM launch grouped 122 or 130 slots into batches. The
    # same CPU must reproduce the split, even when both totals agree.
    current = """Booted 18700 frames, fitted=2 APIC=1 online=3 starts=1 JIT=1
Windows 2000 build 2195 SP0
SMP x87 OK processors=2 active=3 assigned=3 APIC=3 groups=512 clocks32=158185534 ap_slices=354902 ap_batched=122 ipis=437 host_ns=1 process_ns=3
OK 52539821 processors=2 active=3 process=3 threads=0,1 groups=512 clocks32=180116556 ap_slices=2307285 ap_batched=292 ipis=591 host_ns=2 process_ns=4
Context OK processors=2 threads=2 returns=8 masks=3,3 x87=1 SSE=1"""
    previous = current.replace("354902", "354894").replace("batched=122", "batched=130")
    common, new, old = [], [], []
    check(current, 1, common, new)
    serial = current.replace("354902 ap_batched=122", "355024 ap_batched=0")
    serial = serial.replace("2307285 ap_batched=292", "2307577 ap_batched=0")
    check(serial, 1, common, [])
    check(previous, 1, common, old)
    check(previous.replace("host_ns=1", "host_ns=31"), 1, common, old)
    check(current.replace("host_ns=2", "host_ns=90"), 1, common, new)
    # Process time can exceed elapsed time when workers run in parallel.
    check(current.replace("process_ns=4", "process_ns=1"), 1, common, new)

    def reject(text, field, same=None):
        try:
            check(text, 1, common, same)
        except SystemExit:
            return
        raise SystemExit(f"Accepted a replay with changed {field}")

    reject(previous, "dispatch counts within one build", new)
    for field in ("ap_slices", "ap_batched", "clocks32", "ipis", "threads", "APIC",
                  "assigned", "masks", "SSE", "returns", "groups"):
        changed = re.sub(field + r"=(\d+)", lambda m: f"{field}={int(m[1]) + 1}", current, count=1)
        reject(changed, field)
    reject(current.replace("host_ns=1", "host_ns=0"), "missing host time")
    reject(current.replace(" process_ns=3", ""), "missing process time")
    reject(current.replace("process_ns=4", "process_ns=0"), "zero process time")
    reject(current.replace("process_ns=4", "process_ns=-1"), "negative process time")
    reject(current.replace(" ap_batched=122", ""), "missing batch count")
    reject(current.split("Context OK")[0], "missing context")
    if halt_records(current, 1, 0, 2):
        raise SystemExit("HLT probe enabled by default")
    sample = "HLT idle frames=2700 counts=0,23\nHLT RSSMP counts=2,3\nHLT RSX87 counts=15,1"
    halts = halt_records(sample, 1, 2700, 2)
    fir = ("\nFIR OK processors=2 active=3 assigned=3 APIC=3 samples=2097152 guest_ms=422 "
           "clocks32=33110000 ap_slices=52256 ap_batched=8 ipis=192 host_ns=1 process_ns=2")
    pcm_halts = halt_records(sample + "\nHLT RSPCM counts=1,2", 1, 2700, 2, pcm=True)
    pcm = []
    check(current + fir, 1, pcm, pcm=True, halts=pcm_halts)
    remap = fir.replace("52256 ap_batched=8", "52264 ap_batched=0")
    check(previous + remap, 1, pcm, pcm=True, halts=pcm_halts)
    for bad in ("", fir + fir, fir.replace("422", "423"), fir.replace("APIC=3", "APIC=1"),
                fir.replace("2097152", "2097151"), fir.replace("52256", "52257")):
        try:
            check(current + bad, 1, pcm, pcm=True, halts=pcm_halts)
        except SystemExit:
            continue
        raise SystemExit("Accepted missing or different PCM work")
    reject(current + fir, "unrequested PCM probe")
    loops, lines = [], ""
    for name, sig in driver["LOOPS"].items():
        lines += (f"\n{name} OK {sig} processors=2 active=3 groups=512 clocks32=1000000 "
                  "ap_slices=512 ap_batched=8 ipis=3 host_ns=20000 process_ns=19000")
    loop_halts = halt_records(sample + "".join(f"\nHLT {name} counts=0,0" for name in driver["LOOPS"]),
                              1, 2700, 2, loops=True)
    check(current + lines, 1, loops, loops=True, halts=loop_halts)
    check(previous + lines.replace("512 ap_batched=8", "520 ap_batched=0"), 1,
          loops, loops=True, halts=loop_halts)
    for bad in ("", lines + lines, lines.replace("a88e1fe1", "a88e1fe0"), lines.replace("ipis=3", "ipis=2"),
                lines.replace("groups=512", "groups=128"), lines.replace("RSJUMP", "RSRAM")):
        try:
            check(current + bad, 1, loops, loops=True, halts=loop_halts)
        except SystemExit:
            continue
        raise SystemExit("Accepted missing or different integer loop results")
    reject(current + lines, "unrequested integer probes")
    idle = []
    check(current, 1, idle, halts=halts)
    check(previous, 1, idle, halts=halts)
    try:
        check(previous, 1, idle, halts=halt_records(sample.replace("15,1", "15,2"), 1, 2700, 2))
    except SystemExit:
        pass
    else:
        raise SystemExit("Accepted a different per-CPU HLT count")
    for text in (sample.replace("0,23", "0"), sample.replace("0,23", "0,-1"),
                 sample.replace("2700", "2699"), sample.replace("RSSMP", "RSX87"),
                 sample.split("HLT RSX87")[0], sample + "\nHLT RSX87 counts=15,1"):
        try:
            halt_records(text, 1, 2700, 2)
        except SystemExit:
            continue
        raise SystemExit("Accepted malformed HLT counts")
    sample = """RSINFO OK processors=2 active=3 display=1024x768x32 pcm=1 midi=2 peak=1275
GDI OK units=256 clocks32=70563109 host_ns=168902000 process_ns=168665000
Write OK units=64 clocks32=59859805 host_ns=154030583 process_ns=153730000
Read OK units=64 clocks32=65363605 host_ns=159523792 process_ns=159162000"""
    timing = driver["desktop_times"](sample, 1, "npdisp", "86")
    if timing["GDI"] != [(168902000, 168665000)]:
        raise SystemExit("Incorrect desktop timing")
    pixels = "\nRSGDI OK depth=32 stages=9 pixels=305019"
    text = "\nRSTEXT OK lines=512 depth=32 pixels=237237 checksum=0123cdef clocks32=1 host_ns=21 process_ns=18"
    if driver["desktop_times"](sample+text, 1, "npdisp", "86", text=True) != {**timing, "RSTEXT": [(21, 18)]}:
        raise SystemExit("Missing text comparison or interval")
    for invalid in ("", text*2, text.replace("237237", "203346"), text.replace("depth=32", "depth=16"),
                    text.replace("0123cdef", "012"), text.replace("lines=512", "lines=510")):
        try:
            driver["desktop_times"](sample+invalid, 1, "npdisp", "86", text=True)
        except SystemExit:
            continue
        raise SystemExit("Accepted a missing, duplicate or malformed text comparison")
    effects = "\nRSFX OK calls=128 depth=32 pixels=271128 checksum=0a0207c8 clocks32=2 host_ns=51 process_ns=45"
    scale = "\nRSSCALE OK calls=128 depth=32 pixels=271128 checksum=cb9ac722 clocks32=3 host_ns=32 process_ns=29"
    copies = "\nRSCOPY OK calls=128 depth=32 pixels=271128 checksum=1234a678 clocks32=9 host_ns=10 process_ns=8"
    marks = {}
    all_gdi = driver["desktop_times"](sample + text + effects + scale + copies, 1, "npdisp", "86", text=True,
                                      effects=True, scale=True, regions=True, signatures=marks)
    if all_gdi != {**timing, "RSTEXT": [(21, 18)], "RSFX": [(51, 45)], "RSSCALE": [(32, 29)],
                   "RSCOPY": [(10, 8)]}:
        raise SystemExit("Text, effect, scaling and copy intervals were mixed")
    for invalid in ("", scale, copies*2, copies.replace("1234a678", "1234a679"),
                    copies.replace("271128", "237237"), copies.replace("32 pixels", "16 pixels")):
        try:
            driver["desktop_times"](sample + invalid, 1, "npdisp", "86", regions=True, signatures=marks)
        except SystemExit:
            continue
        raise SystemExit("Accepted a missing, duplicate, changed or malformed region result")
    for invalid in ("", effects, scale*2, scale.replace("cb9ac722", "cb9ac723"),
                    scale.replace("271128", "237237"), scale.replace("32 pixels", "16 pixels")):
        try:
            driver["desktop_times"](sample + invalid, 1, "npdisp", "86", scale=True, signatures=marks)
        except SystemExit:
            continue
        raise SystemExit("Accepted a missing, duplicate, changed or malformed scaling result")
    try:
        driver["desktop_times"](sample + effects.replace("0a0207c8", "0a0207c9"), 1, "npdisp", "86",
                                effects=True, signatures=marks)
    except SystemExit as error:
        if "between boots" not in str(error):
            raise
    else:
        raise SystemExit("Accepted a changed screen after a cold boot")
    for invalid in ("", text, effects*2, effects.replace("128 depth", "127 depth"),
                    effects.replace("271128", "237237"), effects.replace("32 pixels", "16 pixels")):
        try:
            driver["desktop_times"](sample + invalid, 1, "npdisp", "86", effects=True)
        except SystemExit:
            continue
        raise SystemExit("Accepted a missing, duplicate or malformed effect comparison")
    if driver["desktop_times"](sample + pixels, 1, "npdisp", "86", pixels=True) != timing:
        raise SystemExit("The pixel check changed the timed intervals")
    for message in ("", pixels * 2, pixels.replace("32", "16"), pixels.replace("stages=9", "stages=8"),
                    pixels.replace("305019", "305018"), pixels.replace("OK", "FAIL")):
        try:
            driver["desktop_times"](sample + message, 1, "npdisp", "86", pixels=True)
        except SystemExit:
            continue
        raise SystemExit("Accepted an invalid pixel comparison")
    for field, bad in (("x32", "x16"), ("peak=1275", "peak=0"), ("pcm=1", "pcm=0"),
                       ("units=256", "units=255"), ("Read OK", "Read FAIL"),
                       ("host_ns=168902000", "host_ns=0")):
        try:
            driver["desktop_times"](sample.replace(field, bad), 1, "npdisp", "86")
        except SystemExit:
            continue
        raise SystemExit(f"Accepted an invalid desktop record {bad}")
    print("Windows replay: dispatches, HLT, CPU assignments, integer loops, GDI, sound and disk timings OK")


if __name__ == "__main__":
    main()
