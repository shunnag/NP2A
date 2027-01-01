#!/usr/bin/env python3
"""Cross-compile complete NP21/W files before and after the proposed patches.
Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
"""
import argparse
from collections import Counter
import hashlib
from pathlib import Path
import re
import struct
import subprocess
import tempfile
import xml.etree.ElementTree as ET
import zipfile

HERE = Path(__file__).resolve().parent
ARCHIVE = "c47f566fc6f70ccfb5b9317a2a4f363c8b4d9fe44dde23e3303c8ccdc1a3b482"
REVISIONS = {ARCHIVE: 7, "59fa63ce755474d18d5c6b0f0e49e14ff99c1a6a489eb2b986ca85e82e0f78b1": 8}
PROJECT = "win9x/np21vs2019.vcxproj"
SOURCES = ("bios/bios.c", "cbus/ideio.c", "sound/soundrom.c",
           "cbus/gpibio.c", "statsave.c", "generic/hostdrvnt.c", "wab/cirrus_vga.c", "wab/npdisp2k/npdisp_w2k_blt.cpp",
           "bios/bios1a.c", "io/pcidev.c", "wab/npdisp2k/npdisp_w2k.cpp",
           "wab/npdisp2k/npdisp_w2k_output.cpp",
           "wab/npdisp2k/npdisp_w2k_gdi.cpp", "wab/npdisp2k/npdisp_w2k_stretch.cpp",
           "i386c/ia32/instructions/sse/sse.c", "i386c/ia32/instructions/sse2/sse2.c",
           "i386c/ia32/instructions/mmx/mmx.c", "i386c/ia32/instructions/system_inst.c", "pccore.c")
PATCHES = ("rev108b7-rom-complete.patch", "rev108b7-gpib-reset.patch",
           "rev108b7-device-state.patch", "rev108b7-hostdrvnt.patch", "rev108b7-npdisp-row.patch",
           "rev108b7-npdisp-ellipse.patch",
           "rev108b7-cirrus-packed.patch", "rev108b7-pci-find.patch", "rev108b7-pci-header.patch",
           "rev108b7-pci-function.patch", "rev108b7-npdisp-effects.patch", "rev108b7-npdisp-scale.patch", "rev108b7-npdisp-regions.patch",
           "rev108b7-sse-alias.patch", "rev108b7-movss.patch", "rev108b7-packed-shift.patch",
           "rev108b7-pit-tsc.patch", "rev108b7-sep-clock.patch")
TARGETS = {"Win32": ("i686", 0x14c), "x64": ("x86_64", 0x8664)}


def revision(archive):
    beta = REVISIONS.get(hashlib.sha256(archive.read_bytes()).hexdigest())
    if not beta:
        raise SystemExit("Expected the reviewed NP21/W rev108 beta 7 or 8 source ZIP")
    return beta


def stage(archive, root, patched, patches=PATCHES):
    # Only read sources from the reviewed archive. Do not run its build
    # events, scripts or tools. Apply the diffs to the original bytes.
    with zipfile.ZipFile(archive) as z:
        for entry in z.infolist():
            rel = entry.filename.partition("/")[2]
            if Path(rel).suffix.lower() not in {".h", ".hxx", ".hpp", ".cpp", ".c", ".inc",
                                                 ".mcr", ".tbl", ".vcxproj", ".inl", ".def", ".tcc", ".res"}:
                continue
            target = root / rel
            if not target.resolve().is_relative_to(root):
                raise SystemExit("Unexpected path in source archive")
            target.parent.mkdir(exist_ok=True, parents=True)
            target.write_bytes(z.read(entry))
    if patched:
        # TMPDIR may be inside the caller's working tree. git apply skips
        # paths outside its current subdirectory there, even on success.
        subprocess.run(["git", "init", "-q"], cwd=root, check=True)
        for patch in patches:
            subprocess.run(["git", "apply", "--whitespace=nowarn", HERE / patch], cwd=root, check=True)
    # Clang reads source in UTF-8. Convert both trees identically.
    for file in root.rglob("*"):
        if ".git" not in file.relative_to(root).parts and file.is_file():
            data = file.read_bytes()
            try:
                data.decode("utf-8")
            except UnicodeDecodeError:
                try:
                    converted = data.decode("cp932")
                except UnicodeDecodeError:
                    continue  # Binary tables.
                file.write_bytes(converted.encode("utf-8"))


def flags(project, platform):
    selected, = (group for group in project.findall("./{*}ItemDefinitionGroup")
                 if f"'Release|{platform}'" in group.get("Condition", ""))
    compiler = selected.find("{*}ClCompile")
    defs = compiler.findtext("{*}PreprocessorDefinitions").split(";")
    paths = compiler.findtext("{*}AdditionalIncludeDirectories").replace("\\", "/").split(";")
    if not {"SUPPORT_WAB", "SUPPORT_CL_GD5430", "SUPPORT_NPDISP_W2K", "SUPPORT_PCI",
            "SUPPORT_HOSTDRVNT"}.issubset(defs):
        raise SystemExit("Check the NP21/W Release configuration")
    return ["-O2", "-DUNICODE", "-D_UNICODE", "-fms-extensions",
            *("-D" + x for x in defs if x and not x.startswith("%")),
            *("-I" + x for x in paths if x)]


def code(path, machine):
    """Check that a patch actually changed compiled instructions, not just
    the COFF timestamp or a symbol offset. Includes separate COMDAT sections.
    """
    raw = path.read_bytes()
    target, count = struct.unpack_from("<HH", raw)
    if target != machine or struct.unpack_from("<H", raw, 16)[0] != 0:
        raise SystemExit("Unexpected COFF object header")
    sections = []
    for i in range(count):
        offset = 20 + i * 40
        if struct.unpack_from("<I", raw, offset + 36)[0] & 0x20:
            size, start = struct.unpack_from("<II", raw, offset + 16)
            if start + size > len(raw):
                raise SystemExit("Truncated code section")
            if size:
                sections.append(raw[start:start + size])
    if not sections:
        raise SystemExit("No code in object")
    return sections


