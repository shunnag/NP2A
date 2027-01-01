#!/usr/bin/env python3
"""Test scaling and the proposed 32-bpp effects using NP21/W's own GDI dispatcher.
The optional Windows test requires an NP2A-RS checkout and a shut-down
test HDI with NPDISP 0.3 or 0.4, 86 audio and an unlocked 32-bit desktop.
Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
"""
import argparse
from pathlib import Path
import runpy
import subprocess
import sys
import tempfile
import zipfile

HERE = Path(__file__).resolve().parent
OBJECTS = runpy.run_path(str(HERE / "test-win-objects.py"))


def upstream_effects(src):
    # Beta 8 provides its own effects and line implementation. Include
    # the line helpers without the unrelated path and ellipse renderer.
    effects = (src / "npdisp_w2k_effects.cpp").read_text()
    output = (src / "npdisp_w2k_output.cpp").read_text()

    def part(start, end):
        a = output.index(start)
        return output[a:output.index(end, a)]

    return "\n".join((
        effects[effects.index("typedef struct {"):effects.rindex("#endif")],
        part("#define NPDISP_W2K_R2_BLACK", "static std::vector<NPDISP_W2K_OUTPUT_SUBPATH>"),
        part("static int npdisp_w2k_outputClipTranslated", "static void npdisp_w2k_outputBox"),
        part("static void npdisp_w2k_outputVertical", "static NPDISP_W2K_OUTPUT_POINT npdisp_w2k_outputPointFixed"),
        part("UINT32 npdisp_w2k_hostCallLine(", "#endif"),
    ))


def extract(tmp, archive):
    beta = OBJECTS["revision"](archive)
    root = tmp / "original"
    patches = ["rev108b7-npdisp-scale.patch"]
    if beta == 7:
        patches.insert(0, "rev108b7-npdisp-effects.patch")
    else:
        patches.append("rev108b8-npdisp-gradient.patch")
    OBJECTS["stage"](archive, root, True, patches=patches)
    src = root / "wab/npdisp2k"
    header = (src / "npdisp_w2k.h").read_text()

    def record(name):
        suffix = "} " + name + ";"
        end = header.index(suffix) + len(suffix)
        return header[header.rindex("typedef struct {", 0, end):end]

    prefixes = tuple("#define NPDISP_W2K_" + p for p in
                     ("HOSTCALL_", "GDI_", "CLIP_", "MAX_CLIP_RECTS", "FB_PRIMARY_SIZE", "FB_SIZE"))
    macros = [line for line in header.splitlines() if line.startswith(prefixes)]
    if beta == 8:
        macros.extend(line for line in header.splitlines()
                      if line.startswith("#define NPDISP_W2K_ENABLE_HOST_"))
    macros.extend(line for line in (src / "npdisp_w2k_internal.h").read_text().splitlines()
                  if line.startswith("#define NPDISP_W2K_STRETCH_REJECT_"))
    types = [record("NPDISP_W2K_RECT"), record("NPDISP_W2K_HOSTCALL_GDI_REQUEST")]
    (tmp / "commands.inc").write_text("\n".join(macros + types) + "\n")

    # Retain the actual upstream source copy (including negative strides),
    # intersection and dispatcher. Only memory and display I/O are mocked.
    stretch = (src / "npdisp_w2k_stretch.cpp").read_text()
    dispatcher = (src / "npdisp_w2k_gdi.cpp").read_text()
    with zipfile.ZipFile(archive) as z:
        original, = (z.read(f).decode("ascii") for f in z.namelist()
                     if f.endswith("/wab/npdisp2k/npdisp_w2k_stretch.cpp"))
        gradients = ""
        if beta == 8:
            body, = (z.read(f).decode("ascii") for f in z.namelist()
                     if f.endswith("/wab/npdisp2k/npdisp_w2k_effects.cpp"))
            gradients = body[body.index("typedef struct {"):body.rindex("#endif")]
    parts = ("namespace before {", original[original.index("typedef struct {"):original.rindex("#endif")],
             gradients, "}",
             stretch[stretch.index("typedef struct {"):stretch.rindex("#endif")],
             upstream_effects(src) if beta == 8 else "",
             dispatcher[dispatcher.index("UINT32 npdisp_w2k_hostCallGdi("):dispatcher.rindex("#endif")])
    (tmp / "effects.inc").write_text("\n".join(parts))


