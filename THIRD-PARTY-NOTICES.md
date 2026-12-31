# Third-party notices

NP2A自体はMITライセンスです（`LICENSE`を参照）。NP2CoreライブラリはNP2kaiの一部をコンパイルしており、NP2kaiはgitサブモジュール`Vendor/NP2kai`として特定のリビジョンに固定されています。また、`NP2A_MIDI=0`でビルドした場合を除き、NeiroKitのNeiroCore（SoundFontシンセサイザー）もコンパイルします。NeiroKitはgitサブモジュール`Vendor/NeiroKit`として、リリース0.51.0に固定されています。PC-9801モード用のNP2Core98ライブラリは同じNP2kaiのソースをi286 CPUの構成でコンパイルしており、そのi286コア（`i286c`）には下記のNP2 developer teamのライセンス（`LICENSES/LICENSE.TXT`）が適用されます。このファイルには、NP2Aのビルドがコンパイルするサードパーティのコードのライセンスを、そのコードに限って記載しています。Package.swiftがコンパイルしないソース（`Scripts/upstream-exclusions.txt`を参照）はここでは扱っておらず、どのNP2Aのバイナリにも含まれていません。

NP2kaiのいくつかのファイルは、`Patches/NP2kai`のパッチを当てた形でコンパイルしています（コピーは`Sources/NP2Core/patched`、一覧は`Package.swift`の`NP2A-PATCHED-SOURCES`）。パッチを当てたコピーとパッチには、変更したファイルのアップストリームのライセンス（そのファイルに該当する下記の表記）がそのまま適用されます。NP2AのMITライセンスは適用されません。

以下の各ライセンスは、見出しに示したファイルから引用したものです。そのファイルはNP2kaiのツリー内に、ymfm-fixの場合は`Vendor/ymfm-fix`内に、NeiroKitの場合は`Vendor/NeiroKit`内にあります。CP932で保存されていたファイルはUTF-8に変換し、行末の空白を削除しましたが、それ以外は原文のままです。`Scripts/check-licenses`は、引用したすべての行がツリーに残っていて、内容が一致していることを確認します。

NP2Aのバイナリを配布する人は、これらの表記（fmgenをコンパイルしている場合は`Notices/fmgen`内のファイルも）を、そのバイナリとともに配布物に含めなければなりません。

別途ダウンロードできる標準音源 `FluidR3_GM_GS.sf2` の出典、著作権表示、ライセンスは [Notices/FluidR3_GM_GS.txt](Notices/FluidR3_GM_GS.txt) に記載しています。音源本体はアプリに同梱していません。

公式配布版は自動更新に[Sparkle](https://sparkle-project.org/)を使用します。配布版の `Notices/Sparkle.txt` にSparkleとその依存ライブラリのライセンス全文を収録しています。fmgenを含むローカルビルドにはSparkleを同梱しません。

NP2A itself is under the MIT licence (see `LICENSE`). The NP2Core library
compiles parts of NP2kai, pinned as the git submodule `Vendor/NP2kai`, and,
unless built with `NP2A_MIDI=0`, NeiroKit's NeiroCore (a SoundFont
synthesizer), pinned at its release 0.51.0 as the git submodule
`Vendor/NeiroKit`. The NP2Core98 library, for PC-9801 mode, compiles the
same NP2kai sources in the i286 configuration; its i286 core (`i286c`) is
covered by the NP2 developer team's licence below (`LICENSES/LICENSE.TXT`). This
file lists the licences of the third-party code that the NP2A build compiles,
and only that code: sources that Package.swift does not compile (see
`Scripts/upstream-exclusions.txt`) are not covered here and are not in any
NP2A binary.

A few NP2kai files are compiled with the changes in `Patches/NP2kai` (the
copies in `Sources/NP2Core/patched`, listed in `NP2A-PATCHED-SOURCES` in
`Package.swift`). The patched copies and the patches stay under the upstream
licence of the file they change, the notice below that covers that file;
NP2A's MIT licence does not apply to them.

Each licence below is quoted from the file named in its heading, in the NP2kai
tree, in `Vendor/ymfm-fix` or, for NeiroKit, in `Vendor/NeiroKit`. Files stored in CP932 were converted to UTF-8 and trailing spaces were
removed; the text is otherwise unchanged. `Scripts/check-licenses` checks that
every quoted line is still present and matches the tree.

