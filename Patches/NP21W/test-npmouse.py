#!/usr/bin/env python3
"""Exercise the upstream Windows 2000 NPMOUSE probe and compile the driver.
Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
"""
import argparse
import hashlib
from pathlib import Path
import re
import subprocess
import tempfile
import zipfile

HERE = Path(__file__).resolve().parent
ARCHIVE = "c47f566fc6f70ccfb5b9317a2a4f363c8b4d9fe44dde23e3303c8ccdc1a3b482"
SOURCE = "np2tool/npmouse/w2k/npmouse.c"
PATCHES = ("rev108b7-npmouse-lock.patch", "rev108b7-npmouse-kdprint.patch")


def extract(archive, tmp):
    if hashlib.sha256(archive.read_bytes()).hexdigest() != ARCHIVE:
        raise SystemExit("Expected the rev108 beta 7 source zip")
    dst = tmp / SOURCE
    dst.parent.mkdir(parents=True)
    with zipfile.ZipFile(archive) as z:
        dst.write_bytes(z.read("np21w-src-rev108-scanlines-v2/" + SOURCE))
    return dst


def apply(root, names):
    subprocess.run(["git", "apply", "--whitespace=nowarn", *(HERE / n for n in names)],
                   cwd=root, check=True)


PROBE = r"""
#include <stdlib.h>
#include <stdio.h>
#include <assert.h>
typedef unsigned char UCHAR, BOOLEAN, KIRQL, *PUCHAR;
enum { FALSE = 0, TRUE = 1 };
static int g_IOSpinLock, writes, reads, bad, level;
static const char id[] = "NP2";
static void KeAcquireSpinLock(int *lock, KIRQL *saved) {
    assert(!*lock && level <= 2);
    *saved = level;
    *lock = 1;
    level = 2;
}
static void KeReleaseSpinLock(int *lock, KIRQL saved) {
    assert(*lock && level == 2);
    *lock = 0;
    level = saved;
}
static void WRITE_PORT_UCHAR(PUCHAR port, UCHAR c) {
    assert(g_IOSpinLock && port == (PUCHAR)0x7ef && level == 2);
    assert(writes < 3 && c == id[writes]);
    ++writes;
}
static UCHAR READ_PORT_UCHAR(PUCHAR port) {
    assert(g_IOSpinLock && port == (PUCHAR)0x7ef && level == 2);
    assert(writes == 3 && reads < 3);
    int i = reads++;
    return i == bad ? 0xff : id[i];
}
@UPSTREAM@
int main(void) {
    int failed = 0;
    for (int irql = 0; irql <= 2; ++irql) for (bad = -1; bad < 3; ++bad) {
        writes = reads = g_IOSpinLock = 0;
        level = irql;
        assert(SendNP2Check() == (bad < 0));
        assert(writes == 3 && reads == (bad < 0 ? 3 : bad + 1));
        failed += g_IOSpinLock != 0 || level != irql;
    }
    printf("NP2 probe: %d/12 incorrect lock or IRQL states\n", failed);
    return failed != EXPECTED;
}
"""


def probe(tmp, driver, failed):
    src = driver.read_text(encoding="cp932")
    extract = src[src.index("#define NP2_PARAM_PORT"):src.index("VOID SendNP2HideCursor")]
    path = tmp / "probe.c"
    path.write_text(PROBE.replace("@UPSTREAM@", extract))
    exe = tmp / "probe"
    subprocess.run(["clang", "-std=c11", "-O1", "-fsanitize=address,undefined",
                    f"-DEXPECTED={failed}", path, "-o", exe], check=True)
    subprocess.run([exe], check=True)


def build(tmp, driver, tools, debug=False, expect_error=False):
    sdk = tools.parent / "i686-w64-mingw32"
    c = tmp / "npmouse.c"
    c.write_text(driver.read_text(encoding="cp932"))
    obj = tmp / "npmouse.obj"
    output = tmp / ("checked.sys" if debug else "free.sys")
    proc = subprocess.run([tools / "i686-w64-mingw32-clang", "-std=gnu11", "-mrtd", "-march=i486",
                           "-mno-sse", "-mno-mmx", "-fno-stack-protector", "-ffreestanding",
                           "-fno-builtin", "-Oz", "-D_WIN32_WINNT=0x0500", "-DWINVER=0x0500",
                           "-DNTDDI_VERSION=0x05000000", "-isystem", sdk / "include/ddk",
                           "-D_X86_=1", "-DNTDDI_WINVISTA=NTDDI_VISTA", f"-DDBG={int(debug)}",
                           "-c", c, "-o", obj], capture_output=True, text=True)
    if expect_error:
        if proc.returncode == 0 or "KdPrint" not in proc.stderr or "too many arguments" not in proc.stderr:
            raise SystemExit("Review the original KdPrint diagnostics for this compiler")
        print("Original driver: reproduced KdPrint macro error")
        return
    if proc.returncode:
        raise SystemExit(proc.stderr)
    subprocess.run([tools / "lld-link", "/machine:x86", "/nodefaultlib", "/fixed:no",
                    "/osversion:5.00", "/timestamp:0", "/release", "/subsystem:native,5.00",
                    "/entry:DriverEntry@8", "/driver", "/safeseh:no", "/out:" + str(output), obj,
                    sdk / "lib/libntoskrnl.a", sdk / "lib/libhal.a"], check=True)
    imports = subprocess.check_output([tools / "llvm-readobj", "--coff-imports", output], text=True)
    if ({s.lower() for s in re.findall(r"^\s+Name: (\S+)", imports, re.M)} != {"hal.dll", "ntoskrnl.exe"}
            or ("Symbol: DbgPrint " in imports) != debug):
        raise SystemExit("Unexpected driver imports or DBG setting")
    print(f"NPMOUSE: DBG={int(debug)}, linked x86 NT 5.0, HAL and kernel only")
    return output


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path)
    parser.add_argument("--bin", type=Path, help="LLVM-MinGW bin folder for the driver builds")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="npw-mouse-") as directory:
        tmp = Path(directory).resolve()
        driver = extract(args.archive, tmp)
        probe(tmp, driver, 9)
        if args.bin:
            build(tmp, driver, args.bin.resolve(), expect_error=True)
        apply(tmp, PATCHES)
        probe(tmp, driver, 0)
        if args.bin:
            for debug in (False, True):
                build(tmp, driver, args.bin.resolve(), debug=debug)


if __name__ == "__main__":
    main()
