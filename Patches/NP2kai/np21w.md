# NP21/W の更新を NP2kai に先行して取り込む

[パッチの一覧](README.md) · [適用順と再現条件](review.md) · [更新手順](../../Docs/ja/maintenance.md)

ビルドの基点は引き続き `Vendor/NP2kai` の固定コミットです。[NP21/W の更新履歴](https://simk98.github.io/np21w/version.html)
と[配布ソース](https://simk98.github.io/np21w/download.html)から必要な動作だけを選びます。
NP2kai が同じ修正を取り込んだら、重複する差分だけを外せる単位に分けておきます。
[バージョン番号](../../App/Version.xcconfig)の `NP21W_REVISION` は Kai が統合した版を示します。個別の先行移植だけでは更新しません。

## 先に直すとき

1. 版、配布物、変更箇所、利用条件を確認します。同名の内部 ZIP があるため内容をハッシュで区別します。
   修正前の Kai で不具合が出る入力と、変えてはいけない動作の両方を試験にします。
2. そのまま移せる修正と、共通の症状を Kai 向けに直す場合を区別します。1 件を 1 パッチにし、
   由来をヘッダーに、先に当てるパッチと試験条件を [review.md](review.md) に記録します。
   追加の修正は別番号にします。共通コアの差分は RS の機能から独立させます。
3. 下の表に、**同じ機能を実装できる別の場所**と検査スクリプトを追加します。
   変更ファイルはパッチから読み取ります。追加欄には固定中の Kai にあるパスを指定します。
   NP21/W への提案用差分や Windows 専用のドライバは、Kai 用の適用列に入れません。

## 照合する機能

版は移植元または比較対象です。移植と記したのは 0117・0142・0144 です。
他の行では同じ領域に手が入っても、Kai 用の修正がすべて不要になるとは限りません。

| パッチ | NP21/W | 比較する動作 | 追加で確認する Kai のソース | Scripts 内の試験 |
| --- | --- | --- | --- | --- |
| [0025](0025-i286-single-step.patch) | rev108β8 | 80286 と V30 の TF 再設定。SS 読み込み直後と割り込み時の IP は別に確認 | `i286c/i286c.h` `i286c/i286c.mcr` `i286c/i286c_mn.c` `i286c/i286c_0f.c` | `test-core-patch` |
| [0095](0095-ia32-single-step.patch) | rev108β8 | IA-32 の TF、IF と反復命令の途中の停止を区別 | `i386c/ia32/cpu.h` `i386c/ia32/interface.c` | `test-core-clocks` |
| [0117](0117-ide-init.patch) | rev108β7 | 移植。IDE 初期化 8300h とドライブ別の検出を区別 | `bios/sxsibios.h` | `test-core-devices` |
| [0137](0137-atapi-read-cd.patch) | rev108β8 | READ CD の複数セクタ転送、READ CD MSF の先頭より前、ゼロ長とメディアなし | `diskimage/cddfile.c` `fdd/sxsicd.c` | `test-core-devices` |
| [0138](0138-ia32-resume-flag.patch) | rev108β8 | 例外と反復の中断時に保存する RF と再開後のフラグ | `i386c/ia32/cpu.h` `i386c/ia32/exception.h` | `test-core-clocks` |
| [0139](0139-ia32-resume-compare.patch) | rev108β8 | 0138 の関連修正。CMPS と SCAS の途中再開で比較を二重に進めない | `i386c/ia32/instructions/string_inst.c` | `test-core-clocks` |
| [0140](0140-ia32-sysenter.patch) | rev108β7 | SYSENTER と SYSEXIT の CS、SS、特権、SEP がない場合 | `i386c/ia32/instructions/system_inst.h` `i386c/ia32/cpu.h` | `test-core-clocks` |
| [0141](0141-atapi-cd-parity.patch) | rev108β8 | 0137 に追加。生セクタの P と Q を別々に壊した場合と検査無効時 | `diskimage/cddfile.c` `diskimage/cddfile.h` | `test-core-devices` |
| [0142](0142-scsi-boot-keys.patch) | rev108β7 | 移植。SCSI 単独起動時の Tab と複数の機器での待ち時間 | `bios/bios.c` | `test-core-devices` |
| [0143](0143-ia32-exec-break.patch) | rev108β8 | 実行前の停止、SS 変更直後の抑制、反復命令の再開 | `i386c/ia32/cpu.c` `i386c/ia32/cpu.h` | `test-core-clocks` |
| [0144](0144-hostdrv-dos3-create.patch) | rev108β6 | 移植。DOS 3 の作成直後の書き込みと読み取り専用で開いた場合 | `generic/hostdrv.h` | `test-core-devices` |
| [0151](0151-i286-lock-prefix.patch) | rev108β8 | 80286 の LOCK の前に付いたセグメント指定と反復指定を維持。V30 の処理と区別 | `i286c/i286c.c` `i286c/i286c.h` | `test-core-devices` |
| [0153](0153-i286-trap-boundaries.patch) | rev108β8 | 0025 に追加。80286 の SS 読み込み、次が HLT のときの IP、POPF と IRET の TF 解除 | `i286c/i286c.h` `i286c/i286c_0f.c` | `test-core-devices` |
| [0154](0154-i286-visible-flags.patch) | rev108β8 | 80286 の予約ビットを AH とスタックで照合。V30 の専用処理を保つ | `i286c/i286c.mcr` `i286c/v30patch.c` | `test-core-devices` |
| [0155](0155-v30-visible-flags.patch) | rev108β8 | 0154 に追加。V30 の AH とスタックの値を実機記録と照合。β8 では共通の SAHF と LAHF も確認 | `i286c/i286c.mcr` `i286c/i286c_mn.c` | `test-core-devices` |
| [0156](0156-i286-word-pairs.patch) | rev108β8 | BOUND、LES、LDS の符号判定と境界処理を確認。接頭辞と割り込みの変更にも注意 | `i286c/i286c_ea.c` `i286c/i286c.mcr` | `test-core-devices` |
| [0157](0157-gdc-cursor-fifo.patch) | rev108β8 | CSRR の応答長、FIFO の空きと描画マスクの読み戻し | `io/gdc.h` `io/gdc_cmd.tbl` | `test-core-devices` |
| [0158](0158-gdc-write-data.patch) | rev108β8 | WDAT の消去、バイト選択と後続の書き込み方向 | `io/gdc_cmd.tbl` `io/gdc_pset.c` | `test-core-devices` |
| [0159](0159-gdc-read-data.patch) | rev108β8 | RDAT の有効長、途中の取り消しと保存後の続き | `io/gdc.h` `io/gdc_cmd.tbl` | `test-core-devices` |
| [0160](0160-gdc-72020-wmask.patch) | rev108β8 | μPD72020 を選んだときだけ有効な WMASK、PN、WG とリセット | `io/gdc.h` `io/gdc_cmd.tbl` | `test-core-devices` |
| [0161](0161-gdc-drawing-clock.patch) | rev108β8 | 描画中を示す時間。高速設定で最大長の WDAT を検査 | `io/gdc.c` `pccore.c` | `test-core-devices` |
| [0162](0162-artic-rollover.patch) | rev108β8 | ARTIC の 307.2 kHz とクロック一周前後の端数 | `io/artic.h` | `test-core-devices` |
| [0163](0163-gdc-vsync-pulse.patch) | rev108β8 | 垂直同期の幅と IRQ2。前後の余白中の VRAM 待ちも確認 | `io/pic.c` `io/gdc.h` | `test-core-devices` |
| [0164](0164-gdc-blanking-clock.patch) | rev108β8 | 水平帰線のビット 6、2.5/5 MHz、μPD72020 の VH | `io/gdc.h` `io/gdc_sub.c` | `test-core-devices` |
| [0165](0165-boot-keyboard-event.patch) | rev108β8 | SCSI 起動時に Tab の押下と未押下を区別。0142 と垂直同期を併せて確認 | `io/serial.c` `io/pic.c` | `test-core-devices` |
| [0166](0166-i286-string-limits.patch) | rev108β8 | 80286 の REP 途中の例外で最初の接頭辞と残り回数を照合 | `i286c/i286c.h` `i286c/cpumem.c` | `test-core-vectors` |
| [0167](0167-i286-mov-immediate.patch) | rev108β8 | C6、C7 の ModR/M による汎用レジスタ選択 | `i286c/i286c.mcr` `i286c/v30patch.c` | `test-core-vectors` |
| [0168](0168-i286-word-operands.patch) | rev108β8 | 80286 のワード読み書きで FFFFh の例外と書き込み抑止 | `i286c/i286c_ea.c` `i286c/cpumem.c` | `test-core-vectors` |
| [0169](0169-i286-reserved-modrm.patch) | rev108β8 | MOV、LEA と POP で不正な指定を検出する順序 | `i286c/i286c_ea.c` `i286c/i286c.c` | `test-core-vectors` |
| [0170](0170-i286-long-immediates.patch) | rev108β8 | 80286 の 10 バイト制限。即値、変位と接頭辞の合計 | `i286c/i286c.c` `i286c/i286c_ea.c` | `test-core-vectors` |
| [0171](0171-v30-pop-memory.patch) | rev108β8 | V30 の POP と 8F のレジスタ選択、SP の順序 | `i286c/v30patch.c` | `test-core-vectors` |
| [0172](0172-i286-group3-word-limits.patch) | rev108β8 | F7 のワード境界例外が除算例外に先立つこと | `i286c/i286c_ea.c` `i286c/i286c_mn.c` | `test-core-vectors` |
| [0173](0173-i286-wide-arithmetic.patch) | rev108β8 | 符号付き最小値と −1、V30 と 80286 で異なる商の範囲 | `i286c/i286c.mcr` | `test-core-vectors` |
| [0174](0174-i286-product-flags.patch) | rev108β8 | 積の上位と即値付き乗算の FLAGS を実機記録と照合 | `i286c/i286c.mcr` | `test-core-vectors` |
| [0175](0175-i286-divide-restart.patch) | rev108β8 | 80286 の除算の中間フラグと例外時の復帰位置 | `i286c/i286c.c` `i286c/i286c.mcr` | `test-core-vectors` |
| [0176](0176-i286-ascii-adjust.patch) | rev108β8 | AAM と AAD の基数と状態語を CPU 別に検査 | `i286c/i286c_f6.c` | `test-core-vectors` |
| [0177](0177-v30-arithmetic-flags.patch) | rev108β8 | V30 の乗除算で例外発生時も含めた PSW を比較 | `i286c/i286c.mcr` | `test-core-vectors` |
| [0178](0178-tms3631-signed-level.patch) | rev108β8 | TMS3631 の 16 種のマスクと全音量。負の値に対する整数演算も確認 | `sound/tms3631.h` `sound/tms3631g.c` | `test-core-devices` |
| [0179](0179-ia32-x87-constant-loads.patch) | rev108β8 | 定数の丸め 4 方向。β8 は表で選択。仮数の下位と PE を比較 | `i386c/ia32/cpu.h` | `test-core-x87-ops` |
| [0180](0180-ia32-x87-integer-stores.patch) | rev108β8 | FISTTP の丸め方向は β8 と一致。C1、例外と書き込み後の設定を確認 | `i386c/ia32/instructions/fpu/softfloat3/extF80_to_i64.c` | `test-core-x87-ops` |
| [0181](0181-ia32-x87-packed-bcd.patch) | rev108β8 | β8 も制御語を使用。負のゼロと 18 桁を超えたときの例外と書き込みを確認 | `i386c/ia32/instructions/fpu/fpumem.h` | `test-core-x87-ops` |
| [0182](0182-ia32-x87-value-classes.patch) | rev108β8 | FXAM の非正規化数は β8 にもあり。非対応形式と保存タグを確認 | `i386c/ia32/cpu.h` | `test-core-x87-ops` |
| [0183](0183-ia32-x87-compare-flags.patch) | rev108β8 | 静かな非数とシグナリング非数、例外時の TOP、FCOMI 後の OF と SF を比較 | `i386c/ia32/cpu.h` | `test-core-x87-ops` |
| [0184](0184-ia32-x87-partial-remainder.patch) | rev108β8 | β8 も部分剰余に対応。商の偶数丸め、64 ビットの境界、PE と C2 を確認 | `i386c/ia32/instructions/fpu/softfloat3/extF80_rem.c` | `test-core-x87-ops` |
| [0185](0185-ia32-x87-scale-exponent.patch) | rev108β8 | β8 も指数を整数化。非正規化数、例外時の補正と仮数の下位を照合 | `i386c/ia32/cpu.h` | `test-core-x87-ops` |
| [0186](0186-ia32-x87-extract-exponent.patch) | rev108β8 | β8 の符号付きゼロに加え、非正規化数の正規化と 2 レジスタの例外結果を確認 | `i386c/ia32/cpu.h` | `test-core-x87-ops` |
| [0187](0187-ia32-x87-real-stores.patch) | rev108β8 | FST と FSTP の丸め、例外時の書き込み抑止、元のレジスタを照合 | `i386c/ia32/instructions/fpu.c` | `test-core-x87-ops` |
| [0189](0189-ia32-unsigned-cpu-masks.patch) | rev108β8 | CPU 機能と CR0 の最上位ビット。β8 でも符号付きの左シフトを使用 | `pccore.c` | `test-core-devices` |
| [0190](0190-ia32-bios-page-status.patch) | rev108β8 | BIOS 転送で初回書き込み後の A と D が残るか確認 | `i386c/ia32/paging.c` | `test-core-devices` |
| [0191](0191-ia32-bios-text-writes.patch) | rev108β8 | 文字への一括転送で描画通知と属性・メモリスイッチの保護を確認 | `mem/memtram.c` | `test-core-devices` |
| [0193](0193-gdc-figure-defaults.patch) | rev108β8 | 未実行の描画指定に続けて方向だけを指定したときの初期値 | `io/gdc_cmd.tbl` | `test-core-devices` |
| [0194](0194-gdc-line-steps.patch) | rev108β8 | 斜線を短縮したときの傾き、最終点の次の EAD と MASK、プレーン境界 | `io/gdc_pset.c` `bios/bios18.c` | `test-core-devices` |
| [0195](0195-gdc-charger-planes.patch) | rev108β8 | GDC 描画時の 7Ch の保護、拡張機能を選んだままチャージャを切ったとき、複数ビットの一括書き込み | `io/crtc.c` `io/egc.c` `mem/memegc.c` `mem/memvram.c` | `test-core-devices` |
| [0196](0196-egc-mode-gate.patch) | rev108β8 | 拡張モードの切り替え禁止中の 04h・05h、解除後の再指定と 09A0h の読み戻し | `bios/bios18.c` `io/egc.c` | `test-core-devices` |
| [0197](0197-gdc-rectangle-path.patch) | rev108β8 | 行幅、回転マスクと XOR の四隅を含む矩形描画 | `io/gdc_pset.c` `bios/bios18.c` | `test-core-devices` |
| [0198](0198-gdc-arc-radius.patch) | rev108β8 | D=半径−1、DM、DC による円弧の終端と次の EAD | `io/gdc_pset.c` `bios/bios18.c` | `test-core-devices` |
| [0199](0199-gdc-character-fill.patch) | rev108β8 | GCHRD の背景の置換、傾斜、拡大、奇数行の後の位置 | `io/gdc_pset.c` `bios/bios18.c` | `test-core-devices` |
| [0200](0200-gdc-tile-words.patch) | rev108β8 | 横置き文字の端のマスク、左右反転、全倍率とプレーンのまたぎ | `io/gdc_pset.c` | `test-core-devices` |
| [0201](0201-gdc-figure-bits.patch) | rev108β8 | 単一ビットの MASK で枠と円弧を描くときの番地、待ち時間 | `io/gdc_pset.c` | `test-core-devices` |
| [0202](0202-bios-disk-verify.patch) | rev108β8 | 固定ディスクの VERIFY。媒体なし、末尾、読取失敗を返すか | `bios/bios1b.c` `fdd/sxsi.c` | `test-core-devices` |
| [0203](0203-bios-disk-read-retry.patch) | rev108β8 | AH=06h と 26h の区別。0202 と共通の再試行処理 | `bios/bios1b.c` `fdd/sxsi.c` | `test-core-devices` |
| [0204](0204-bios-disk-addresses.patch) | rev108β8 | IDE の変換範囲と SCSI の直接指定、33 セクタの容量 | `cbus/ideio.c` | `test-core-devices` |
| [0205](0205-bios-scsi-sense-heads.patch) | rev108β8 | 16 ヘッドと拡張シリンダの重なり、AH=24h による設定 | `fdd/newdisk.c` | `test-core-devices` |
| [0206](0206-disk-image-transfer-range.patch) | rev108β8 | 画像末尾をまたぐ複数セクタと固定 VHD の末尾の保護 | `cbus/scsiio.c` `fdd/hdd_vhd.h` | `test-core-devices` |
| [0207](0207-disk-image-geometry.patch) | rev108β8 | CHS の検査順、HDI と NHD のヘッダ長、セクタ長の表現範囲 | `fdd/sxsihdd.h` `fdd/newdisk.c` | `test-core-devices` |
| [0208](0208-gdc-reset-parameters.patch) | rev108β8 | RESET の受信順、同期パラメータ、表示状態と描画待ちの解除 | `io/gdc_cmd.tbl` `io/gdc_cmd.h` | `test-core-devices` |
| [0209](0209-gdc-input-fifo.patch) | rev108β8 | 16 バイトで満杯となる書き込み FIFO と旧保存状態の受け入れ | `io/gdc.h` | `test-core-devices` |
| [0210](0210-gdc-drawing-pitch.patch) | rev108β8 | PH ビットを含む描画時の行幅とプレーン境界 | `io/gdc.c` `io/gdc_pset.c` | `test-core-devices` |
| [0211](0211-gdc-display-pitch.patch) | rev108β8 | 行幅の単位換算、文字とグラフィックのそれぞれの行送り | `vram/dispsync.c` `io/gdc.c` | `test-core-devices` |
| [0212](0212-gdc-master-pitch-redraw.patch) | rev108β8 | 文字側の行幅変更時の画面更新と同じ値の再設定 | `io/gdc.c` `pccore.c` | `test-core-devices` |
| [0213](0213-text-wide-underline.patch) | rev108β8 | 倍幅文字の最終列の下線色。フレーム描画と走査線描画を個別に確認 | `vram/maketext.h` | `test-core-devices` |
| [0214](0214-text-cursor-shape.patch) | rev108β8 | 点滅しないカーソルの開始行・最終行変更と該当セルの再描画 | `io/gdc_cmd.tbl` `vram/maketext.c` `pccore.c` | `test-core-devices` |
| [0215](0215-bios-floppy-padding.patch) | rev108β8 | 最後の短い書き込みでセクタの末尾を 0 で埋めるか | `diskimage/fd/fdd_xdf.c` `diskimage/fd/fdd_d88.c` | `test-core-devices` |
| [0216](0216-bios-floppy-result-id.patch) | rev108β8 | 最終セクタの CHRN と転送したヘッド、転送不足時の 30h | `io/fdc.c` `io/fdc.h` | `test-core-devices` |
| [0217](0217-bios-floppy-mode-bits.patch) | rev108β8 | 0Eh・8Eh の 4 台分の指定と SENSE。未挿入のまま設定も確認 | `bios/biosmem.h` `io/fdc.c` | `test-core-devices` |
| [0218](0218-bios-floppy-id-wrap.patch) | rev108β8 | READ ID の一周後のヘッドとシリンダ。FDC 直接操作と区別 | `diskimage/fddfile.c` `io/fdc.c` | `test-core-devices` |
| [0219](0219-bios-floppy-request-eot.patch) | rev108β8 | 前の操作に由来する EOT と BIOS の 1 セクタ転送 | `diskimage/fd/fdd_xdf.c` `diskimage/fd/fdd_dcp.c` | `test-core-devices` |
| [0220](0220-gdc-attribute-splits.patch) | rev108β8 | 走査線の反復中の領域境界、上下の表示位置差と領域別 IM | `vram/makegrph.c` `vram/dispsync.c` | `test-core-devices` |
| [0221](0221-gdc-text-mode-redraw.patch) | rev108β8 | ポート 68h の桁数、縦線と簡易グラフィックの切替 | `vram/maketext.c` `pccore.c` | `test-core-devices` |
| [0222](0222-gdc-attribute-pages.patch) | rev108β8 | 裏画面の属性更新、モノクロ合成に使うパレットの変更 | `vram/maketgrp.c` `mem/memtram.c` | `test-core-devices` |
| [0223](0223-gdc-text-output-mix.patch) | rev108β8 | 文字面の停止・再開・初期化とグラフィックの合成方法 | `vram/palettes.c` `pccore.c` | `test-core-devices` |
| [0224](0224-i286-shift-results.patch) | rev108β8 | 286 と V30 のシフト回数、1 周後のキャリーと最終ビットの OF。V30 専用テーブルが使われる構成も区別 | `i286c/i286c_sf.mcr` `i286c/v30patch.c` `i286c/i286c_mn.c` | `test-core-vectors` |
| [0225](0225-i286-shift-cycles.patch) | rev108β8 | C0、C1、D2、D3 の実行時間に加える回数。V30 も共通経路を使う場合に注意 | `i286c/v30patch.c` `i286c/i286c_sf.mcr` | `test-core-devices` |
| [0227](0227-gdc-vsync-irq-edge.patch) | rev108β8 | `GDC_VSYNC_IRQ_ON_FALL` と実行中の切り替え。再許可とパルス内での復元を含める | `io/gdc.h` `io/gdc.c` | `test-core-devices` |
| [0228](0228-gdc-restore-clock.patch) | rev108β8 | SYNC 変更中の保存・復元で走査中のクロックを保つ | `io/gdc.h` `statsave.c` `pccore.c` | `test-core-devices` |
| [0229](0229-gdc-raster-edge.patch) | rev108β8 | 同期の境界と同じクロックでの読み取り。フレームイベントの有無と VH を区別 | `nevent.c` `i386c/ia32/instructions/data_trans.c` | `test-core-devices` |

β6 の変更は β8 のソースと照合しました。今回比較した `np21w-src-rev108-scanlines-v2.zip` の SHA-256 は
β7 が `c47f566fc6f70ccfb5b9317a2a4f363c8b4d9fe44dde23e3303c8ccdc1a3b482`、
β8 が `59fa63ce755474d18d5c6b0f0e49e14ff99c1a6a489eb2b986ca85e82e0f78b1` です。
たとえば β8 の CD 検査は `diskimage/cddfile.c` にもあります。0141 の変更先は
`cbus/atapicmd.c` だけなので、パッチが適用できても両方で検査していないか確認します。

0153 は β8 の 80286 の停止条件を参考に、Kai のディスパッチに合わせた変更です。
[再現手順と移植上の注意](../../Docs/upstream-reports/16-i286-trap-boundaries.md)を用意しています。
0025 は V30 の再設定も含みます。Kai が 80286 側だけを変更したら 0025 を丸ごと削除せず、
V30 の動作を確認して必要な差分を残します。

0154 は [FLAGS の保存値](../../Docs/upstream-reports/17-i286-visible-flags.md)を直す独立したパッチです。
β8 は共通マクロで、Kai 向けの差分では C の呼び出し側で値を整えています。
Kai がマクロだけを変更した場合も、割り込みで積む値まで確認します。

0155 は [V30 の実機記録](../../Docs/upstream-reports/18-v30-visible-flags.md)を基にした修正です。
β8 は V30 の SAHF と LAHF を共通の命令表から呼び出し、Kai は専用の関数を使います。
Kai が 0154 相当を取り込んだときは、残る V30 の処理を新しい実装に合わせて見直します。

0179～0187 は [x87 の再現例](../../Docs/upstream-reports/22-x87-instructions.md)で照合します。β8 の丸めと部分剰余には重なる処理があります。Kai が別の方法で実装したときも、結果の下位ビット、状態語、例外時の書き込みとスタックを比較します。

0202～0207 は [固定ディスクの再現手順](../../Docs/upstream-reports/26-fixed-disk.md) で確認します。β8 でも VERIFY は成功を返すだけです。Kai が読み取りを実装した場合は、再試行の指定とバッファの保持も確認します。

### 新しい NP21/W が出たら

配布物の中にあるソース ZIP を版ごとに別の名前で保存し、次のように比較します。
ファイルをディスクに展開したり実行したりせず、版ごとの先頭ディレクトリ名を除いて内容を照合します。

```sh
Scripts/review-np21w --sources rev108b7.zip rev108b8.zip
```

最初の 2 行で入力の SHA-256 を確認します。追加（A）、削除（D）、変更（M）を一覧にした後、
上の表と共通するパスを表示します。たとえば β7 から β8 は 1,851 から 1,852 ファイルになり、
合計 54 ファイルに差がありました。変更一覧には表にない機能も含めています。
同じパスの変更が Kai にも必要かは実装を確認し、パスが異なる移植や新機能は一覧から探します。
この例では表の 83 件中 44 件が候補です。0140 はヘッダーの変更で候補に入ります。SYSENTER の変更が新たに 1 件あるという意味ではありません。

## Kai に入ったと仮定して先に試す

修正を入れる時点で、将来その差分だけが先に Kai に入っても、残りの差分を適用できるか試します。
手元の作業ツリーを変えず、固定した Kai に指定パッチだけを番号順に適用し、そこへ残りを順番に当てます。
通常の順で適用した結果と、対象ファイルがバイト単位で一致するか確認します。

```sh
Scripts/review-np21w --simulate 0117 0142 0144
Scripts/review-np21w --simulate 0117 0142 0165 0202 0203 0204 0205 0206 0207
Scripts/review-np21w --simulate 0025
Scripts/review-np21w --simulate 0025 0153
Scripts/review-np21w --simulate 0154
Scripts/review-np21w --simulate 0025 0153 0154
Scripts/review-np21w --simulate 0154 0155
Scripts/review-np21w --simulate 0025 0153 0154 0155
Scripts/review-np21w --simulate 0151
Scripts/review-np21w --simulate 0156
Scripts/review-np21w --simulate 0025 0151 0153 0154 0155 0156
Scripts/review-np21w --simulate 0166 0167 0168 0169 0170 0171
Scripts/review-np21w --simulate 0163 0227
Scripts/review-np21w --simulate 0163 0164 0227 0228 0229
Scripts/review-np21w --simulate 0224 0225
Scripts/review-np21w --simulate 0025 0151 0153 0154 0155 0156 0166 0167 0168 0169 0170 0171 0172 0173 0174 0175 0176 0177
Scripts/review-np21w --simulate 0117 0142 0144 0157 0158 0159 0160 0161 0162 0163 0164 0165 0193 0194 0195 0196 0197 0198 0199 0200 0201 0208 0209 0210 0211 0212 0213 0214 0215 0216 0217 0218 0219 0220 0221 0222 0223
Scripts/review-np21w --simulate 0179 0180 0181 0182 0183 0184 0185 0186 0187
Scripts/review-np21w --simulate 0189 0190 0191
```

0156 を先に当てると、0047 が 83h と同じ変数宣言を持つ 81h に誤って適用されました。
0047 の照合範囲に関数名 `_calc_ea16_i8` を含め、行番号が動いても適用先を区別します。
0170 が先に入ると ModR/M 読み取り直後に命令長の検査が追加されます。0047 の照合は読み取りまでにとどめ、両方の順で生成される C ソースが同じことを確認します。
0067 でも 80 ビット転送の変更箇所の前後だけを照合し、0187 による隣の単精度・倍精度変換の変更に依存しないようにしています。

表の番号をすべてまとめて指定できるとは限りません。たとえば 0140 は表の外の 0092 などを前提とします。前提を満たさない組み合わせは適用失敗として扱います。

0153 では、関数の追加位置が 0012 の適用箇所と重なると、通常の順で成功しても
0025 と 0153 を先に当てる試験で失敗しました。追加位置を変えた後はどちらの順でも同じ結果になります。
0153 単独の指定は前提の 0025 がなく失敗します。先に[適用順](review.md)を確認してください。

この試験は同じ変更がそのまま入ると仮定しています。実際に Kai が別の実装を採用したときは
次の手順で候補のコミットを指定し、ソースと動作の両方を確認します。

## Kai の更新候補を試すとき

[更新スクリプト](../../Scripts/bump-upstream) の試行で、対象のパッチ、変更されたファイル、試験名を確認します。
候補をすでに取得していれば [照合だけ](../../Scripts/review-np21w) も実行できます。以下の `candidate` は
`Vendor/NP2kai` にあるコミットです。比較元は NP2A の HEAD が固定する Kai です。

```sh
candidate=$(git -C Vendor/NP2kai rev-parse origin/wx_alpha)
Scripts/review-np21w "$candidate"
Scripts/bump-upstream --ref "$candidate" --no-fetch
```

- 一覧は手動で確認する候補です。関連ファイルの別の変更でも表示されます。別名の新規ファイルや
  ビルド条件だけで実現した変更を網羅できないため、履歴と設定の差分も読みます。
- `upstream has it` は逆向きに当たる場合です。同じ動作を別のコードで実装した場合は
  `conflict` にも `applies` にもなります。どの場合も自動ではパッチを外しません。

たとえば Kai が IDE 初期化と SCSI 起動だけを取り込んだときは、次のように仮に外せます。

```sh
Scripts/review-np21w "$candidate" --without 0117 0142
```

一時フォルダで、旧 Kai に全パッチを適用した結果と、新 Kai に指定分を除いて適用した結果を照合します。
全パッチの対象と表の追加ファイルを改行ごと比べます。別の有用な変更でも差が出ます。
不一致の場合は該当ファイルを確認し、適用に失敗したら依存する差分を分け直します。
一致しても別ファイルや実行時の同等性は保証しません。サブモジュールや作業ツリーは書き換えません。

0163 を外すときは、[0227](0227-gdc-vsync-irq-edge.md) が使う同期の開始と終了の処理を新しい実装に合わせます。
[実機調査](https://simk98.github.io/np21w/docs/vsync.html)の両方の位置に対応するため、
rev108β8 の `pccore.c` は `GDC_VSYNC_IRQ_ON_FALL` で `screenvsyncrise` と
`screenvsyncfall` のどちらが IRQ2 を出すかをビルド時に決めます。標準は前者です。
NP2A の `VSIRQEND` は実行中に変更できるため、取り込み時はその分岐をパルスごとの判定に置き換えます。
両方の経路で IRQ2 を要求しないよう、同期中に 64h で再許可した場合も確認します。

0164 を外す場合は [0228](../../Docs/upstream-reports/33-gdc-restore-clock.md) の復元条件を再確認します。
rev108β8 でも `statsave.c` で I/O を再接続し、`io/gdc.c` の `gdc_bind` がクロックを計算します。
イベントの分け方が異なるため、まず同じ表示幅変更で保存前後の水平帰線を比較します。

[0229](../../Docs/upstream-reports/34-gdc-raster-edge.md) は、コールバックを呼ぶ前の IN 命令でも、
呼んだ後の同じクロックと同じ値を返すための変更です。
rev108β8 の `gdc_getvsyncstatus` はイベントの時刻を過ぎた場合に補正します。
取り込み時は、時刻が等しい場合と1クロック過ぎた場合を別々に試し、
イベントがない場合の戻り値 `-1` と区別します。

最後に別の統合作業ツリーで重複だけを外し、残す機能の差分を作り直します。
[廃止手順](README.md#上流更新と廃止) に従い、番号を再利用せず、取り込み先のコミットと試験結果を記録します。
表・適用順・関連するテストを見直し、両 CPU コアと RS 有効・無効で確認します。修正を再発させないために試験は残します。
[照合スクリプトの試験](../../Scripts/test-np21w-review) は合成した Kai の履歴で、全体と一部の取り込み、関連ファイルだけの変更、改名、未コミットの編集を確認します。
0025 の `test-core-patch` は [SDL3 の再現手順](../../Docs/upstream-reports/9-i286-single-step.md#verification)の引数を付けます。0095 は RS 側でも [反復命令の試験](https://github.com/shunnag/NP2A/blob/7f7b47bb4c23436328c467aa2328ccd95ebaee4b/Tests/RS/trace-step.S) を確認します。

```sh
Scripts/patch-upstream --check
Scripts/test-patch-order
Scripts/test-np21w-review
Scripts/test-core-devices
Scripts/test-core-clocks
```
