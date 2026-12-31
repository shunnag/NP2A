# Apply generated font pixels without a shared file

## Reproduction

Use a temporary ROM directory with no external font. Generate a font with one face, leave the valid `font.tmp` in place, then select a visibly different face. At [NP2kai 5939e0c](https://github.com/AZO234/NP2kai/blob/5939e0c6d5985c4c08fc70f289a83290e5d3e6f7/font/font.c) the second load reuses the first file. A fresh read-only directory has the complementary problem. Creation of the first bitmap can fail.

## Scope for review

[0148](../../Patches/NP2kai/0148-memory-font.patch) splits the bitmap generator and the PC-98 bitmap reader at the validated pixel array. A port can define `SUPPORT_MEMORY_FONT` and declare `fontmake_memory` and `fontpc98_apply` in its headers. The latter expects a complete internal pixel buffer. External BMP files still pass through the normal header and length checks.

The in-memory path creates the bitmap only for missing 16-line banks. It uses the same JIS remapping, ANK fixes and gaiji exclusions as the file path. On allocation or font creation failure it returns the original loading mask. Callers of `makepc98bmp` can continue to request a file. The default build keeps its previous cache policy.

The [NP2A fallback typeface](../../Notices/NP2A-Dot-16.txt) and the [optional ROM preference](11-select-roms.md) are separate choices. A port reviewing the transfer alone can take the generator and reader hunks on pristine NP2kai, then adapt the final missing-bank block in `font_load`. The [table](../../Patches/NP2kai/review.md) gives the tested sequence for the complete diff.

## Differential check

Run these commands from an NP2A checkout with the pinned NP2kai submodule.

```sh
Scripts/test-font-transfer
Scripts/test-font-transfer --sanitize
```

The [runner](../../Scripts/test-font-transfer) compiles the unmodified reader and generator directly from the pinned Git blobs. It also builds the two changed files with the macro off and on. A [small test port](../../Tests/CoreBench/Font/transfer.c) supplies synthetic glyphs for two faces. No font files or firmware are required.

* Compare complete BMP files from all three builds.
* For each face try all 64 input masks. Compare the return value and all 540,672 bytes of character data after both file reads and the direct transfer. Check untouched banks and the two gaiji rows against the initial bytes.
* Count file opens during the direct transfer. Change face and verify that the glyph changes. Simulate allocation and font creation failure and check the data, mask and font lifetime.

The check covers byte transfer. To exercise the actual caller, run [Scripts/test-font](../../Scripts/test-font) with the built `np2a-headless` executable. This also checks read-only directories, the legacy cache, external ROM precedence and switching the face back on both cores.
