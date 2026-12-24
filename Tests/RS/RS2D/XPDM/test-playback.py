"""Check signed-app timing exports without a guest installation."""
# Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
from pathlib import Path
import runpy
from stat import S_IMODE
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[4]
app = runpy.run_path(str(root / "Scripts/test-rs-app-win2000"))
save = app["save_timing"]
layout = app["dx8_layout"]
assert layout(0) == layout(2) == (1024, 768, 18)
assert layout(1) == (800, 600, 12)


def event(i):
    return (f"RS-GPU frame={i} ns={i*20_000_000} width=1024 height=768 bpp=32 flip=1 "
            f"ends={i} draws={i*12} metal={i*384} direct=0 refused=0 replays=0 "
            f"submit_ns={i*600} copy_ns={i*100} flush_ns={i*50}\n").encode()


with TemporaryDirectory() as folder:
    log = Path(folder) / "app"
    target = log.with_suffix(".log")
    frames = event(1) + event(2)
    mode = b"RS-GPU mode_after=2 refused=0\n"
    for invalid in (b"", b"no presentation\n", event(2), event(1) + event(3),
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
print("signed-app RS-GPU layouts and private timing exports OK")
