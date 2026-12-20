# NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
"""Intel FP::Compare with a subnormal vs QNaN, SNaN and normal, both orders."""
from pathlib import Path
import runpy
import tempfile

here = Path(__file__).resolve().parent
bench = runpy.run_path(str(here.parents[1] / "Scripts/benchmark-rs"))
with tempfile.TemporaryDirectory() as tmp:
    path = Path(tmp) / "compare.rom"
    path.write_bytes(bench["BENCH"]["assemble_text"](here / "compare-tcg.S", [], limit=65536))
    _, words = bench["run_tcg"](path, 48)
    actual = b"".join(int(x, 16).to_bytes(4, "little") for x in words)

for i in range(96):
    pred, sample = i % 8, i // 8 % 6
    if sample < 4:
        value = pred in (3, 4, 5, 6)
        flags = int(sample >= 2 or pred in (1, 2, 5, 6))
    else:
        value = pred in ((1, 2, 4, 7) if sample == 4 else (4, 5, 6, 7))
        flags = 2
    expected = bytes([flags, 255 if value else 0])
    result = actual[2*i:2*i+2]
    if result != expected:
        raise SystemExit(f"TCG test {i} returned {result.hex()}, expected {expected.hex()}")
print("QEMU TCG  96 scalar comparisons including NaN/denormal: OK")
