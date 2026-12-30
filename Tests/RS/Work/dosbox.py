"""Optional comparison with a local PC-98 build of DOSBox-X.
Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
"""
import argparse
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

SOURCE = "https://codeload.github.com/joncampbell123/dosbox-x/tar.gz/refs/tags/dosbox-x-v2026.12.01"
DIGEST = "992444184a171980e7d9b729a6446bacd1ad42003f0314c18587c1fabf6007fe"
CONFIG = """[sdl]
output=surface
showmenu=false
waitonerror=false
autolock=false
[dosbox]
machine=pc98
memsize=16
[cpu]
core={core}
cputype=pentium_4
enable sse2=true
cycles=fixed 100000
turbo=true
[mixer]
nosound=true
[midi]
mididevice=none
[autoexec]
imgmount a "probe.hdm" -t floppy
boot -l a
"""


def build(archive, output, jobs):
    if hashlib.sha256(archive.read_bytes()).hexdigest() != DIGEST:
        raise SystemExit("Expected " + SOURCE + " with SHA-256 " + DIGEST)
    # Only a fresh copy of the exact upstream release. Keep the modified
    # tree next to the diagnostic executable, never in the app or Vendor.
    output.mkdir(parents=True)
    subprocess.run(["tar", "xzf", archive.resolve(), "--strip-components=1"], cwd=output, check=True)
    loop = output / "src/dosbox.cpp"
    site = "                ret = (*cpudecoder)();\n                dosbox_allow_nonrecursive_page_fault = saved_allow;"
    text = loop.read_text()
    if text.count(site) != 1:
        raise SystemExit("Unexpected DOSBox-X main loop")
    shutil.copyfile(Path(__file__).with_name("dosbox-x.inc"), loop.with_name("np2a-probe.inc"))
    loop.write_text(text.replace(site, site.replace("();\n", '();\n#include "np2a-probe.inc"\n')))
    subprocess.run(["./autogen.sh"], cwd=output, check=True)
    flags = "-O3 -DNDEBUG"
    subprocess.run(["./configure", "--enable-sdl2", "--disable-sdlnet", "--disable-gamelink",
                    "--disable-opengl", "--disable-mt32", "--disable-avcodec", "--disable-libfluidsynth",
                    "--disable-freetype", "--disable-dynamic-x86", "--enable-dynrec"], cwd=output,
                   env=dict(os.environ, CFLAGS=flags, CXXFLAGS=flags), check=True)
    defines = (output / "config.h").read_text()
    if "#define C_DYNREC 1" not in defines or "#define C_TARGETCPU ARMV8LE" not in defines:
        raise SystemExit("Expected the native Arm64 dynamic recompiler")
    subprocess.run(["make", f"-j{jobs}"], cwd=output, check=True)
    print("Use --dosbox-x", output / "src/dosbox-x")


def run(binary, mode, image, groups, count):
    kind = {"dx-normal": "normal", "dx-dynrec": "dynrec"}[mode]
    with tempfile.TemporaryDirectory(prefix="np2a-dosbox-") as folder:
        tmp = Path(folder).resolve()
        core = "dynamic" if kind == "dynrec" else "normal"
        (tmp / "dosbox-x.conf").write_text(CONFIG.format(core=core))
        shutil.copyfile(image, tmp / "probe.hdm")
        env = dict(os.environ, SDL_AUDIODRIVER="dummy", SDL_VIDEODRIVER="dummy", NP2A_RS_PROBE="1",
                   HOME=str(tmp), XDG_CONFIG_HOME=str(tmp))
        cmd = [binary.resolve(), "-conf", "dosbox-x.conf", "-fastlaunch", "-nomenu", "-exit", "-silent"]
        result = subprocess.run(cmd, env=env, cwd=tmp, stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, timeout=300)
    log = result.stdout.decode(errors="replace")
    lines = re.findall(r"^RS-PROBE (.+)$", log, re.MULTILINE)
    fields = lines[0].split() if len(lines) == 1 else []
    if (result.returncode or len(fields) != 17 or fields[:3] != [kind, "1", str(groups)]
            or "DOSBox-X version 2026.12.01 " not in log or count not in (9, 13)):
        raise SystemExit(f"{mode} {image.name} failed ({result.returncode})\n" + log[-1500:])
    return int(fields[3]), fields[4:4+count]


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__ + "\nSource archive: " + SOURCE)
    parser.add_argument("--source", type=Path, required=True, help="DOSBox-X 2026.12.01 tar.gz")
    parser.add_argument("--output", type=Path, required=True, help="new build directory")
    parser.add_argument("--jobs", type=int, default=8)
    args = parser.parse_args()
    if args.output.exists() or args.jobs < 1:
        parser.error("use a new directory and a positive job count")
    build(args.source, args.output, args.jobs)