BRIDGE = """
static int trial_read(void *ctx, uint32_t addr, void *dst, unsigned n)
{
    if (!n || n - 1 > UINT32_MAX - addr) return 0;
    while (n) {
        unsigned len = n > ND2_PAGE ? ND2_PAGE : n;
        if (!fetch((ND2 *)ctx, addr, dst, len)) return 0;
        addr += len;
        dst = (uint8_t *)dst + len;
        n -= len;
    }
    return 1;
}
extern unsigned np21_trial(void *, int (*)(void *, uint32_t, void *, uint32_t),
                           uint32_t, uint32_t *, unsigned, unsigned);
"""
COMMAND = """if (op == GDI) {
        unsigned w, h;
        Gdi q;
        if (!fetch(d, d->state.address, &q, sizeof q)) return INVALID;
        if (q.operation == 1) return gdi(d);
        if (!nd2_geometry(d, &w, &h)) return UNSUPPORTED;
        unsigned status = np21_trial(d, trial_read, d->state.address, d->pixels, w, h);
        if (status == OK) touched(d, 0, w * h * 4);
        return status;
    }"""


def windows(tmp, hdi, boot_frames):
    bench = runpy.run_path(str(HERE.parents[1] / "Scripts/benchmark-rs-win2000"))
    build = bench["B"]["build_probe"]
    digest = bench["SETUP"]["digest"]

    def trial(project, manifest, *, harness):
        src = project / "Sources/NP2Core/rs"

        def edit(file, key, replacement):
            path = src / file
            if project not in path.resolve().parents or path.read_text().count(key) != 1:
                raise SystemExit("Review disposable NP2A-RS integration at " + file)
            path.write_text(path.read_text().replace(key, replacement))

        fn = "static unsigned command(ND2 *d, unsigned op)"
        edit("nd2.c", fn, BRIDGE + fn)
        edit("nd2.c", "if (op == GDI) return gdi(d);", COMMAND)
        mark = "rs_test_win32_mark(sub & 255, CPU_EDX);"
        edit("extended.c", mark, mark + """
        extern void np21_trial_mark(unsigned);
        np21_trial_mark(sub & 255);""")
        for name in ("commands.inc", "effects.inc"):
            with (src / name).open("xb") as dest:
                dest.write((tmp / name).read_bytes())
        with (src / "np21_trial.cpp").open("x") as dest:
            dest.write("#define TRIAL_RS 1\n" + (HERE / "test-effects.cpp").read_text())
        return build(project, manifest, harness=harness)

    before = digest(hdi)
    argv = sys.argv
    try:
        bench["B"]["build_probe"] = trial
        sys.argv = [argv[0], "--hdi", str(hdi), "--cpus", "2", "--expect-sp", "4", "--boot-frames",
                    str(boot_frames), "--repeat", "1", "--desktop", "--display", "npdisp",
                    "--audio", "86", "--effects", "--pixels", "--text", "--scale"]
        bench["main"]()
    finally:
        sys.argv = argv
        if digest(hdi) != before:
            raise SystemExit("Input HDI changed")


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("archive", type=Path)
    p.add_argument("--sanitize", action="store_true", help="use ASan and UBSan for the standalone probe")
    p.add_argument("--hdi", type=Path, help="also run RSFX and RSSCALE on a temporary copy of this SP4 disk")
    p.add_argument("--boot-frames", type=int, default=18000)
    args = p.parse_args()
    with tempfile.TemporaryDirectory(prefix="np21w-effects-") as temp:
        tmp = Path(temp).resolve()
        extract(tmp, args.archive)
        flags = ["-fsanitize=address,undefined", "-fno-sanitize-recover=all"] if args.sanitize else []
        subprocess.run(["c++", "-std=c++11", "-O2", "-Wall", "-Wextra", "-Werror", *flags,
                        "-I", tmp, HERE / "test-effects.cpp", "-o", tmp / "check"], check=True)
        subprocess.run([tmp / "check"], check=True)
        if args.hdi:
            windows(tmp, args.hdi.resolve(), args.boot_frames)


if __name__ == "__main__":
    main()