def build(root, tools, platform, source, params, *, tsc_call=None):
    arch, machine = TARGETS[platform]
    cxx = source.endswith(".cpp")
    cc = tools / (arch + "-w64-mingw32-clang" + ("++" if cxx else ""))
    # Empty TLB argument lists mean (void) in C23. Restore the jump buffer
    # aliases of win9x/compiler.h and include the Windows TCHAR declarations.
    # Keep existing incompatible pointer diagnostics visible to the comparison.
    compat = ["-Dsigjmp_buf=jmp_buf", "-Dsiglongjmp(env,val)=longjmp(env,val)"]
    if not cxx:
        compat += ["-std=c23", "-include", "tchar.h",
                   "-Wno-error=incompatible-pointer-types",
                   "-Wno-error=incompatible-function-pointer-types"]
    obj = root / (arch + "-" + Path(source).name + ".obj")
    proc = subprocess.run([cc, *params, *compat, "-c", "../" + source, "-o", obj],
                          cwd=root / "win9x", stderr=subprocess.PIPE, text=True)
    if proc.returncode:
        raise SystemExit(proc.stderr)
    warnings = Counter(re.findall(r"warning: (.+)", proc.stderr))
    nm = subprocess.check_output([tools / "llvm-nm", "-g", "--defined-only", obj], text=True)
    functions = set(re.findall(r"^\S+\s+T\s+(\S+)$", nm, re.M))
    if tsc_call is not None:
        # Check that the callers use the actual object-level name, with
        # the platform's C decoration. Preserve the shared build() API.
        undefined = subprocess.check_output([tools / "llvm-nm", "-g", "--undefined-only", obj], text=True)
        used = set(re.findall(r"^\s*U\s+(\S+)$", undefined, re.M))
        symbol = ("_" if platform == "Win32" else "") + "pccore_tsc_now"
        if (symbol in used) != tsc_call:
            raise SystemExit(f"{platform} {source}: unexpected reference to {symbol}")
    if source == "i286c/i286c_mn.c":
        # These handlers are static. Only the three opcode tables are public.
        tables = {name for name in re.findall(r"^\S+\s+[RD]\s+(\S+)$", nm, re.M)
                  if not name.startswith(".refptr.")}
        if tables != {"i286op", "i286op_repe", "i286op_repne"}:
            raise SystemExit(f"{source}: unexpected opcode tables: {tables}")
    elif not functions:
        raise SystemExit(f"{source}: no external functions found")
    return code(obj, machine), functions, warnings


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path)
    parser.add_argument("--bin", type=Path, required=True, help="LLVM-MinGW bin directory")
    args = parser.parse_args()
    beta = revision(args.archive)
    sources, patches = SOURCES, PATCHES
    if beta == 8:
        # Upstream now dispatches its own line and effects commands.
        patches = tuple(p for p in patches if p != "rev108b7-npdisp-effects.patch")
        sources = tuple(s for s in sources if Path(s).name not in {"npdisp_w2k.cpp", "npdisp_w2k_gdi.cpp"})
        patches += ("rev108b8-npdisp-gradient.patch", "rev108b8-ia32-resume.patch", "rev108b8-npdisp-geometric.patch")
        sources += ("wab/npdisp2k/npdisp_w2k_effects.cpp",
                    "i386c/ia32/cpu.c", "i386c/ia32/exception.c")
    print(f"NP21/W rev108 beta {beta}", flush=True)
    with tempfile.TemporaryDirectory(prefix="np21w-coff-") as tmp:
        base, patched = (Path(tmp).resolve() / name for name in ("original", "proposed"))
        stage(args.archive, base, False)
        stage(args.archive, patched, True, patches)
        project = ET.parse(base / PROJECT)
        units = {item.get("Include", "").replace("\\", "/") for item in project.findall(".//{*}ClCompile")}
        for platform in TARGETS:
            params = flags(project, platform)
            for source in sources:
                if "../" + source not in units:
                    raise SystemExit(f"{source} not in the Visual Studio project")
                check_tsc = source == "i386c/ia32/instructions/system_inst.c"
                # Otherwise Clang may put the entire RF change in entry 1
                # of the read-only switch table and emit identical .text.
                options = params + (["-fno-jump-tables"] if source == "i386c/ia32/exception.c" else [])
                a, names, old = build(base, args.bin.resolve(), platform, source, options,
                                      tsc_call=False if check_tsc else None)
                b, current, new = build(patched, args.bin.resolve(), platform, source, options,
                                        tsc_call=True if check_tsc else None)
                expected = names.copy()
                if beta == 7 and source.endswith("/npdisp_w2k_stretch.cpp"):
                    # The dispatcher now calls one additional internal function.
                    extra, = (s for s in current - names if "npdisp_w2k_hostCallEffects" in s)
                    expected.add(extra)
                if source == "pccore.c":
                    expected.add(("_" if platform == "Win32" else "") + "pccore_tsc_now")
                if a == b or current != expected or new - old:
                    raise SystemExit(f"{platform} {source} unchanged={a == b} "
                                     f"symbols={names ^ current} added warnings={new - old}")
                print(f"{platform:5} {source}: changed code, {len(names)} -> {len(current)} external functions, "
                      f"{sum(old.values())} -> {sum(new.values())} warnings, none added", flush=True)


if __name__ == "__main__":
    main()
