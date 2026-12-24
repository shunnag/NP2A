"""Check signed-app timing exports without a guest installation."""
# Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
import os
from pathlib import Path
import re
import runpy
from stat import S_IMODE
import subprocess
import sys
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[4]
app = runpy.run_path(str(root / "Scripts/test-rs-app-win2000"))
save = app["save_timing"]
# Catch schema drift before spending a full guest run. No application
# log is exported unless each field is known to the report reader.
timing = (root / "Sources/NP2Core/rs/voodoo2/timing8.h").read_text()
record = timing.split('"RS-GPU frame=', 1)[1].split("++t->frame", 1)[0]
emitted = {"frame", *re.findall(r" ([a-z_]+)=%", record)}
fields = runpy.run_path(str(root / "Scripts/report-rs-gpu"))["FRAME_FIELDS"]
assert emitted == fields, emitted ^ fields
layout = app["dx8_layout"]
assert layout(0) == layout(2) == (1024, 768, 18)
assert layout(1) == (800, 600, 12)


def event(i):
    return (f"RS-GPU frame={i} ns={i*20_000_000} width=1024 height=768 bpp=32 flip=1 "
            f"ends={i} draws={i*12} metal={i*384} direct=0 refused=0 replays=0 "
            f"submit_ns={i*600} copy_ns={i*100} flush_ns={i*50} "
            f"core_frames={i} outside_ns={i*1000000}\n").encode()


with TemporaryDirectory() as folder:
    log = Path(folder) / "app"
    final = log.with_suffix(".png")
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
    for invalid in (images[:-1], images[::-1], [images[0], images[0], images[2]]):
        try:
            check(log.parent, invalid, 100, 100, None, [19, 7])
        except SystemExit:
            pass
        else:
            raise AssertionError(invalid)
    target = log.with_suffix(".log")
    frames = event(1) + event(2)
    timed = b"".join(event(i)[:-1] + f" guest_ns={16_000_000*i} between_guest_ns=0\n".encode()
                     for i in (1, 2))
    mode = b"RS-GPU mode_after=2 refused=0\n"
    for invalid in (b"", b"no presentation\n", event(2), event(1) + event(3),
                    timed.replace(b" between_guest_ns=0", b""),
                    timed.replace(b"guest_ns=32000000", b"guest_ns=1"),
                    timed.replace(b"between_guest_ns=0", b"between_guest_ns=1", 1),
                    frames + mode[:-1], frames + mode.replace(b"after=2", b"after=3"),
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
    with_board = log.with_suffix(".board.log")
    log.write_bytes(timed + mode)
    assert save(log, with_board) == 2
    assert with_board.read_bytes() == timed + mode and S_IMODE(with_board.stat().st_mode) == 0o600
    window_log = log.with_suffix(".window.log")
    visible = b"".join(event(i)[:-1] + f" thread_ns={i*8000000}\n".encode()
                       + f"RS-Metal queue={i} ns={i*10000000} window=1\n".encode()
                       + f"RS-Metal presented={i} ns={i*10000000+1000}\n".encode()
                       + f"RS-Metal complete={i} ns={i*10000000+10}\n".encode() for i in (1, 2))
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
    base_args = ["--disk", str(dummy), "--display", "rs-gpu", "--flips",
                 "--gpu-log", str(log.with_suffix(".screen.log"))]
    assert not app["options"](base_args).presentation_window
    assert app["options"]([*base_args, "--presentation-window"]).presentation_window
    delayed = app["options"]([*base_args, "--presentation-window", "--presentation-start", "75"])
    assert delayed.presentation_start == 75
    for extra, key in [
        (["--presentation-start", "1"], b"requires --presentation-window"),
        (["--presentation-window", "--presentation-start", "0"], b"a positive frame"),
        (["--presentation-window", "--presentation-start", "12000", "--frames", "12000"], b"a positive frame"),
        (["--presentation-window"], b"requires --flips and --gpu-log"),
        (["--presentation-window", "--flips"], b"requires --flips and --gpu-log"),
        ([], b"requires --display rs-gpu"),
        (["--mouse", "11499:L+2"], b"at least 1500 frames"),
        (["--mouse", "12500:L+2,11100:@0/0"], b"at least 1500 frames"),
        (["--mouse", "12500:L+2", "--voodoo2", "1"], b"integrated GPU"),
        (["--mouse", "12500:L+2", "--rsdx8-fd", "10000"], b"not allowed"),
    ]:
        bad = subprocess.run([*cmd, *extra], capture_output=True,
                             env={**os.environ, "LC_ALL": "C"})
        assert bad.returncode == 2 and key in bad.stderr, bad.stderr
print("signed-app RS-GPU layouts and private timing exports OK")
