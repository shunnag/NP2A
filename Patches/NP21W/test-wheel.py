#!/usr/bin/env python3
"""Test the optional NP21/W mouse wheel pair against a specific upstream ZIP.
Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
"""
import argparse
import os
from pathlib import Path
import runpy
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
NPM = runpy.run_path(str(HERE / "test-npmouse.py"))
WIN = runpy.run_path(str(HERE / "test-win-objects.py"))
HOST = ("rev108b7-wheel-host.patch",)
GUEST = (*NPM["PATCHES"], "rev108b7-npmouse-wheel.patch")


def host_objects(base, updated, tools):
    project = WIN["ET"].parse(base / WIN["PROJECT"])
    for platform in WIN["TARGETS"]:
        params = WIN["flags"](project, platform)
        for source in ("win9x/mousemng.cpp", "io/np2sysp.c", "win9x/np2.cpp"):
            opt = params + (["-Dsigjmp_buf=jmp_buf", "-include", "tchar.h"]
                            if source.endswith(".cpp") else [])
            a, orig, before = WIN["build"](base, tools, platform, source, opt)
            b, changed, after = WIN["build"](updated, tools, platform, source, opt)
            added = set()
            if source == "win9x/mousemng.cpp":
                prefix = "_" if platform == "Win32" else ""
                added = {prefix + "mousemng_wheel" + suffix for suffix in ("reset", "event", "reply")}
            if a == b or orig | added != changed or after - before:
                raise SystemExit(f"{platform} {source}: unchanged={a == b} "
                                 f"symbols={(orig | added) ^ changed} warnings={after - before}")
            print(f"{platform} {source}: code changed, {len(added)} new functions, "
                  f"no new diagnostics ({sum(before.values())} -> {sum(after.values())})", flush=True)


def probe(tmp, updated, driver):
    host = (updated / "win9x/mousemng.cpp").read_text()
    guest = driver.read_text(encoding="cp932")
    (tmp / "host.inc").write_text(host[host.index("static int mwReady;"):host.index("UINT8 mousemng_getstat(")])
    (tmp / "guest.inc").write_text(guest[guest.index("#ifndef MOUSE_HWHEEL"):guest.index("ULONG SendNP2GetMousePos(")])
    binary = tmp / "probe"
    subprocess.run(["clang", "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror",
                    "-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-I", tmp,
                    HERE / "test-wheel.c", "-o", binary], check=True)
    subprocess.run([binary], check=True)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("archive", type=Path)
    p.add_argument("--bin", type=Path, help="LLVM-MinGW bin directory for Windows builds")
    p.add_argument("--hdi", type=Path, help="also boot a disposable copy of the RS Xe10 + NPMOUSE 1.1 disk")
    p.add_argument("--legacy", action="store_true", help="omit mw1 from the RS test host")
    args = p.parse_args()
    if args.hdi and not args.bin or args.legacy and not args.hdi:
        p.error("--legacy requires --hdi, --hdi requires --bin")
    if args.hdi:
        disk = args.hdi.expanduser().resolve()
        if not disk.is_file() or disk.suffix.lower() != ".hdi":
            p.error("expected a powered-off Japanese Windows 2000 Professional HDI")
    os.umask(0o077)
    with tempfile.TemporaryDirectory(prefix="npw-wheel-") as tmp:
        root = Path(tmp).resolve()
        driver = NPM["extract"](args.archive, root)  # verifies the complete ZIP digest
        NPM["apply"](root, GUEST)
        updated, original = root / "updated", root / "base"
        WIN["stage"](args.archive, updated, True, HOST)
        probe(root, updated, driver)
        if not args.bin:
            return
        tools = args.bin.resolve()
        WIN["stage"](args.archive, original, False)
        host_objects(original, updated, tools)
        candidate = NPM["build"](root, driver, tools)
        NPM["build"](root, driver, tools, debug=True)
        if args.hdi:
            rs = runpy.run_path(str(HERE.parents[1] / "Scripts/test-rs-mouse"))
            binary = rs["build_host"](root / "mac", legacy=args.legacy)
            rs["run_trial"](binary, root / "vm", tools.parent, disk,
                            trial_driver=candidate.read_bytes(), legacy=args.legacy)


if __name__ == "__main__":
    main()
