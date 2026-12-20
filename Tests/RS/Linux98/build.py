"""Make a private Linux/98 bzImage and ROMFS with a period-correct i386 toolchain.
Copyright (c) 2026 shunnag. MIT licence (see LICENSE).

Only the build runs in QEMU. Do not install these tools on the host, run
their maintainer scripts, or unpack their filesystem over the host tree.
"""
import base64
import gzip
import io
from pathlib import Path
import re
import shutil
import struct
import subprocess
import tarfile

HERE = Path(__file__).resolve().parent


def require(condition, message):
    if not condition:
        raise SystemExit(message)


class Archive:
    """A minimal newc archive. No extracted package paths on the host."""

    def __init__(self):
        self.files = {}

    def add(self, path, payload=b"", mode=0o100644, dev=(0, 0)):
        path = str(Path(path))
        require(path != "." and not path.startswith("/") and ".." not in Path(path).parts, path)
        self.files[path] = payload, mode, dev

    def deb(self, data):
        def bsdtar(*args):
            return subprocess.check_output(["/usr/bin/bsdtar", *args], input=data)

        member = next(name for name in bsdtar("-tf", "-").decode().splitlines()
                      if name.startswith("data.tar"))
        with tarfile.open(fileobj=io.BytesIO(bsdtar("-xOf", "-", member))) as package:
            for item in package:
                name = str(Path(item.name))
                if not name.startswith(("usr/bin/", "usr/lib/", "usr/include/", "bin/",
                                        "sbin/", "lib/", "usr/sbin/")):
                    continue
                if name.startswith(("usr/lib/locale/", "usr/lib/gconv/")):
                    continue
                if item.issym():
                    self.add(name, item.linkname.encode(), 0o120777)
                elif item.isfile() or item.islnk():
                    self.add(name, package.extractfile(item).read(), 0o100000 | (item.mode & 0o777))

    def write(self, path):
        for key in {str(p) for k in self.files for p in Path(k).parents if str(p) != "."}:
            require(key not in self.files or self.files[key][1] == 0o40755, key)
            self.add(key, b"", 0o40755)
        self.add("TRAILER!!!", b"", 0)
        order = sorted(self.files, key=lambda x: (x == "TRAILER!!!", x.count("/"), x))
        with path.open("wb") as out:
            for index, key in enumerate(order):
                payload, mode, dev = self.files[key]
                name = key.encode() + b"\0"
                fields = [index+100, mode, 0, 0, 1, 997660800, len(payload), 0, 0, *dev, len(name), 0]
                out.write(b"070701" + b"".join(f"{x:08x}".encode() for x in fields) + name)
                out.write(b"\0" * (-out.tell() % 4))
                out.write(payload)
                out.write(b"\0" * (-out.tell() % 4))
            out.write(b"\0" * (-out.tell() % 512))