Anyone who distributes an NP2A binary must reproduce these notices (and, when
fmgen is compiled, the files in `Notices/fmgen`) with it.

For the separately downloaded `FluidR3_GM_GS.sf2`, see the
[credits and licence](Notices/FluidR3_GM_GS.txt). The bank is distributed
unchanged and is not included in the application bundle.

Official releases use [Sparkle](https://sparkle-project.org/) for software
updates. The release bundle reproduces the [upstream notices](https://github.com/sparkle-project/Sparkle/blob/2.11.2/LICENSE)
in `Notices/Sparkle.txt`. Local builds, including the fmgen edition, omit Sparkle.

## NP2A Dot 16 (DotGothic16, SIL Open Font License 1.1)

NP2A の内蔵16ドットフォント「NP2A Dot 16」は、[DotGothic16](https://github.com/fontworks-fonts/DotGothic16/tree/14517183ab2f75e8bccafc5a0bff6685d268c687) を元にした改変版です。
固定幅のビットマップに変換し、和文記号の字形を選択し、半角英数字の一部を調整しました。
このフォントには [SIL Open Font License 1.1](Notices/NP2A-Dot-16.txt) が適用されます。
アプリの再配布時には著作権表示とこのライセンスを同梱してください。

Copyright 2020 The DotGothic16 Project Authors (https://github.com/fontworks-fonts/DotGothic16)

The bundled font **NP2A Dot 16** is a modified bitmap version of DotGothic16.
`Scripts/generate-dot16` rasterizes the pinned outlines to fixed cells, selects
Japanese punctuation variants and adjusts several half-width alphanumerics.
The font in `Sources/NP2Core/port/dot16.h` is licensed under the **SIL Open
Font License 1.1**. Include the copyright notice and the full licence in
[Notices/NP2A-Dot-16.txt](Notices/NP2A-Dot-16.txt) with binary redistributions.

## NP2 developer team (Neko Project II / NP2kai core)

Applies to the core sources not covered by another notice below.
From `LICENSES/LICENSE.TXT`:

```text
他のLICENSE文書で該当していないソースコードへ適用

Copyright (c) 1999-2025, NP2 developer team
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:
* Redistributions of source code must retain the above copyright notice,
  this list of conditions and the following disclaimer.
* Redistributions in binary form must reproduce the above copyright notice,
  this list of conditions and the following disclaimer in the documentation
  and/or other materials provided with the distribution.
* Neither the name of the <organization> nor the names of its contributors
  may be used to endorse or promote products derived from this software
  without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL <COPYRIGHT HOLDER> BE LIABLE FOR ANY
DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
(INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```

This licence also covers what NP2A's own port layer transcribes from NP2kai's
Windows frontend, which has no licence header of its own:
`Sources/NP2Core/port/np2a_cpu_presets.c` holds the CPU types of
`windows/dialog/d_config.cpp` (`s_cputype`, `SetCpuTypeIndex()` and
`GetCpuTypeIndex()`) with their names from `windows/resources/1252/np2.rc`,
and the setting table in `Sources/NP2Core/port/np2a_ini.c` takes value ranges
and choices from `windows/ini.cpp` and the dialogs in `windows/dialog/`.
`Sources/NP2Kit/Library/MachineSettings.swift` likewise offers the memory
sizes of the Memory menu (`windows/menu.cpp`) and the clock multipliers
(`s_mulval`) and sample rates (`s_nSamplingRate`) of
`windows/dialog/d_config.cpp`.
`Sources/NP2Kit/Library/BoardOptions.swift` transcribes the jumper, DIP
switch and option encodings of the sound board, MIDI board and serial board
dialogs (`windows/dialog/d_sound.cpp`, `windows/dialog/d_mpu98.cpp` and
`windows/dialog/d_serial.cpp`), with their Defaults buttons' values.
`App/macOS/Settings/DisplayPane.swift` lists the window accelerator boards of
`s_type` in `windows/dialog/d_wab.cpp`, named as in
`windows/resources/1252/np2.rc` (the board IDs are those of
`wab/cirrus_vga_extern.h`, under its own notice below), and follows the
`VRAMwait` byte layout of `windows/dialog/d_screen.cpp`;
`App/macOS/Settings/MachinePane.swift` lists the PCI chipsets of `s_type` in
`windows/dialog/d_pci.cpp`, and `MachineSettings.swift` the IDE unit types of
`s_type` in `windows/dialog/d_ide.cpp`.
`App/macOS/Settings/SoundPane.swift` offers the values of the Mixer page's
Defaults 1 and Defaults 2 buttons (`windows/dialog/d_sound.cpp`),
`Sources/NP2Kit/Input/KeyMapping.swift` the key codes of `f12keys`
(`windows/winkbd.cpp`), and `Sources/NP2Kit/Input/KeyboardController.swift`
the keys of Send Ctrl+Alt+Del (`windows/np2.cpp`). `Docs/settings-map.tsv`
and `Docs/menu-map.tsv` name the ini keys, menus and menu commands of the
Windows frontend (`windows/ini.cpp` and the resource scripts in
`windows/resources/`).

The same licence covers what NP2A transcribes from core sources that have no
licence header of their own: `Sources/NP2Core/port/np2a_facade.c` holds the
CS4231 playback-rate tables of `sound/cs4231c.c` (the crystals and the
dividers), and `Sources/NP2Kit/Library/BoardResources.swift` the I/O ports,
interrupts and DMA channels that `sound/fmboard.c` and the board sources in
`cbus/` give each board.

## AZO (NP2kai)

From `LICENSE` at the root of the NP2kai tree:

```text
MIT License

Copyright (c) 2017 AZO

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## NONAKA Kimihiro (i386c IA-32 core)

From `LICENSES/LICENSE-I386C.TXT`:

```text
/i386c以下に適用。ただし、以下を除く
/i386c/ia32/instructions/fpu
/i386c/ia32/instructions/mmx
/i386c/ia32/instructions/sse
/i386c/ia32/instructions/sse2
/i386c/ia32/instructions/sse3
/i386c/ia32/instructions/ssse3
/i386c/ia32/instructions/sse4
/i386c/ia32/instructions/sse4a

Copyright (c) 2003 NONAKA Kimihiro
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions
are met:
1. Redistributions of source code must retain the above copyright
   notice, this list of conditions and the following disclaimer.
2. Redistributions in binary form must reproduce the above copyright
   notice, this list of conditions and the following disclaimer in the
   documentation and/or other materials provided with the distribution.

THIS SOFTWARE IS PROVIDED BY THE AUTHOR ``AS IS'' AND ANY EXPRESS OR
IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES
OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR ANY DIRECT, INDIRECT,
INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT
NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```

From `LICENSES/LICENSE-I386C-FPU.TXT` (of that directory NP2A compiles
`fpdummy.c` and `fpemul_softfloat3.cpp`, besides the SoftFloat 3 sources):

```text
--------------------------------------
/i386c/ia32/instructions/fpu/fp.h
/i386c/ia32/instructions/fpu/fpdummy.c
/i386c/ia32/instructions/fpu/fpemul.c
/i386c/ia32/instructions/fpu/fpumem.h

Copyright (c) 2003 NONAKA Kimihiro
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions
are met:
1. Redistributions of source code must retain the above copyright
   notice, this list of conditions and the following disclaimer.
2. Redistributions in binary form must reproduce the above copyright
   notice, this list of conditions and the following disclaimer in the
   documentation and/or other materials provided with the distribution.

THIS SOFTWARE IS PROVIDED BY THE AUTHOR ``AS IS'' AND ANY EXPRESS OR
IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES
OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR ANY DIRECT, INDIRECT,
INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT
NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

--------------------------------------
/i386c/ia32/instructions/fpu/fpemul_softfloat.c
/i386c/ia32/instructions/fpu/fpemul_softfloat3.c

Copyright (c) 2012 NONAKA Kimihiro
Copyright (c) 2018-2025 SimK
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions
are met:
1. Redistributions of source code must retain the above copyright
   notice, this list of conditions and the following disclaimer.
2. Redistributions in binary form must reproduce the above copyright
   notice, this list of conditions and the following disclaimer in the
   documentation and/or other materials provided with the distribution.

THIS SOFTWARE IS PROVIDED BY THE AUTHOR ``AS IS'' AND ANY EXPRESS OR
IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES
OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR ANY DIRECT, INDIRECT,
INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT
NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```

## SimK and Gocaine Project (MMX/SSE instruction sets)

From `LICENSES/LICENSE-I386C-SIMD.TXT`. The sources in
`i386c/ia32/instructions/ssse3` and `i386c/ia32/instructions/sse4` carry the
same "Copyright (c) 2024 Gocaine Project" notice in their headers.

```text
--------------------------------------
/i386c/ia32/instructions/mmx
/i386c/ia32/instructions/sse
/i386c/ia32/instructions/sse2
/i386c/ia32/instructions/sse3
/i386c/ia32/instructions/sse4a

Copyright (c) 2018-2024 SimK
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions
are met:
1. Redistributions of source code must retain the above copyright
   notice, this list of conditions and the following disclaimer.
2. Redistributions in binary form must reproduce the above copyright
   notice, this list of conditions and the following disclaimer in the
   documentation and/or other materials provided with the distribution.

THIS SOFTWARE IS PROVIDED BY THE AUTHOR ``AS IS'' AND ANY EXPRESS OR
IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES
OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR ANY DIRECT, INDIRECT,
INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT
NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

--------------------------------------
/i386c/ia32/instructions/ssse3
/i386c/ia32/instructions/sse4

Copyright (c) 2024 Gocaine Project
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions
are met:
1. Redistributions of source code must retain the above copyright
   notice, this list of conditions and the following disclaimer.
2. Redistributions in binary form must reproduce the above copyright
   notice, this list of conditions and the following disclaimer in the
   documentation and/or other materials provided with the distribution.

THIS SOFTWARE IS PROVIDED BY THE AUTHOR ``AS IS'' AND ANY EXPRESS OR
IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES
OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR ANY DIRECT, INDIRECT,
INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT
NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```

## Berkeley SoftFloat Release 3e (FPU, SUPPORT_FPU_SOFTFLOAT3)

From `LICENSES/softfloat3/COPYING.txt`:

```text
License for Berkeley SoftFloat Release 3e

John R. Hauser
2018 January 20

The following applies to the whole of SoftFloat Release 3e as well as to
each source file individually.

Copyright 2011, 2012, 2013, 2014, 2015, 2016, 2017, 2018 The Regents of the
University of California.  All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:

 1. Redistributions of source code must retain the above copyright notice,
    this list of conditions, and the following disclaimer.

 2. Redistributions in binary form must reproduce the above copyright
    notice, this list of conditions, and the following disclaimer in the
    documentation and/or other materials provided with the distribution.

 3. Neither the name of the University nor the names of its contributors
    may be used to endorse or promote products derived from this software
    without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE REGENTS AND CONTRIBUTORS "AS IS", AND ANY
EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE, ARE
DISCLAIMED.  IN NO EVENT SHALL THE REGENTS OR CONTRIBUTORS BE LIABLE FOR ANY
DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
(INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```

## ymfm-fix (OPN family and OPL3, BSD-3-Clause)

NP2A uses [madscient/ymfm-fix](https://github.com/madscient/ymfm-fix)
in `Vendor/ymfm-fix` for FM and SSG synthesis, including the YMF262.
The original licence is also in `Notices/ymfm-fix.txt`.

```
BSD 3-Clause License

Copyright (c) 2021, Aaron Giles
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:

1. Redistributions of source code must retain the above copyright notice, this
   list of conditions and the following disclaimer.

2. Redistributions in binary form must reproduce the above copyright notice,
   this list of conditions and the following disclaimer in the documentation
   and/or other materials provided with the distribution.

3. Neither the name of the copyright holder nor the names of its
   contributors may be used to endorse or promote products derived from
   this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE
FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```

NP2A also uses the NP2Kai adapters in `sound/mamebsd`. From
`LICENSES/mamebsd/LICENSE-MAME-BSD.TXT`:

```text
--------------------------------------
/sound/mamebsd, /sound/mamebsdsub以下に適用

プリプロセッサ USE_MAME_BSDを定義しない場合は除外

BSD 3-Clause License

Copyright (c) 2021, Aaron Giles
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:

1. Redistributions of source code must retain the above copyright notice, this
   list of conditions and the following disclaimer.

2. Redistributions in binary form must reproduce the above copyright notice,
   this list of conditions and the following disclaimer in the documentation
   and/or other materials provided with the distribution.

3. Neither the name of the copyright holder nor the names of its
   contributors may be used to endorse or promote products derived from
   this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE
FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```

## QEMU Cirrus CLGD 54xx VGA emulator (SUPPORT_CL_GD5430)

From `LICENSES/LICENSE-GD54XX.TXT`:

```text
--------------------------------------
/wab/cirrus_vga.c
/wab/cirrus_vga.h
/wab/cirrus_vga_extern.h
/wab/cirrus_vga_rop.h
/wab/cirrus_vga_rop2.h
/wab/vga_int.h

QEMU Cirrus CLGD 54xx VGA Emulator.

Copyright (c) 2004 Fabrice Bellard
Copyright (c) 2004 Makoto Suzuki (suzu)

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL
THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
THE SOFTWARE.
```

## msonrm (LIO GCIRCLE outline calculation)

From `LICENSES/LICENSE-LIO.TXT`:

```text
LIO GCIRCLE（lio/gcircle.c）のうち、円、楕円および円弧、楕円弧の輪郭計算部分について適用
参照元：https://github.com/msonrm/quubee

MIT License

Copyright (c) 2026 msonrm

QuuBee 独自のソースコード（msonrm 著作の部分。`native/` の `bridge`・`dos_loader`・
`dos_int21`・`qb_*`、`web/player/`、`web/index.html`、`tools/`、`emscripten/`、`docs/` 等。
第三者由来のファイル／`core/np2kai` サブモジュールを除く）は **MIT ライセンス**で利用できる。
本ファイルはその全文である。配布バイナリ全体は GPL 部品を含まない寛容ライセンスの集合体であり、
その内訳・各部品の全文の所在はリポジトリ直下の `LICENSE` と `CREDITS.md` を参照のこと。

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## lpproj and SimK (VirtualPC VHD support, SUPPORT_VPCVHD)

The header of `fdd/hdd_vhd.h`, which is compiled through `fdd/sxsihdd.c`:

```text
/*
    VirtualPC VHD image support
    fixed and dynamically expanding disk images

    author: lpproj, SimK (dynamic VHD support)
    license: same as xnp2 (under the 2-clause BSD)
*/
```

The NP2kai tree has no separate licence file for this code.

## fmgen by cisc (FM sound generator, optional, NP2A_FMGEN=1)

Only the optional build compiles `sound/fmgen`. Its licence is the Japanese text in
`fmgen_readme.txt`, which must be distributed without any modification; NP2A
ships it byte for byte as `Notices/fmgen/fmgen_readme.txt`, together with
NP2kai's notes on its changes to fmgen (`Notices/fmgen/fmgen_readme_kai.txt`
and `Notices/fmgen/fmgen_readme_np21w.txt`). The Japanese text is
authoritative. Among other conditions, it allows distribution only as free
software and requires the author's prior consent for use in commercial software.

NP2A changes to FM Sound Generator, Copyright (C) by cisc 1998, 2003,
are documented in `Notices/fmgen/NP2A.txt`. When the envelope alone
guarantees silence, four operator functions omit the sample table lookups.
In PSG Sound Implementation, Copyright (C) cisc 1997, 1999, NP2A
initialises the counters, restores the saved envelope shape and copies
only the three levels. The default build contains no fmgen code.

## shunnag (NeiroKit, compiled unless NP2A_MIDI=0)

The default build compiles the NeiroCore product (the C interface and the
Swift NeiroEngine) from the git submodule `Vendor/NeiroKit` (release 0.51.0).
It synthesizes the emulated MIDI boards' output. np2a-headless and the tests
also link its NeiroTestSupport library (a generated test SoundFont), under the
same licence; the app does not. Builds made with `NP2A_MIDI=0` compile none
of it. From `Vendor/NeiroKit/LICENSE`:

```text
MIT License

Copyright (c) 2026 shunnag

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```
