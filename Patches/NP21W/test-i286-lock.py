#!/usr/bin/env python3
"""Exercise the portable NP2 prefix tables from a reviewed NP21/W source ZIP.
Copyright (c) 2027 shunnag. MIT licence (see LICENSE).
"""
import argparse
from pathlib import Path
import re
import runpy
import subprocess
import tempfile
import xml.etree.ElementTree as ET

HERE = Path(__file__).resolve().parent
TOOLS = runpy.run_path(str(HERE / "test-win-objects.py"))
PATCH = "rev108b7-i286-lock.patch"
SOURCES = ("i286c/i286c_mn.c", "i286c/v30patch.c")


def win_objects(root, tools, sources):
    project = ET.parse(root / "win9x/np2vs2019.vcxproj")
    compiled = {node.get("Include", "").replace("\\", "/"): node
                for node in project.findall(".//{*}ClCompile")}
    for name in sources:
        file = compiled["../" + name]
        excluded = {e.get("Condition", "").split("==")[-1].strip("'")
                    for e in file.findall("{*}ExcludedFromBuild") if e.text == "true"}
        if "Release|Win32" not in excluded or "Release|x64" in excluded:
            raise SystemExit("Recheck the NP2 build targets")
    config, = (node for node in project.findall("./{*}ItemDefinitionGroup")
               if "'Release|x64'" in node.get("Condition", ""))
    compiler = config.find("{*}ClCompile")
    defs = compiler.findtext("{*}PreprocessorDefinitions").split(";")
    undefs = compiler.findtext("{*}UndefinePreprocessorDefinitions").split(";")
    includes = compiler.findtext("{*}AdditionalIncludeDirectories").replace("\\", "/").split(";")
    if "../i286c" not in includes or "SUPPORT_NPDISP_W2K" not in undefs:
        raise SystemExit("Recheck NP2 Release x64 definitions")
    options = ["-O2", "-DUNICODE", "-D_UNICODE", "-fms-extensions",
               *("-D" + s for s in defs if s and not s.startswith("%")),
               *("-U" + s for s in undefs if s and not s.startswith("%")),
               *("-I" + s for s in includes if s)]
    return [TOOLS["build"](root, tools, "x64", name, options) for name in sources]


def compare_objects(before, after, tools, sources=SOURCES):
    a, b = win_objects(before, tools, sources), win_objects(after, tools, sources)
    for name, (code, symbols, warnings), (changed, exported, diagnostics) in zip(sources, a, b):
        if code == changed or symbols != exported or diagnostics - warnings:
            raise SystemExit(f"{name}: check changed code, exports and new warnings: {diagnostics - warnings}")
    print(f"NP2 Release x64: {len(sources)} objects changed, public symbols stable, no new warnings")


def function(source, signature):
    start = source.index(signature)
    return source[start:source.index("\n}", start) + 2]


def check_tables(main, nec, common, private):
    """Check every dispatch path, including the V30 replacements."""
    for suffix in ("", "_repe", "_repne"):
        table = main.split("const I286OP i286op" + suffix + "[] = {")[1].split("};")[0]
        ops = [s.strip() for s in re.sub(r"//.*", "", table).split(",") if s.strip()]
        patch = nec.split("static const V30PATCH v30patch" + (suffix or "_op") + "[] = {")[1].split("};")[0]
        overrides = [(int(n, 16), op) for n, op in re.findall(r"\{0x(\w+),\s*(\w+)\}", patch)
                     if int(n, 16) in common]
        if (len(ops) != 256 or any(ops[i] != op for i, op in common.items()) or
                overrides != private):
            raise SystemExit("Recheck shared and private V30 handlers")


def check_prefixes(root, patched):
    # Retain the real handlers, table indices and NEC F0 overrides.
    # Replace the terminal operation with a table/segment observer.
    main, nec = ((root / f).read_text() for f in SOURCES)
    parts = []
    if patched:
        parts.append(function(main, "static void i286_lock_prefix("))
        parts.append(function(nec, "I286FN v30_lock("))
    handlers, tables, reserved, v30 = set(), [], [], []
    for suffix, observer in [("", "normal"), ("_repe", "repe"), ("_repne", "repne")]:
        name = "i286op" + suffix
        body = main.split("const I286OP " + name + "[] = {")[1].split("};")[0]
        ops = [s.strip() for s in re.sub(r"//.*", "", body).split(",") if s.strip()]
        if len(ops) != 256:
            raise SystemExit("Unexpected opcode table")
        reserved.append(ops[0xf1])
        entries = [f"[0xaa]={observer}"]
        for op in (0x26, 0xf0, 0xf1, 0xf2, 0xf3):
            handlers.add(ops[op])
            entries.append(f"[{op}]={ops[op]}")
        tables.append("static const I286OP " + name + "[256] = {" + ", ".join(entries) + "};")
        overrides = nec.split("static const V30PATCH v30patch" + (suffix or "_op") + "[] = {")[1].split("};")[0]
        matches = re.findall(r"\{0xf0,\s*(\w+)\}", overrides)
        if len(matches) != int(patched):
            raise SystemExit("Check the number of V30 F0 overrides")
        v30.append(matches[0] if matches else ops[0xf0])
    parts.extend(function(main, "I286FN " + name + "(") for name in sorted(handlers))
    parts.extend(tables)
    parts.append("static const I286OP reserved[] = {" + ", ".join(reserved) + "};")
    parts.append("static const I286OP nec[] = {" + ", ".join(v30) + "};")
    source = (HERE / "test-i286-lock.c").read_text()
    test = root / "check.c"
    test.write_text(source.replace("/* HANDLERS */", "\n\n".join(parts)))
    exe = root / "check"
    subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-O2",
                    "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                    "-DPATCHED=" + str(int(patched)), test, "-o", exe], check=True)
    subprocess.run([exe], check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path)
    parser.add_argument("--bin", type=Path, help="also build x64 objects using LLVM-MinGW")
    args = parser.parse_args()
    TOOLS["revision"](args.archive)
    with tempfile.TemporaryDirectory(prefix="np2-286-") as tmp:
        before, after = Path(tmp) / "before", Path(tmp) / "after"
        for tree, patched in [(before, False), (after, True)]:
            TOOLS["stage"](args.archive, tree, patched, [PATCH])
            check_prefixes(tree, patched)
        if args.bin:
            compare_objects(before, after, args.bin.resolve())


if __name__ == "__main__":
    main()
