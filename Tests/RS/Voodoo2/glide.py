"""Build one Glide triangle producer in a disposable Win32 guest.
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


def read(path):
    with path.open("rb") as source:
        data = source.read(16 * 1024 * 1024)
    if hashlib.sha256(data).hexdigest() != SHA:
        raise SystemExit("Expected the unmodified sezero/glide tar.gz for " + REV)
    return data


def build(tmp, llvm, archive, version=2):
    if version not in (2, 3):
        raise ValueError("Expected Glide 2 or 3")
    work = tmp / "glide"
    work.mkdir()
    cvg = Path(f"glide{version}x/cvg")
    src = cvg / ("glide/src" if version == 2 else "glide3/src")
    includes = {
        Path("swlibs/fxmisc"): ("3dfx", "fxdll"),
        Path("swlibs/newpci/pcilib"): ("fxpci", "sst1_pci"),
        Path("glide2x/cvg/glide/oem"): ("oeminit",),
        src: ("fxglide", "glide", "glidesys", "glideutl"),
        cvg / "incsrc": ("cvg", "cvgdefs", "cvginfo", "cvgregs", "fxhal", "gdebug", "sst1vid"),
        cvg / "init": ("sst1init",),
    }
    draw = ("gdraw", "gxdraw") if version == 2 else ("distrip", "gstrip")
    sources = [src / (name + ".c") for name in (*draw, "gglide")]
    headers = [directory / (name + ".h") for directory, names in includes.items() for name in names]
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
                preamble, start, end = (150, 2104, 2473) if version == 2 else (325, 2510, 3043)
                data = b"".join(lines[:preamble] + lines[start:end])
            if rel.name == "gstrip.c":
                # Clang rejects the historical cast-as-lvalue extension.
                advance = b"(float *)pointers += stride;"
                if data.count(advance) != 5:
                    raise ValueError("Unexpected CVG pointer arithmetic")
                data = data.replace(advance, b"pointers = (float *)pointers + stride;")
            path.write_bytes(data)
    objects = []
    flags = [llvm / "bin/i686-w64-mingw32-clang", "-march=i486", "-mno-sse", "-mno-mmx",
             "-O2", "-fno-strict-aliasing", "-fno-stack-protector", "-ffreestanding",
             "-ffunction-sections", "-fdata-sections", "-D_WIN32_WINNT=0x0500", "-DWINVER=0x0500",
             "-DCVG", "-DGLIDE_LIB", "-DGLIDE_USE_C_TRISETUP=1", "-DGLIDE_HW_TRI_SETUP=1",
             "-DGLIDE_PACKET3_TRI_SETUP=1", "-DGLIDE_TRI_CULLING=0", "-DUSE_PACKET_FIFO=1",
             "-DGLIDE_CHIP_BROADCAST=1", "-DGLIDE_NUM_TMU=2", "-DGLIDE_PACKED_RGB=1",
             *("-I" + str(work / d) for d in includes)]
    if version == 3:
        flags.extend(["-DGLIDE3", "-DGLIDE3_ALPHA", "-DGLIDE_DISPATCH_SETUP=1", "-DGLIDE3_VERTEX_LAYOUT=1"])
    for file in [*(work / s for s in sources), LAB / "glide-frame.c"]:
        obj = work / (file.stem + ".obj")
        subprocess.run([*flags, "-std=gnu11" if file.parent == LAB else "-std=gnu89",
                        "-c", file, "-o", obj], check=True)
        objects.append(obj)
    return objects