def pcm_header(effect="fir"):
    """Independent signed PCM oracles. For the 3-tap FIR, // matches SAR."""
    checks = []
    passes = 64
    for job in range(16):
        x = 0x9821 + job
        block = []
        for _ in range(2048):
            x = (1664525 * x + 1013904223) & 0xffffffff
            block.append((x >> 16) - 32768)
        for _ in range(passes):
            if effect == "median":
                src = [0, 0] + block
                block = [sorted(row)[1] for row in zip(src, src[1:], src[2:])]
            elif effect == "limiter":
                block = [min(32767, max(-32768, 2*a-b)) for a, b in zip(block, [0] + block)]
            else:
                src = [0, 0] + block
                block = [(a + 2*b + c) // 4 for a, b, c in zip(src, src[1:], src[2:])]
        checksum = 0x9801
        for sample in block:
            checksum = (checksum * 33 + (sample & 65535)) & 0xffffffff
        checks.append(f"0x{checksum:08x}u")
    return (f"#define PCM_PASSES {passes}\n#define PCM_{effect.upper()} 1\n"
            "static const unsigned expected_pcm[16] = {" + ",".join(checks) + "};\n").encode()


def build(files, work, *, keep_idle=False, pcm=None):
    qemu = shutil.which("qemu-system-i386")
    require(qemu, "Install QEMU with qemu-system-i386 or use an already built --disk.")
    archive = Archive()
    for name in sorted(files):
        if name.endswith(".deb"):
            archive.deb(files[name])
    for directory in ("tmp", "proc", "sys", "bb", "etc", "work", "run", "root"):
        archive.add(directory, b"", 0o40755)
    for path, to in (("bin/sh", "bash"), ("usr/bin/awk", "mawk"), ("usr/bin/cc", "gcc")):
        archive.add(path, to.encode(), 0o120777)
    archive.add("dev/console", b"", 0o20600, (5, 1))
    archive.add("dev/null", b"", 0o20666, (1, 3))
    archive.add("etc/passwd", b"root:x:0:0:root:/root:/bin/bash\n")
    archive.add("etc/group", b"root:x:0:\n")
    archive.add("init", b"""#!/bin/busybox sh
/bin/busybox mount -t proc proc /proc
/bin/busybox mount -t sysfs sys /sys
/bin/busybox mount -t devtmpfs dev /dev
/bin/busybox --install -s /bb
export PATH=/bin:/usr/bin:/usr/sbin:/bb
export USER=root LOGNAME=root HOME=/root LC_ALL=C SHELL=/bin/bash
cd /work
/bin/bash -e /work/build.sh
echo BUILD-STATUS-$?
/bb/reboot -f
""", 0o100755)
    for name in ("build.sh", "init.c", "base.config"):
        payload = (HERE / name).read_bytes()
        if name == "init.c" and pcm:
            archive.add("work/pcm.inc", (HERE / "pcm.inc").read_bytes())
            payload = pcm_header(pcm) + payload
        archive.add("work/" + name, payload)
    if keep_idle:
        archive.add("work/keep-idle", b"1\n")
    archive.add("work/linux-2.4.7.tar.bz2", files["linux-2.4.7.tar.bz2"])
    archive.add("work/pc98.diff", gzip.decompress(files["patch-2.4.7.gz"]))
    (work / "vmlinuz").write_bytes(files["vmlinuz"])
    archive.write(work / "build.cpio")
    cmd = [qemu, "-no-user-config", "-nodefaults", "-machine", "pc", "-cpu", "max",
           "-m", "700", "-smp", "4", "-accel", "tcg", "-nic", "none", "-display", "none",
           "-serial", "stdio", "-monitor", "none", "-no-reboot", "-kernel", "vmlinuz",
           "-initrd", "build.cpio", "-append", "console=ttyS0 loglevel=3 panic=-1 random.trust_cpu=on"]
    print("Building Linux/98 in a temporary i386 VM (no disks, no network)", flush=True)
    proc = subprocess.run(cmd, cwd=work, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                          stderr=subprocess.STDOUT, timeout=1800)
    log = proc.stdout.replace(b"\r", b"")
    outputs = {name: base64.b64decode(blob.replace(b"\n", b""), validate=True)
               for name, blob in re.findall(rb"^SEND (\w+)\n(.*?)^FINISH\n", log, re.S | re.M)}
    require(not proc.returncode and b"BUILD-STATUS-0\n" in log and
            set(outputs) == {b"config", b"initrd", b"bzImage"}, log[-2300:].decode(errors="replace"))
    for flag in ("PC9800", "M686", "SMP", "X86_IO_APIC", "X86_LOCAL_APIC", "GDC_CONSOLE",
                 "BLK_DEV_INITRD", "ROMFS_FS", "PROC_FS"):
        key = f"CONFIG_{flag}=y"
        require(key in outputs[b"config"].decode().splitlines(), f"Missing {key}")
    symbols = dict(re.findall(rb"^([a-z_]+) ([a-f0-9]{8})$", log, re.M))
    start, end, idle = (int(symbols[symbol], 16)
                        for symbol in (b"__init_begin", b"__init_end", b"init_idle"))
    require((start <= idle < end) != keep_idle, "Unexpected placement of init_idle")
    print(f"init_idle={idle:08x}, freed at startup=[{start:08x},{end:08x}), keep_idle={keep_idle}", flush=True)
    return outputs[b"bzImage"], outputs[b"initrd"]


def disk(kernel, initrd, assemble):
    # Retain Linux/98's boot sector, setup, decompressor and kernel code.
    # Its floppy loader pulls in whole 64 KiB chunks at 1 MiB. Extend
    # syssize so the last chunk includes the boot shim and compressed
    # initrd. Point the setup header at the shim. It will move initrd
    # above the decompressor's workspace and jump to the original entry.
    setup = (1 + kernel[0x1f1]) * 512
    start, = struct.unpack_from("<I", kernel, 0x214)
    require(kernel[0x202:0x206] == b"HdrS" and kernel[0x211] & 1 and start == 0x100000
            and setup % 1024 == 0 and initrd.startswith(b"-rom1fs-"), "Unexpected PC-98 bzImage or ROMFS")
    tail = (len(kernel)+15) & ~15
    entry, destination = start+tail-setup, 0x600000
    root = gzip.compress(initrd, mtime=0)
    flags = [f"-DIMAGE={entry+64}", f"-DDESTINATION={destination}", f"-DLENGTH={len(root)}",
             f"-DKERNEL={start}"]
    shim = assemble(HERE / "load.S", flags)
    image = bytearray(1232 * 1024)
    size = (tail + 64 + len(root) + 15 - setup) // 16
    require(size < 0xf000 and not any(shim[64:]), "Boot payload too large")
    image[:len(kernel)] = kernel
    image[tail:tail+64] = shim[:64]
    image[tail+64:tail+64+len(root)] = root
    struct.pack_into("<H", image, 0x1f4, size)
    struct.pack_into("<H", image, 0x1fc, 0x100)  # root=/dev/ram0
    struct.pack_into("<III", image, 0x214, entry, destination, len(root))
    return image
