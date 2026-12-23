"""Build only the Glide 2 triangle producer in a disposable Win32 guest.
No vendor code enters the host, driver, repository or exported images.
Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
"""
import hashlib
import io
from pathlib import Path
import subprocess
import tarfile

REV = "a07014523a3a927996ef3393e921175fdeb16592"
SHA = "5c378508b409fd919e2a4e1e637706fb30ee83c475b69525af35902a5bbaa3e9"
LAB = Path(__file__).resolve().parent
CVG = Path("glide2x/cvg")
HEADERS = {
    Path("swlibs/fxmisc"): ("3dfx", "fxdll"),
    Path("swlibs/newpci/pcilib"): ("fxpci", "sst1_pci"),
    CVG / "glide/oem": ("oeminit",),
    CVG / "glide/src": ("fxglide", "glide", "glidesys", "glideutl"),
    CVG / "incsrc": ("cvg", "cvgdefs", "cvginfo", "cvgregs", "fxhal", "gdebug", "sst1vid"),
    CVG / "init": ("sst1init",),
}


def read(path):
    with path.open("rb") as source:
        data = source.read(16 * 1024 * 1024)
    if hashlib.sha256(data).hexdigest() != SHA:
        raise SystemExit("Expected the unmodified sezero/glide tar.gz for " + REV)
    return data


def build(tmp, llvm, archive):
    work = tmp / "glide"
    work.mkdir()
    src = CVG / "glide/src"
    sources = [src / (name + ".c") for name in ("gdraw", "gxdraw", "gglide")]
    headers = [directory / (name + ".h") for directory, names in HEADERS.items() for name in names]
    with tarfile.open(fileobj=io.BytesIO(archive), mode="r:gz") as tgz:
        for rel in sources + headers:
            entry = tgz.getmember(f"glide-{REV}/{rel}")
            if not entry.isfile():
                raise ValueError(rel)
            data = tgz.extractfile(entry).read()
            path = work / rel
            path.parent.mkdir(exist_ok=True, parents=True)
            if rel.name == "gglide.c":
                # This translation unit also contains complete board lifecycle
                # code. Compile only the preamble, _grUpdateTriPacketHdr and
                # _grRebuildDataList, byte for byte from the pinned source.
                lines = data.splitlines(keepends=True)
                data = b"".join(lines[:150] + lines[2104:2473])
            path.write_bytes(data)
    objects = []
    flags = [llvm / "bin/i686-w64-mingw32-clang", "-march=i486", "-mno-sse", "-mno-mmx",
             "-O2", "-fno-strict-aliasing", "-fno-stack-protector", "-ffreestanding",
             "-ffunction-sections", "-fdata-sections", "-D_WIN32_WINNT=0x0500", "-DWINVER=0x0500",
             "-DCVG", "-DGLIDE_LIB", "-DGLIDE_USE_C_TRISETUP=1", "-DGLIDE_HW_TRI_SETUP=1",
             "-DGLIDE_PACKET3_TRI_SETUP=1", "-DGLIDE_TRI_CULLING=0", "-DUSE_PACKET_FIFO=1",
             "-DGLIDE_CHIP_BROADCAST=1", "-DGLIDE_NUM_TMU=2", "-DGLIDE_PACKED_RGB=1",
             *("-I" + str(work / d) for d in HEADERS)]
    for file in [*(work / s for s in sources), LAB / "glide-frame.c"]:
        obj = work / (file.stem + ".obj")
        subprocess.run([*flags, "-std=gnu11" if file.parent == LAB else "-std=gnu89",
                        "-c", file, "-o", obj], check=True)
        objects.append(obj)
    return objects
