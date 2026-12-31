#!/usr/bin/env python3
"""Exercise NP21/W rev108 beta 7 and 8 NT directory replies with synthetic files.
Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
"""
import argparse
import hashlib
import os
from pathlib import Path
import subprocess
import tempfile
import zipfile

HERE = Path(__file__).resolve().parent
FILES = {
    "hostdrvnt.c": "96432bcacd31580f230712272c1a3ae2c304b9d58668159d1d3f5df7d1abcb69",
    "hostdrvntdef.h": "16b04e3ed5d32c4256034a51cc53a0cd0c2e70aec5d2aafacf1b54ec017329cf",
}


def exercise(tmp, source):
    directory = tmp / "generic"
    directory.mkdir()
    with zipfile.ZipFile(source) as archive:
        for name, digest in FILES.items():
            entry, = (n for n in archive.namelist() if n.endswith("/generic/" + name))
            contents = archive.read(entry)
            if hashlib.sha256(contents).hexdigest() != digest:
                raise SystemExit(f"Review changes to {name} before updating this test")
            (directory / name).write_bytes(contents)
    for flags in (["--check"], []):
        subprocess.run(["git", "apply", "--whitespace=nowarn", *flags, HERE / "rev108b7-hostdrvnt.patch"],
                       cwd=tmp, check=True)
    # Use the distribution's actual struct, record stride and two enumeration
    # loops. Substitute a cursor and guest memory for the OS and processor.
    header = (directory / "hostdrvntdef.h").read_text(encoding="cp932")
    start = header.rindex("typedef struct", 0, header.index("} NP2_FILE_BOTH_DIR_INFORMATION;"))
    stop = header.index("} NP2_FILE_BOTH_DIR_INFORMATION;") + len("} NP2_FILE_BOTH_DIR_INFORMATION;")
    driver = (directory / "hostdrvnt.c").read_text(encoding="cp932")
    first = driver.index("enum {", driver.index("/* This is the NT driver"))
    last = driver.index(";", driver.index("typedef char NP2_DIR_FITS", first)) + 1
    (tmp / "record.h").write_text("#pragma pack(push, 4)\n" + header[start:stop] +
                                  "\n#pragma pack(pop)\n" + driver[first:last] + "\n")
    first = driver.index("bytesReturned = NP2_DIR_BYTES;")
    last = driver.index("if (findFileData.dwFileAttributes", first)
    (tmp / "clear.inc").write_text(driver[first:last])
    first = driver.index("returnSingleEntry = invokeInfo->stack.flags")
    last = driver.rindex("\n\t}", first, driver.index("== NP2_IRP_MN_NOTIFY_CHANGE_DIRECTORY", first))
    (tmp / "query.inc").write_text(driver[first:last])
    for path in (260, 4096):
        subprocess.run([os.getenv("CC", "cc"), "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror",
                        f"-DMAX_PATH={path}", "-I", tmp, HERE / "test-hostdrive.c", "-o", tmp / "check"],
                       cwd=tmp, check=True)
        subprocess.run([tmp / "check"], cwd=tmp, check=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source_zip", type=Path)
    with tempfile.TemporaryDirectory(prefix="np21w-nt-") as root:
        exercise(Path(root), parser.parse_args().source_zip)
