# NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
"""Host runner for self-contained diagnostic PC firmware."""
import os
import select
import struct
import subprocess
import tempfile
import time


def run_tcg(rom, nwords):
    # Keep process startup, board reset and the first (warm-up) group out
    # of the timing. Host pipe wakeup jitter remains, so use long runs.
    command = ["qemu-system-i386", "-no-user-config", "-nodefaults", "-machine", "pc",
               "-m", "32", "-accel", "tcg", "-cpu", "max", "-nic", "none", "-display", "none",
               "-serial", "none", "-monitor", "none", "-no-reboot", "-bios", rom, "-debugcon", "stdio",
               "-device", "isa-debug-exit,iobase=0xf4,iosize=4"]
    with tempfile.TemporaryFile() as error, subprocess.Popen(command, stdin=subprocess.DEVNULL,
            stdout=subprocess.PIPE, stderr=error, bufsize=0) as p:
        try:
            stamps = []
            for marker in (b"S", b"E"):
                if not select.select([p.stdout], [], [], 300)[0] or os.read(p.stdout.fileno(), 1) != marker:
                    error.seek(0)
                    raise SystemExit("QEMU missing timing marker " + repr(marker) + "\n" +
                                     error.read(2048).decode(errors="replace"))
                stamps.append(time.monotonic_ns())
            data, _ = p.communicate(timeout=10)
        finally:
            if p.poll() is None:
                p.kill()
                p.wait()
    if p.returncode != 85 or len(data) != 4 * nwords:
        raise SystemExit(f"QEMU check failed (status {p.returncode}, {len(data)} output bytes)")
    return stamps[1] - stamps[0], [f"{w:08x}" for w in struct.unpack(f"<{nwords}I", data)]
