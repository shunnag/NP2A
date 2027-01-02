# NP2kaiのローカルパッチ

[English](#english) · [開発と保守](../../Docs/ja/maintenance.md) · [報告の草稿 / Draft reports](../../Docs/upstream-reports/README.md)

`Vendor/NP2kai`は固定した上流のソースのままにします。移植層だけでは対応できない修正や機能追加、コアの高速化をパッチに分けて管理します。通常のビルドは[パッチ適用済みのコピー](../../Sources/NP2Core/patched/)をそのまま使います。

[個別の適用順と確認する動作](review.md)には、未変更のNP2kaiから各差分を試す手順を載せています。たとえば `Scripts/test-patch-order 0148` でフォント変更の適用と取り消しを、`Scripts/test-font-transfer` で文字データの一致を確認できます。

## パッチ一覧

番号で差分、隣の「解説」で効果・変更点・確認方法を読めます。パッチは適用順です。複数の効果がある場合は、主な目的で分類しています。

- **バグ修正** (Bug fix)　既存の機能で起きる誤動作や異常終了を直します。
- **機能追加** (Feature)　新しい機器や操作に対応し、設定の選択肢を増やします。
- **高速化** (Performance)　処理の結果を保ちながら、計算やメモリアクセスの負荷を減らします。
- **検証** (Check)　実装の前提が崩れたときに、ビルドや試験で検出します。

| Patch | 種別 / Type | 変更内容 | Change |
| --- | --- | --- | --- |
| [0001](0001-opna-reset-fmgen-leak.patch) · [解説](0001-opna-reset-fmgen-leak.md) | バグ修正 | リセット時に古いfmgenチップを解放 | Release the previous fmgen chip on OPNA reset |
| [0002](0002-opl3-bind-one-generator-with-mame.patch) · [解説](0002-opl3-bind-one-generator-with-mame.md) | バグ修正 | OPL3の二重発音を防止 | Use a single OPL3 generator when MAME is enabled |
| [0003](0003-sound-room-for-32-streams.patch) · [解説](0003-sound-room-for-32-streams.md) | バグ修正 | ミキサーの上限を16から32に拡張 | Allow 32 sound streams so additional sources remain audible |
| [0004](0004-diskdrv-scsi-paths.patch) · [解説](0004-diskdrv-scsi-paths.md) | バグ修正 | 設定したSCSIドライブ4台のパスだけを使用 | Use the four configured SCSI paths |
| [0005](0005-oplgen-decay-end.patch) · [解説](0005-oplgen-decay-end.md) | バグ修正 | OPLの減衰を無音の位置で停止 | Stop the OPL envelope at the silent endpoint |
| [0006](0006-opl-restore-held-notes.patch) · [解説](0006-opl-restore-held-notes.md) | バグ修正 | Sound Orchestra系のステート復元時に持続音とリズムを再現 | Restore sustained notes and rhythm on Sound Orchestra boards |
| [0007](0007-diskdrv-failed-floppy.patch) · [解説](0007-diskdrv-failed-floppy.md) | バグ修正 | フロッピーの交換失敗時に待機を解除して通知 | Clear and report a failed floppy insertion |
| [0008](0008-newdisk-initial-sectors.patch) · [解説](0008-newdisk-initial-sectors.md) | バグ修正 | THD・Virtual98 HDDの先頭セクタと容量を初期化 | Initialise THD and Virtual98 HDD images to the declared size |
| [0009](0009-newdisk-one-megabyte.patch) · [解説](0009-newdisk-one-megabyte.md) | バグ修正 | 1 MBのNHD・HDIを作成可能にする | Preserve the 1 MB geometry of NHD and HDI images |
| [0011](0011-i286-preserve-v30-on-reset.patch) · [解説](0011-i286-preserve-v30-on-reset.md) | バグ修正 | リセット時に選択したCPUを保持し、起動後のV30への切り替えと復元に対応 | Retain the i286 or V30 selection across reset and initialise both dispatch tables |
| [0012](0012-perf-i286-ram.patch) · [解説](0012-perf-i286-ram.md) | 高速化 | 80286とV30の通常RAMアクセスをインライン化 | Inline conventional RAM access for both 16-bit CPUs |
| [0013](0013-perf-ia32-fetch.patch) · [解説](0013-perf-ia32-fetch.md) | 高速化 | IA-32の命令取得、条件分岐、通常RAMアクセスを短縮 | Shorten IA-32 instruction fetch, short conditional branches and RAM access |
| [0014](0014-perf-rep-transfers.patch) · [解説](0014-perf-rep-transfers.md) | 高速化 | クロック、ページ、転送方向と機器の制約を守り、連続転送をまとめて処理 | Batch eligible REP MOVS and STOS within timing and mapping limits |
| [0015](0015-perf-rep-compare.patch) · [解説](0015-perf-rep-compare.md) | 高速化 | RAM上の文字列検索・比較で結果が確定している区間をまとめて処理 | Skip proven matching spans in REPE CMPS and REPNE SCASB |
| [0016](0016-perf-planar.patch) · [解説](0016-perf-planar.md) | 高速化 | arm64のNEONで4プレーンを画素に展開 | Expand four bitplanes with NEON on arm64 |
| [0017](0017-perf-palette.patch) · [解説](0017-perf-palette.md) | 高速化 | arm64で16色・文字のパレットを16・32ビット画素に一括変換 | Convert groups of palette indices to 16- or 32-bit pixels on arm64 |
| [0018](0018-perf-darwin-exceptions.patch) · [解説](0018-perf-darwin-exceptions.md) | 高速化 | Darwinでゲストの同期例外に備える処理を軽量化 | Reduce the cost of synchronous guest exception recovery on Darwin |
| [0019](0019-perf-extended-video.patch) · [解説](0019-perf-extended-video.md) | 高速化 | PC-9821の256色表示で更新領域のコピーと色変換をまとめて処理 | Batch dirty cells and colour lookup for PC-9821 packed pixels |
| [0020](0020-perf-overlapping-movs.patch) · [解説](0020-perf-overlapping-movs.md) | 高速化 | MOVSで直前に書いたデータを読み返す場合に、転送方向に沿って繰り返しを展開 | Expand overlapping MOVS patterns in instruction order |
| [0021](0021-perf-i286-dispatch.patch) · [解説](0021-perf-i286-dispatch.md) | 高速化 | 80286とV30でLOOP・JZ・JNZを直接実行し、arm64ではHLTとレジスタ間の算術・論理演算・MOV・TESTも直接処理 | Share 16-bit branch dispatch, handle HLT and decode register ALU, MOV and TEST pairs on arm64 |
| [0022](0022-perf-upper-memory.patch) · [解説](0022-perf-upper-memory.md) | 高速化 | A20・ROMバンク・拡張ボードの割り当てを守り、高位メモリとITFのアクセスを短縮 | Shorten HMA accesses and ITF reads while respecting A20, ROM banks and display windows |
| [0023](0023-perf-vram-dword.patch) · [解説](0023-perf-vram-dword.md) | 高速化 | 通常のVRAMの32ビット読み出しを1回にまとめ、2ワード分の待ち時間を維持 | Load a planar VRAM dword in one operation while retaining both word waits |
| [0024](0024-perf-ia32-registers.patch) · [解説](0024-perf-ia32-registers.md) | 高速化 | arm64でIA-32のレジスタ演算・MOV・TEST・短いJZ・JNZ・LOOPと即値指定のIN・TESTを直接処理 | Fast paths for IA-32 register ALU, MOV, TEST, short JZ, JNZ, LOOP and immediate IN and TEST on arm64 |
| [0025](0025-i286-single-step.patch) · [解説](0025-i286-single-step.md) | バグ修正 | 80286とV30でシングルステップの再設定後に1命令実行してから割り込む | Wait for the next instruction when rearming single-step mode on the 80286 and V30 |
| [0026](0026-perf-pcm-queue.patch) · [解説](0026-perf-pcm-queue.md) | 高速化 | PCMの未再生分を次の書き込みに必要なときだけ詰め直す | Compact queued PCM only when needed for the next write |
| [0027](0027-ymfm-fix.patch) · [解説](0027-ymfm-fix.md) | 機能追加 | OPN系・OPL3にymfm-fixを接続し、ボードごとのミキサーと保存状態を維持 | Attach ymfm-fix to OPN and OPL3 and preserve mixing and chip state |
| [0028](0028-fmgen-quiet.patch) · [解説](0028-fmgen-quiet.md) | 高速化 | 任意のfmgenで減衰による無音を先に判定 | Detect fully attenuated operators in optional fmgen |
| [0029](0029-little-orchestra.patch) · [解説](0029-little-orchestra.md) | バグ修正 | Little Orchestra LのYM2203を初期化して左右に振り分け | Initialise and route the Little Orchestra L’s YM2203 |
| [0030](0030-ymfm-prescaler.patch) · [解説](0030-ymfm-prescaler.md) | バグ修正 | YM2203とYM2608でアドレス書き込み時に分周比を切り替え | Apply YM2203 and YM2608 prescalers on address selection |
| [0031](0031-fmgen-split.patch) · [解説](0031-fmgen-split.md) | バグ修正 | fmgenでも左右分離型の2枚でSSGとFMを振り分け | Honour both split-output YM2203 boards in fmgen builds |
| [0032](0032-fmgen-psg-state.patch) · [解説](0032-fmgen-psg-state.md) | バグ修正 | fmgenのSSG初期位相とエンベロープの復元 | Initialise fmgen PSG counters and restore the envelope |
| [0033](0033-wss-no-opna.patch) · [解説](0033-wss-no-opna.md) | バグ修正 | WSSのみのスロットにFMを割り当てない | Leave PCM-only WSS state independent of FM engine |
| [0034](0034-fmgen-restore-volume.patch) · [解説](0034-fmgen-restore-volume.md) | バグ修正 | fmgenで復元時も現在のADPCM音量を使用 | Respect current ADPCM gain on fmgen state load |
| [0035](0035-opna-mixer.patch) · [解説](0035-opna-mixer.md) | バグ修正 | リセット時のマスター音量と復元後のWaveStarの音量を反映 | Honour master gain at reset and the active engine on WaveStar |
| [0036](0036-fmgen-board-capabilities.patch) · [解説](0036-fmgen-board-capabilities.md) | バグ修正 | fmgenで非搭載のSSG・リズム・ADPCMの発音を防止 | Gate fmgen SSG, rhythm and ADPCM writes by socket capabilities |
| [0037](0037-fmgen-state-check.patch) · [解説](0037-fmgen-state-check.md) | バグ修正 | fmgenが必要なステートをマシンの更新前に判定 | Check fmgen state requirements before replacing the machine |
| [0038](0038-perf-vsync.patch) · [解説](0038-perf-vsync.md) | 高速化 | IA-32の垂直同期待ちで、GDCの状態が変わらない反復のクロックをまとめて計上 | Account for complete IA-32 polling iterations while the GDC vertical sync bit is stable |
| [0039](0039-perf-ia32-operands.patch) · [解説](0039-perf-ia32-operands.md) | 高速化 | 同じコードページでIA-32の連続命令を読み直し、検証済みRAM・通常VRAMへのアクセスを短縮 | Decode live IA-32 instructions within one code page and shorten verified RAM and planar VRAM accesses |
| [0040](0040-perf-dirty-planes.patch) · [解説](0040-perf-dirty-planes.md) | 高速化 | 変更したセルの数に応じて個別展開とNEON合成を使い分け | Select individual cell updates or a masked NEON tile by the number of dirty cells |
| [0041](0041-perf-mixed-palette.patch) · [解説](0041-perf-mixed-palette.md) | 高速化 | 文字色の並びを確認してグラフィックとの重ね合わせをNEONで変換 | Check the current text palette before combining text with graphics using NEON |
| [0042](0042-perf-string-loops.patch) · [解説](0042-perf-string-loops.md) | 高速化 | IA-32で通常RAMの書き込みと一致比較の反復をまとめ、ITF上の同期待ちにも対応 | Batch eligible STOS/LOOP and SCAS/LOOPE iterations and handle sync polling in ITF code |
| [0043](0043-perf-ia32-stack.patch) · [解説](0043-perf-ia32-stack.md) | 高速化 | IA-32の実モードスタック、即値転送、短い分岐を短縮 | Shorten real-mode stack operations, immediate moves and selected short branches on IA-32 |
| [0044](0044-perf-i286-string-loops.patch) · [解説](0044-perf-i286-string-loops.md) | 高速化 | 80286・V30で通常実行時の4命令だけを対象に、同じ書き込み・一致比較の反復を短縮 | Batch the same loops on 80286 and V30 using four handlers in the normal execution tables |
| [0045](0045-perf-i286-address.patch) · [解説](0045-perf-i286-address.md) | 高速化 | 80286・V30のメモリ操作で、24通りの実効アドレスを命令内で計算 | Compute the 24 effective address forms in the 80286 and V30 memory handlers |
| [0046](0046-perf-ia32-dispatch.patch) · [解説](0046-perf-ia32-dispatch.md) | 高速化 | IA-32でx87などの命令の呼び出しを短縮し、レジスタと即値のTESTを直接処理 | Dispatch ordinary IA-32 handlers earlier and keep register-immediate TEST in the page loop |
| [0047](0047-perf-i286-immediate.patch) · [解説](0047-perf-i286-immediate.md) | 高速化 | 80286・V30で上位メモリの命令取得を短縮し、83hのレジスタ指定と即値をまとめて読む | Shorten 80286 and V30 high-memory fetches and read the two operand bytes of register opcode 83h together |
| [0048](0048-perf-rs-io-clock.patch) · [解説](0048-perf-rs-io-clock.md) | 高速化 | RSのGDC待ちループに実際のI/Oクロックを渡す | Query the bound bus cost for RS counted GDC polling loops |
| [0049](0049-perf-rs-video.patch) · [解説](0049-perf-rs-video.md) | 高速化 | RSでVRAMアクセスの可否を副作用なしで調べ、実行時だけウェイトを加算 | Probe VRAM for RS and charge waits only on execution |
| [0050](0050-ia32-simd-buffers.patch) · [解説](0050-ia32-simd-buffers.md) | バグ修正 | SIMDのメモリオペランドを型の異なるポインタで読み書きしないよう修正 | Transfer SIMD operands without pointer aliasing |
| [0051](0051-ia32-mmx-tags.patch) · [解説](0051-ia32-mmx-tags.md) | バグ修正 | SSEのMMX形式でもx87のタグとTOPを更新 | Set x87 tags and TOP for MMX forms of SSE instructions |
| [0052](0052-ia32-sse2-movemask.patch) · [解説](0052-ia32-sse2-movemask.md) | バグ修正 | SSE2のPMOVMSKBでXMMレジスタの全16バイトを参照 | Read the full XMM source for PMOVMSKB |
| [0053](0053-ia32-wait.patch) · [解説](0053-ia32-wait.md) | バグ修正 | WAITを後続命令から独立させ、例外と割り込みの境界を復元 | Retire WAIT independently of the next instruction |
| [0054](0054-ia32-address-size.patch) · [解説](0054-ia32-address-size.md) | バグ修正 | XLATとビット操作の最終アドレスを16ビットで折り返す | Wrap 16-bit addresses for XLAT and register-indexed bit operations |
| [0055](0055-ia32-bounds-frame.patch) · [解説](0055-ia32-bounds-frame.md) | バグ修正 | BOUNDの符号付き比較とENTERの16ビットフレーム参照を修正 | Fix signed bounds and 16-bit stack frame chains |
| [0056](0056-perf-rs-paged-hma.patch) · [解説](0056-perf-rs-paged-hma.md) | 高速化 | RSから取得済みの命令・データページを再利用 | Expose warm code and data mappings to RS |
| [0057](0057-perf-rs-v86-dtlb.patch) · [解説](0057-perf-rs-v86-dtlb.md) | 高速化 | RSで仮想8086モードのデータページを照合 | Validate cached V86 data mappings for RS |
| [0058](0058-rs-smp-bus.patch) · [解説](0058-rs-smp-bus.md) | 機能追加 | RSでローカルAPIC、I/O APIC、CPU切り替えをPC-98に接続 | Connect RS APICs and CPU switches to the PC-98 board |
| [0059](0059-rs-mp-state.patch) · [解説](0059-rs-mp-state.md) | 機能追加 | RSで追加CPUと割り込みの状態を保存・復元 | Save and restore additional processors and interrupts |
| [0060](0060-hrt-resume.patch) · [解説](0060-hrt-resume.md) | バグ修正 | 高分解能タイマーの次の発火時刻と分周位相を復元 | Preserve the high-resolution timer deadline and divider phases |
| [0061](0061-rs-pse.patch) · [解説](0061-rs-pse.md) | 機能追加 | RSで4 MiBページの変換と無効化を実装 | Support 4 MiB pages on RS |
| [0062](0062-rs-mp-borrow.patch) · [解説](0062-rs-mp-borrow.md) | 高速化 | RSの並列処理候補を各CPUの変換済みRAMページで事前検査 | Preflight each RS worker’s RAM mappings |
| [0063](0063-rs-cmpxchg8b.patch) · [解説](0063-rs-cmpxchg8b.md) | バグ修正 | RSのCMPXCHG8Bで書き込み前に宛先全域を検査 | Check both pages of an RS compare-exchange before writing |
| [0064](0064-rs-chain-tlb.patch) · [解説](0064-rs-chain-tlb.md) | 高速化 | RSの連結ブロックで特権、書き込み保護、データページを照合 | Check privilege and page permissions for linked RS code |
| [0065](0065-rs-global-pages.patch) · [解説](0065-rs-global-pages.md) | 機能追加 | RSでCR3変更時にグローバルページを保持 | Retain global pages across CR3 changes on RS |
| [0066](0066-rs-flat-banks.patch) · [解説](0066-rs-flat-banks.md) | 高速化 | RSでページング前の拡張RAMを、実装容量とMMIOの割り当てに照らして確認 | Validate unpaged extended memory against installed RAM and live MMIO banks |
| [0067](0067-deterministic-ia32-registers.patch) · [解説](0067-deterministic-ia32-registers.md) | バグ修正 | x87の80ビット転送と実モードのセグメント記述子で保存される未使用領域を初期化 | Initialize spare bytes in x87 register transfers and real-mode descriptors. |
| [0068](0068-perf-ia32-conventional-page.patch) · [解説](0068-perf-ia32-conventional-page.md) | 高速化 | テキストVRAM直前の通常RAMページを直接アクセスの対象に追加 | Allow the last whole RAM page up to 9FFFFh in the direct mapping |
| [0069](0069-rs-physical-page-offset.patch) · [解説](0069-rs-physical-page-offset.md) | 検証 | RSがローカルAPICのIDを読む際に参照する物理ページ番号の配置を検査 | Verify the physical page field used by translated xAPIC ID reads |
| [0070](0070-device-clock-products.patch) · [解説](0070-device-clock-products.md) | バグ修正 | シリアル・MIDI・TSC のクロック換算を64ビット化 | Widen clock products in serial, MIDI and TSC conversion |
| [0071](0071-audio-clock-precision.patch) · [解説](0071-audio-clock-precision.md) | バグ修正 | 音声とBEEPのクロック比を丸めずに変換 | Preserve sample ratios and 16.16 speaker intervals |
| [0072](0072-long-device-waits.patch) · [解説](0072-long-device-waits.md) | バグ修正 | 倍速動作時もディスク交換とFDCの待ち時間を維持 | Carry long device deadlines across board clock wraps |
| [0073](0073-effective-multiplier.patch) · [解説](0073-effective-multiplier.md) | バグ修正 | クロック折り返しを防ぎ、ゲストによる倍率変更を補正 | Bound board Hz and retain the full multiplier across guest switches |
| [0074](0074-mxcsr-task-switch.patch) · [解説](0074-mxcsr-task-switch.md) | バグ修正 | プロセス切り替え時のMXCSRの例外と復元 | Restore lazy SIMD ownership before MXCSR memory access |
| [0075](0075-rs-tsc-window.patch) · [解説](0075-rs-tsc-window.md) | バグ修正 | RSの時刻読み出しに処理開始時の仮加算を伝達 | Carry the original event credit into RS timestamp reads |
| [0077](0077-simd-fault.patch) · [解説](0077-simd-fault.md) | バグ修正 | SIMD浮動小数点例外（#XM）の再試行と割り込みフレーム | Deliver #XM without an error code at the faulting EIP. |
| [0078](0078-perf-egc-fill.patch) · [解説](0078-perf-egc-fill.md) | 高速化 | IA-32のEGCでシフトが1ワードごとに初期状態に戻る連続書き込みをまとめる。通常のラッチと画面待ちを保持（NP2A_EGC_FILL） | Batch fixed-point EGC fills while preserving latches, dirty bits, masks and waits |
| [0079](0079-rs-page-tags.patch) · [解説](0079-rs-page-tags.md) | 高速化 | RSのTLB容量と直接アクセス権の事前計算 | RS TLB capacity and direct access bits |
| [0080](0080-ia32-ide-work-byte.patch) · [解説](0080-ia32-ide-work-byte.md) | バグ修正 | 物理0457hのIDE用バイト書き込み規則をTLBヒット時と別名マッピングでも維持 | Preserve the IDE byte rule on cached writes and aliases of physical page zero |
| [0081](0081-rs-real-operands.patch) · [解説](0081-rs-real-operands.md) | バグ修正 | RSで実モードのデータ・スタック用セグメント上限を検査 | Respect cached real-mode operand limits in the RS CPU profile |
| [0082](0082-rs-unreal-data-limits.patch) · [解説](0082-rs-unreal-data-limits.md) | バグ修正 | HimemX が設定した実モードの拡張メモリ用セグメント上限を RS で維持 | Preserve the cached real-mode data limit across selector loads for HimemX |
| [0083](0083-ia32-sse42-text.patch) · [解説](0083-ia32-sse42-text.md) | バグ修正 | SSE4.2の4種類の文字列比較で有効長、最上位の位置、XMM0への出力、フラグを修正 | Compare packed strings with correct lengths, index, mask and flags |
| [0084](0084-ia32-live-task-maps.patch) · [解説](0084-ia32-live-task-maps.md) | バグ修正 | タスクを切り替えずにI/O許可表の位置を変更した場合も、現在のTSSに従ってポートとV86割り込みを処理 | Read the current TSS offsets for port access and V86 interrupts |
| [0085](0085-ia32-v86-word-gate.patch) · [解説](0085-ia32-v86-word-gate.md) | バグ修正 | 仮想8086モードから16ビット割り込みゲートを通るときの9ワードを保存 | Save the nine-word frame on virtual-8086 interrupts through a 16-bit gate |
| [0086](0086-ia32-smsw-register.patch) · [解説](0086-ia32-smsw-register.md) | バグ修正 | 32ビットレジスタへのSMSWはCR0全体を返し、メモリには16ビットだけ書き込む | Return all of CR0 for SMSW r32 and retain word-sized memory writes |
| [0087](0087-ia32-286-task-registers.patch) · [解説](0087-ia32-286-task-registers.md) | バグ修正 | 286形式のタスクを読み込む際の汎用レジスタ上位をFFFFhに統一 | Fill the high halves of the eight general registers on a 286 task load |
| [0088](0088-ia32-enter-final-stack.patch) · [解説](0088-ia32-enter-final-stack.md) | バグ修正 | ENTERで確保後のスタック位置への書き込み権限を調べ、例外時にはフレームポインタを維持 | Probe the final stack pointer before committing the ENTER frame pointer |
| [0089](0089-rs-386-address.patch) · [解説](0089-rs-386-address.md) | バグ修正 | Intel 80386のインデックスなしSIBで基底レジスタに倍率を適用 | Apply the base scale on no-index SIB addresses for the RS 80386 preset |
| [0090](0090-rs-386-far-fields.patch) · [解説](0090-rs-386-far-fields.md) | バグ修正 | 80386の実モードで遠ポインタ後半のアドレス幅と割り込みベクタの参照順を保持 | Match 386 real-mode far-pointer field wrapping and interrupt vector read order |
| [0091](0091-ia32-system-registers.patch) · [解説](0091-ia32-system-registers.md) | バグ修正 | CR・DRの世代別判定とDR4/5の別名、予約番号の不正命令例外 | Decode MOV CR and DR, respect CR4.DE and deliver #UD for reserved registers |
| [0092](0092-ia32-test-registers.patch) · [解説](0092-ia32-test-registers.md) | 機能追加 | 80386・i486のテストレジスタを独立した診断用メモリに接続 | Isolated diagnostic registers for 386/486, invalid opcode on later models |
| [0093](0093-ia32-media-operands.patch) · [解説](0093-ia32-media-operands.md) | バグ修正 | SSE4.1の転送幅・レジスタ重複・PTEST・MPSADBWの演算を修正 | Use sized SSE4.1 operands, read before widening, and compute both PTEST flags and all byte differences |
| [0094](0094-ia32-palignr.patch) · [解説](0094-ia32-palignr.md) | バグ修正 | PALIGNRでMMX／XMMの元の値を連結し、指定バイト数だけ右シフト | Select a byte window from the original MMX or XMM operands and zero-pad large PALIGNR counts |
| [0095](0095-ia32-single-step.patch) · [解説](0095-ia32-single-step.md) | バグ修正 | 命令開始時のTFでシングルステップを判定し、割り込み許可と繰り返し命令を区別 | Sample TF before dispatch and deliver one step per REP element |
| [0096](0096-rs-ap-single-step.patch) · [解説](0096-rs-ap-single-step.md) | バグ修正 | 追加CPUでも同じ位置でシングルステップを処理 | Use the same debug step on each RS application processor |
| [0097](0097-perf-rs-tlb-flush.patch) · [解説](0097-perf-rs-tlb-flush.md) | 高速化 | グローバルページを保持しないときだけ当該CPUのTLBを一括消去 | Clear just the current RS CPU's TLB in bulk when no global entries survive |
| [0098](0098-ia32-halt.patch) · [解説](0098-ia32-halt.md) | バグ修正 | HLTの前置バイトとデバッグ例外を考慮し、割り込みまで停止状態を維持 | Keep halted CPUs asleep and resume after the complete HLT instruction |
| [0099](0099-perf-ia32-rep-pages.patch) · [解説](0099-perf-ia32-rep-pages.md) | 高速化 | 連続している通常RAMに限って、REP転送を4 KiB境界の先までまとめる（NP2A_REP_PAGES） | Join pre-validated RAM pages during forward IA-32 MOVS and STOS |
| [0100](0100-ia32-x87-zero.patch) · [解説](0100-ia32-x87-zero.md) | バグ修正 | SoftFloatでx87のゼロを正規化するときの64ビット幅シフトを回避 | Avoid shifts by 64 when normalizing a zero x87 significand |
| [0101](0101-rs-x87-trig.patch) · [解説](0101-rs-x87-trig.md) | 高速化 | RSがデコード済みの三角関数命令からNP2kaiの計算を直接呼び出す | Share the x87 trigonometric helpers with the RS decoder |
| [0102](0102-rs-apic-read.patch) · [解説](0102-rs-apic-read.md) | 機能追加 | RSでAPICレジスタをバイト・ワード単位で読み出せるようにする | Read individual bytes and words of RS APIC registers |
| [0103](0103-rs-single-apic.patch) · [解説](0103-rs-single-apic.md) | 機能追加 | RSの1 CPU構成でも必要に応じてAPICを残す | Optionally keep the APIC board when running RS with one CPU |
| [0104](0104-ia32-reset-tsc.patch) · [解説](0104-ia32-reset-tsc.md) | バグ修正 | CPUリセット直後のRDTSCが64ビット上限付近からゼロに戻るのを修正 | Preserve the prepaid slice when resetting the IA-32 TSC |
| [0105](0105-ia32-x87-precision.patch) · [解説](0105-ia32-x87-precision.md) | バグ修正 | x87の四則演算と平方根で制御語が指定する仮数の精度を反映 | Honour x87 precision control for arithmetic and square root |
| [0106](0106-perf-ia32-x87.patch) · [解説](0106-perf-ia32-x87.md) | 高速化 | x87の通常値を整数演算で処理し、除算と平方根は余りを検証（NP2A_X87_MATH） | Specialize common binary80 operations and verify division and square root by residual |
| [0107](0107-rs-shutdown-reset.patch) · [解説](0107-rs-shutdown-reset.md) | バグ修正 | 0104によるTSC補正の後でRSの追加CPUをリセット | Notify the RS processor bus after restoring the current TSC credit |
| [0108](0108-device-state.patch) · [解説](0108-device-state.md) | バグ修正 | Cirrusの未使用転送位置とPCIの関数アドレスを保存状態から除外 | Save valid Cirrus transfer offsets and rebind PCI handlers locally |
| [0109](0109-absolute-mouse.patch) · [解説](0109-absolute-mouse.md) | 機能追加 | 非Windowsホストからもシームレスマウスの絶対座標を提供 | Allow other hosts to implement the NP21/W getmpos interface |
| [0110](0110-cirrus-scanout.patch) · [解説](0110-cirrus-scanout.md) | 機能追加 | Cirrusの解像度・色深度・カーソルをホストの表示面に直接出力 | Optional native presentation of Cirrus graphics modes |
| [0111](0111-perf-disabled-cirrus.patch) · [解説](0111-perf-disabled-cirrus.md) | 高速化 | 0022のHMA判定でCirrusが無効なときだけ残存するPCIアドレスを除外 | Ignore stale BARs in 0022’s HMA check when Cirrus is disabled |
| [0112](0112-rs-npdisp2k.patch) · [解説](0112-rs-npdisp2k.md) | 機能追加 | RSでWindows 2000用NPDISPのメモリ領域と保存状態を接続 | Optional NPDISP Windows 2000 MMIO and state hooks on RS |
| [0113](0113-rs-storage.patch) · [解説](0113-rs-storage.md) | 機能追加 | RSで追加SCSIディスク用のnpstorポートと保存状態を接続 | Optional synchronous NP21/W storage ports and state hooks on RS |
| [0114](0114-rs-npclip.patch) · [解説](0114-rs-npclip.md) | 機能追加 | RSでWindows 2000用NPCLIPのポートを選択式で接続 | Opt-in NPCLIP text ports on RS, cleared on reset and state load |
| [0115](0115-rs-npjoy.patch) · [解説](0115-rs-npjoy.md) | 機能追加 | RSでNPJOYの2軸・4ボタンの入力を選択式で接続 | Optional NP21/W virtual joystick ports using one latched sample |
| [0116](0116-rs-hostdrive.patch) · [解説](0116-rs-hostdrive.md) | バグ修正 | Windows NT用の読み取り専用共有と一覧の長さを修正 | Explicit read-only NT folder and Win32 directory reply size |
| [0117](0117-ide-init.patch) · [解説](0117-ide-init.md) | バグ修正 | IDE初期化時に未定義の引数を渡さない。NP21/W rev108β7と同じ修正 | Initialize the device pointer for the BIOS command 8300h |
| [0118](0118-perf-cirrus-packed.patch) · [解説](0118-perf-cirrus-packed.md) | 高速化 | Cirrusの通常の画面メモリに限り16・32ビット書き込みのモード判定を共有 | Check the mode once for packed Cirrus word and dword stores |
| [0119](0119-rs-xe10-copy.patch) · [解説](0119-rs-xe10-copy.md) | 高速化 | RSの転送ループで変換済みのRAMとXe10の画面メモリを確認 | Validate the live Xe10 window and both translations before an RS copy |
| [0120](0120-rs-xe10-dtlb.patch) · [解説](0120-rs-xe10-dtlb.md) | 高速化 | Xe10転送時にデータTLBの同じ枠を使う2ページを再照合 | Check colliding RAM and Xe10 translations without replacing the final DTLB entry |
| [0121](0121-pci-find.patch) · [解説](0121-pci-find.md) | バグ修正 | PCI BIOS B102hで指定された一致番号の機器を返し、同型の2枚目と検索終了を識別 | Respect SI and reject vendor FFFFh in Find PCI Device |
| [0122](0122-rs-seamless-wheel.patch) · [解説](0122-rs-seamless-wheel.md) | 機能追加 | RSのシームレスマウスで絶対座標と縦ホイールを一度に取得 | Add the optional RS mw1 pointer query on the system port |
| [0123](0123-pci-header.patch) · [解説](0123-pci-header.md) | バグ修正 | PCI Type 00h の割り込み線とピンを 3Ch・3Dh に置き、40h 以降の機器レジスタを保護 | Keep Type 00h IRQ fields at 3Ch–3Dh, outside chip registers |
| [0124](0124-rs-wheel-latency.patch) · [解説](0124-rs-wheel-latency.md) | バグ修正 | RSのホイール通知用の1単位を次のマウス割り込みに間に合わせる | Deliver the RS wheel wake-up step at the next regular bus mouse sample |
| [0125](0125-rs-nd2-movsd.patch) · [解説](0125-rs-nd2-movsd.md) | 高速化 | RSで権限を確認済みのページ間だけNPDISPの反復転送をまとめる | Batch NPDISP REP MOVSD within two warm pages on the RS bus owner |
| [0126](0126-rs-voodoo2.patch) · [解説](0126-rs-voodoo2.md) | 機能追加 | RSのVoodoo2をリセット・PCIメモリ・状態保存に接続 | Connect optional Voodoo2 boards to RS reset, PCI MMIO and state handling |
| [0127](0127-pci-function.patch) · [解説](0127-pci-function.md) | バグ修正 | 未実装のPCI機能への応答を止め、BIOS経由でも構成書き込みの保護と機器通知を有効化 | Decode PCI function zero once and route BIOS writes through the device mask and callback |
| [0128](0128-rs-voodoo2-movsd.patch) · [解説](0128-rs-voodoo2-movsd.md) | 高速化 | RSのPCI書き込みをページ境界までまとめて転送 | Batch RS PCI uploads within one page |
| [0129](0129-ia32-sse-alias.patch) · [解説](0129-ia32-sse-alias.md) | バグ修正 | UNPCKLPSとSHUFPDで同じXMMレジスタの上書き前の値を使う | Preserve source lanes when UNPCKLPS or SHUFPD names the same register twice |
| [0130](0130-ia32-movss.patch) · [解説](0130-ia32-movss.md) | バグ修正 | MOVSSでメモリから読み込むときだけ上位96ビットを消去 | Preserve the upper 96 bits on register-to-register MOVSS |
| [0131](0131-ia32-packed-shift.patch) · [解説](0131-ia32-packed-shift.md) | バグ修正 | SSE2シフトの入力を下位64ビットに限定し、PSRADの全4要素とMMX・SSE2の算術右シフトを修正 | Use the low qword for SSE2 shift counts and shift every arithmetic lane with a bounded count |
| [0132](0132-ia32-pit-tsc.patch) · [解説](0132-ia32-pit-tsc.md) | バグ修正 | PITなどが実行中に割り込み期限を早めた後のRDTSCの逆行を防ぐ | Reconcile a shortened event deadline when reading the IA-32 timestamp counter |
| [0133](0133-rs-user-map.patch) · [解説](0133-rs-user-map.md) | 高速化 | RSのデータTLBにあるユーザーモードの直接読み書き許可をページ番号で参照 | Index live RS user data TLB permissions by linear page |
| [0134](0134-rs-cr4-pages.patch) · [解説](0134-rs-cr4-pages.md) | バグ修正 | RS-CPUで対応済みのPSEとPGEをCR4に設定したときの誤警告を修正 | Recognize the RS CPU's advertised PSE and PGE bits in CR4 diagnostics |
| [0135](0135-wss-play-count.patch) · [解説](0135-wss-play-count.md) | バグ修正 | WSSのDMAとPIOで再生単位を揃え、割り込み出力を無効にしても完了を記録 | Count WSS playback units consistently and latch completion independently of the IRQ pin |
| [0136](0136-wss-interpolate.patch) · [解説](0136-wss-interpolate.md) | バグ修正 | WSSで未転送の音を補間に使わず、高音量時の整数オーバーフローを防ぐ | Interpolate only queued WSS samples and widen the gain calculation |
| [0137](0137-atapi-read-cd.patch) · [解説](0137-atapi-read-cd.md) | バグ修正 | READ CDとREAD CD MSFで形式別のデータ位置と長さを守り、要求を次のセクタに引き継ぐ。ISOのトラック終端と読み出し失敗の処理も修正 | Select CD fields per sector, preserve the packet across transfers and report missing media and invalid reads |
| [0138](0138-ia32-resume-flag.patch) · [解説](0138-ia32-resume-flag.md) | バグ修正 | IA-32のフォルトとREP途中の割り込みで再開フラグを保存し、次の命令で解除 | Save RF on IA-32 faults and interrupted repetitions and consume it on instruction entry |
| [0139](0139-ia32-resume-compare.patch) · [解説](0139-ia32-resume-compare.md) | バグ修正 | 0015のCMPS・SCAS一括比較にも0138の再開処理を適用 | Apply 0138 to the optional CMPS and SCAS loop from 0015 |
| [0140](0140-ia32-sysenter.patch) · [解説](0140-ia32-sysenter.md) | バグ修正 | Neko Processor IIのSYSENTERとSYSEXITでCS・SSの内部状態と特権レベルを更新 | Load flat CS and SS and switch privilege on SYSENTER and SYSEXIT with SEP enabled |
| [0141](0141-atapi-cd-parity.patch) · [解説](0141-atapi-cd-parity.md) | バグ修正 | READ CD と READ CD MSF で検査が有効なとき、Mode 1 と XA Form 1 の P・Q パリティを確認 | Check raw Mode 1 and XA Form 1 parity when CD error checking is enabled |
| [0142](0142-scsi-boot-keys.patch) · [解説](0142-scsi-boot-keys.md) | バグ修正 | SCSI HDD だけで起動する場合にも Tab で自動起動を解除できるよう、NP21/W rev108β7 と同様にキー待ちを共通化 | Share the bounded boot menu key wait with SCSI |
| [0143](0143-ia32-exec-break.patch) · [解説](0143-ia32-exec-break.md) | 機能追加 | IA-32 の命令ブレークポイントで実行前に停止し、RF による再開とタスク切り替え時のローカル指定解除に対応 | Fault on enabled instruction breakpoints, respect RF and clear local enables on a hardware task switch |
| [0144](0144-hostdrv-dos3-create.patch) · [解説](0144-hostdrv-dos3-create.md) | バグ修正 | DOS 3 の共有フォルダで、ファイル作成に成功した直後の書き込みが拒否される問題を修正 | Preserve read/write access after a non-FCB DOS 3 CREATE on a writable share |
| [0145](0145-rs-exec-break.patch) · [解説](0145-rs-exec-break.md) | バグ修正 | RS の 2 個目以降の CPU でも命令ブレークポイントを検査 | Check instruction breakpoints on secondary RS processors |
| [0146](0146-gpib-reset-open.patch) · [解説](0146-gpib-reset-open.md) | バグ修正 | GP-IB 無効時は ROM を開かず、短い読み出しでも閉じてリセットごとのファイルリークを修正 | Check memory switch 4 before opening gpib.rom and close on a short read |
| [0147](0147-optional-external-roms.patch) · [解説](0147-optional-external-roms.md) | 機能追加 | 音源・PCI・SCSI・フォントの別名を含め、機種別に実機 ROM の読み込みを選択。未使用ポートの挙動は維持 | Let a port gate all names in each ROM family at the loader without changing NP2CFG or state layout |
| [0148](0148-memory-font.patch) · [解説](0148-memory-font.md) | バグ修正 | 生成した文字をメモリ上で既存の BMP 読み込み処理に渡し、古い font.tmp と機種間の干渉を回避 | Feed the existing partial-bank BMP loader from memory, retaining gaiji and JIS mapping |
| [0149](0149-rom-complete-read.patch) · [解説](0149-rom-complete-read.md) | バグ修正 | 固定長のシステム・音源・IDE・GP-IB ROM を最後まで読めてからゲストに反映 | Stage fixed-size system, sound, IDE and GP-IB images until a complete read succeeds |
| [0150](0150-pci-rom-window.patch) · [解説](0150-pci-rom-window.md) | 機能追加 | PCI の 063Ch で D8000h〜DBFFFh の参照先を切り替え、IDE と隣接領域を保持 | Select a read-only PCI ROM at D8000h–DBFFFh via port 063Ch and preserve IDE and adjacent memory |
| [0151](0151-i286-lock-prefix.patch) · [解説](0151-i286-lock-prefix.md) | バグ修正 | 80286でLOCKの前のセグメント指定とREPを同じ命令に適用 | Keep segment overrides and REP across LOCK in the 80286 C interpreter |
| [0152](0152-optional-rom-load-events.patch) · [解説](0152-optional-rom-load-events.md) | 機能追加 | リセットで実際に読み込んだ外部 ROM とフォントを種類ごとに記録 | Report the external ROM groups read at reset and the origin of font banks |
| [0153](0153-i286-trap-boundaries.patch) · [解説](0153-i286-trap-boundaries.md) | バグ修正 | 80286 で SS 読み込み後の停止を遅らせ、HLT 前後の戻り番地と TF 解除時の最終ステップを修正 | Correct 80286 single-step delivery around SS, HLT and TF changes |
| [0154](0154-i286-visible-flags.patch) · [解説](0154-i286-visible-flags.md) | バグ修正 | 80286 の FLAGS を読み出すときと割り込みで保存するときの予約ビットを修正 | Correct reserved bits in 80286 FLAGS reads and interrupt frames |
| [0155](0155-v30-visible-flags.patch) · [解説](0155-v30-visible-flags.md) | バグ修正 | V30 でフラグを読み戻したときと割り込みで保存したときの予約ビットを修正 | Correct reserved bits in native V30 flag reads and interrupt frames |
| [0156](0156-i286-word-pairs.patch) · [解説](0156-i286-word-pairs.md) | バグ修正 | 80286 と V30 で範囲判定、セグメント末尾の読み出し、例外時の復帰先を修正 | Check signed bounds, split V30 words at the segment limit and restart real-mode 286 faults at the first prefix |
| [0157](0157-gdc-cursor-fifo.patch) · [解説](0157-gdc-cursor-fifo.md) | バグ修正 | GDC の応答が残る間は空を示さず、描画マスクを読み戻せるように修正 | Keep the GDC read FIFO nonempty until drained and return the current cursor mask |
| [0158](0158-gdc-write-data.patch) · [解説](0158-gdc-write-data.md) | バグ修正 | GDC の消去でマスク外のビットを保ち、続く書き込みも指定方向に転送 | Preserve unselected graphics bits on CLEAR and advance successive WDAT groups |
| [0159](0159-gdc-read-data.patch) · [解説](0159-gdc-read-data.md) | 機能追加 | グラフィック GDC の RDAT で指定したワードやバイトを順に読み出せるように対応 | Read graphics VRAM through the RDAT FIFO in words or selected byte lanes |
| [0160](0160-gdc-72020-wmask.patch) · [解説](0160-gdc-72020-wmask.md) | 機能追加 | μPD72020 で WMASK による書き込み保護と描画アドレスの拡張に対応 | Apply the 72020 graphics write mask and extended cursor format |
| [0161](0161-gdc-drawing-clock.patch) · [解説](0161-gdc-drawing-clock.md) | バグ修正 | 高い CPU 倍率でも GDC の描画中フラグが早く消えないように修正 | Keep the GDC busy interval intact at high CPU multipliers |
| [0162](0162-artic-rollover.patch) · [解説](0162-artic-rollover.md) | バグ修正 | ARTIC の時刻と端数をクロックが一周する前後で維持 | Keep ARTIC ticks and fractional cycles across CPU and counter wraparound |
| [0163](0163-gdc-vsync-pulse.patch) · [解説](0163-gdc-vsync-pulse.md) | バグ修正 | 垂直同期ビットと割り込みを同期パルスに合わせ、前後の余白を除外 | Limit GDC status bit 5 to the sync pulse and raise IRQ2 at its leading edge |
| [0164](0164-gdc-blanking-clock.patch) · [解説](0164-gdc-blanking-clock.md) | バグ修正 | 水平帰線ビットの極性、低倍率の端数と μPD72020 の VH 選択を修正 | Report horizontal blank after active video and honour the 72020 VH selector |
| [0165](0165-boot-keyboard-event.patch) · [解説](0165-boot-keyboard-event.md) | バグ修正 | 画面の同期が先に来てもディスク起動時の Tab キーを取りこぼさないように修正 | Keep pending boot keys visible when a display event precedes the keyboard interrupt |
| [0166](0166-i286-string-limits.patch) · [解説](0166-i286-string-limits.md) | バグ修正 | 80286 の実アドレスモードで境界をまたぐ文字列命令の例外と途中経過を再現 | Preserve the partial register and memory state of 286 word string faults |
| [0167](0167-i286-mov-immediate.patch) · [解説](0167-i286-mov-immediate.md) | バグ修正 | C6・C7 で指定した汎用レジスタに即値を格納 | Write C6/C7 immediates to the register selected by r/m |
| [0168](0168-i286-word-operands.patch) · [解説](0168-i286-word-operands.md) | バグ修正 | 80286 のワード演算や転送がセグメント末尾を越えるときに例外を送出 | Check the last byte of real-mode 286 word operands before data access |
| [0169](0169-i286-reserved-modrm.patch) · [解説](0169-i286-reserved-modrm.md) | バグ修正 | 80286 の不正な MOV・LEA・POP を実行前に検出し、正しい復帰番地を保存 | Validate 286 MOV, LEA and POP encodings before side effects |
| [0170](0170-i286-long-immediates.patch) · [解説](0170-i286-long-immediates.md) | バグ修正 | 80286 で変位と即値を含めて 10 バイトを超える命令を実行前に停止 | Check the 286 length limit for ModR/M immediates before data access |
| [0171](0171-v30-pop-memory.patch) · [解説](0171-v30-pop-memory.md) | バグ修正 | V30 で 8F のレジスタ指定が別のレジスタを書き換えるのを防止 | Keep V30 8F /0 register forms from replacing the named register |
| [0172](0172-i286-group3-word-limits.patch) · [解説](0172-i286-group3-word-limits.md) | バグ修正 | F7 のワード読み出しに失敗した時点で演算を中止 | Check the word operand before arithmetic in 286 group 3 |
| [0173](0173-i286-wide-arithmetic.patch) · [解説](0173-i286-wide-arithmetic.md) | バグ修正 | 乗除算中のホスト側の符号付きオーバーフローを防ぎ、V30 の商の下限を修正 | Avoid host overflow while preserving the V30 signed quotient limits |
| [0174](0174-i286-product-flags.patch) · [解説](0174-i286-product-flags.md) | バグ修正 | 80286 の乗算結果の上位から実機と同じ状態フラグを作成 | Match the high-product flags recorded on a real-mode 80286 |
| [0175](0175-i286-divide-restart.patch) · [解説](0175-i286-divide-restart.md) | バグ修正 | 80286 の除算例外で接頭辞と計算途中のフラグを保存 | Reproduce real-mode 286 divider status and restart at the first prefix |
| [0176](0176-i286-ascii-adjust.patch) · [解説](0176-i286-ascii-adjust.md) | バグ修正 | AAM と AAD の基数と演算フラグを CPU ごとに修正 | Apply the observed 286 and V30 radix and flag rules to AAM and AAD |
| [0177](0177-v30-arithmetic-flags.patch) · [解説](0177-v30-arithmetic-flags.md) | バグ修正 | V30 の乗除算で実測と一致するフラグを作り、除算例外でも保存 | Reproduce the native V30 multiplier and divider status bits |
| [0178](0178-tms3631-signed-level.patch) · [解説](0178-tms3631-signed-level.md) | バグ修正 | 起動時の TMS3631 音量表を負の値でも安全に初期化 | Initialize negative TMS3631 mix levels without signed left shifts |
| [0179](0179-ia32-x87-constant-loads.patch) · [解説](0179-ia32-x87-constant-loads.md) | バグ修正 | 円周率と対数定数を x87 の指定どおりに読み込み | Load pi and logarithmic constants with the x87 rounding direction |
| [0180](0180-ia32-x87-integer-stores.patch) · [解説](0180-ia32-x87-integer-stores.md) | バグ修正 | FISTTP の負数の切り捨てと整数変換後の状態を修正 | Truncate FISTTP toward zero and retain integer conversion status |
| [0181](0181-ia32-x87-packed-bcd.patch) · [解説](0181-ia32-x87-packed-bcd.md) | バグ修正 | BCD の負のゼロと 18 桁の範囲を正しく処理 | Keep signed zero and enforce the 18-digit limit on packed BCD stores |
| [0182](0182-ia32-x87-value-classes.patch) · [解説](0182-ia32-x87-value-classes.md) | バグ修正 | FXAM と環境保存で現在の数値から種類を判定 | Classify extended values for FXAM and saved physical register tags |
| [0183](0183-ia32-x87-compare-flags.patch) · [解説](0183-ia32-x87-compare-flags.md) | バグ修正 | 非数の比較と FCOMI 後の分岐フラグを修正 | Distinguish unordered x87 comparisons and clear stale integer flags |
| [0184](0184-ia32-x87-partial-remainder.patch) · [解説](0184-ia32-x87-partial-remainder.md) | バグ修正 | FPREM と FPREM1 の剰余、商の下位ビットと完了状態を修正 | Compute partial remainders and quotient bits without an intermediate rounded divide |
| [0185](0185-ia32-x87-scale-exponent.patch) · [解説](0185-ia32-x87-scale-exponent.md) | バグ修正 | FSCALE で指数の整数部分を使い、拡張精度を維持 | Use the integral scale and retain the extended exponent range in FSCALE |
| [0186](0186-ia32-x87-extract-exponent.patch) · [解説](0186-ia32-x87-extract-exponent.md) | バグ修正 | FXTRACT で非正規化数や符号付きゼロを正しく分離 | Split subnormal and exceptional FXTRACT operands into both stack results |
| [0187](0187-ia32-x87-real-stores.patch) · [解説](0187-ia32-x87-real-stores.md) | バグ修正 | FST と FSTP で丸め状態を反映し、例外時の書き込みを抑止 | Report rounding on x87 real stores and preserve faulting operands |
| [0188](0188-ia32-x87-store-rounding.patch) · [解説](0188-ia32-x87-store-rounding.md) | 高速化 | x87 の実数・整数保存時に丸めと状態語を同時に計算 | Compute rounding and status together on common x87 stores |
| [0189](0189-ia32-unsigned-cpu-masks.patch) · [解説](0189-ia32-unsigned-cpu-masks.md) | バグ修正 | CPU 機能とページングの最上位ビットを符号なしで計算 | Use unsigned masks for CPUID bit 31 and CR0.PG |
| [0190](0190-ia32-bios-page-status.patch) · [解説](0190-ia32-bios-page-status.md) | バグ修正 | BIOS が初めて書いたページにアクセス済みと変更済みを両方記録 | Preserve accessed and dirty bits on the first BIOS page write |
| [0191](0191-ia32-bios-text-writes.patch) · [解説](0191-ia32-bios-text-writes.md) | バグ修正 | BIOS の一括転送でも文字の再描画と属性・メモリスイッチの保護を維持 | Honor text dirty flags and protected bytes on BIOS block writes |
| [0192](0192-beep-signed-level.patch) · [解説](0192-beep-signed-level.md) | バグ修正 | ビープ音で負のサンプルを左シフトする未定義動作を解消 | Scale negative PC-98 speaker samples with defined arithmetic |
| [0193](0193-gdc-figure-defaults.patch) · [解説](0193-gdc-figure-defaults.md) | バグ修正 | 新たな VECTW で省略した描画指定に前回の値が残る問題を修正 | Start each FIGS command with fresh drawing parameters |
| [0194](0194-gdc-line-steps.patch) · [解説](0194-gdc-line-steps.md) | バグ修正 | 点と直線の描画で傾き、書き込み範囲、次の描画位置を維持 | Use the programmed line error, pitch and mask and retain the next dot |
| [0195](0195-gdc-charger-planes.patch) · [解説](0195-gdc-charger-planes.md) | バグ修正 | GDC 経由でもグラフィックチャージャで保護した色を保持 | Keep inhibited planes unchanged for GDC writes through the charger |
| [0196](0196-egc-mode-gate.patch) · [解説](0196-egc-mode-gate.md) | バグ修正 | EGC の切り替え禁止中に出した命令が解除後の設定を妨げる問題を修正 | Ignore locked EGC requests and accept the next unlocked selection |
| [0197](0197-gdc-rectangle-path.patch) · [解説](0197-gdc-rectangle-path.md) | バグ修正 | 長方形の描画で行幅と書き込みマスクを維持 | Apply the programmed pitch and rotating mask around all four sides |
| [0198](0198-gdc-arc-radius.patch) · [解説](0198-gdc-arc-radius.md) | バグ修正 | 小さな円弧の端の欠けと、続く描画の開始位置を修正 | Use the specified arc radius and advance past masked and visible dots |
| [0199](0199-gdc-character-fill.patch) · [解説](0199-gdc-character-fill.md) | バグ修正 | 文字パターンの置き換えで残る背景と、拡大描画後の位置を修正 | Clear background bits in GCHRD replace mode and advance through zoomed tiles |
| [0200](0200-gdc-tile-words.patch) · [解説](0200-gdc-tile-words.md) | 高速化 | 横方向の文字や模様を 16 ドット単位でまとめて描画 | Batch horizontal GCHRD output by destination word on plain VRAM |
| [0201](0201-gdc-figure-bits.patch) · [解説](0201-gdc-figure-bits.md) | 高速化 | 枠線や円弧で次の画素の番地を求める処理を短縮 | Share the linear single-bit path across lines, rectangles and arcs |
| [0202](0202-bios-disk-verify.patch) · [解説](0202-bios-disk-verify.md) | バグ修正 | 固定ディスクの VERIFY で未接続、範囲外、読み取り失敗を通知 | Read the requested fixed-disk sectors for INT 1Bh VERIFY |
| [0203](0203-bios-disk-read-retry.patch) · [解説](0203-bios-disk-read-retry.md) | バグ修正 | 読み取りの再試行指定を反映し、失敗したセクタから再開 | Distinguish retries on AH=06h from one attempt on AH=26h |
| [0204](0204-bios-disk-addresses.patch) · [解説](0204-bios-disk-addresses.md) | バグ修正 | 大容量 IDE の無効な番地が次のトラックに重なる問題と容量判定を修正 | Reject aliased IDE positions and retain the advertised SCSI geometry |
| [0205](0205-bios-scsi-sense-heads.patch) · [解説](0205-bios-scsi-sense-heads.md) | バグ修正 | 16 ヘッドの SCSI 画像でヘッド数が 0 と通知される問題を修正 | Report SCSI head counts without truncating 16 heads to zero |
| [0206](0206-disk-image-transfer-range.patch) · [解説](0206-disk-image-transfer-range.md) | バグ修正 | 複数セクタの読み書きやトラック初期化が画像の末尾を越えないように修正 | Check a full transfer before reading or writing a disk image |
| [0207](0207-disk-image-geometry.patch) · [解説](0207-disk-image-geometry.md) | バグ修正 | ディスク画像の構成を確認してから容量を計算し、ヘッダの重なりを検出 | Validate image geometry before computing CHS capacity |
| [0208](0208-gdc-reset-parameters.patch) · [解説](0208-gdc-reset-parameters.md) | バグ修正 | GDC のリセットで処理待ちを解除し、直後の同期パラメータを反映 | Reset either GDC ahead of its FIFO and accept the optional sync bytes |
| [0209](0209-gdc-input-fifo.patch) · [解説](0209-gdc-input-fifo.md) | バグ修正 | GDC の入力が 16 バイトに達したときに満杯を通知 | Report a full 16-entry FIFO on both GDC input ports |
| [0210](0210-gdc-drawing-pitch.patch) · [解説](0210-gdc-drawing-pitch.md) | バグ修正 | μPD72020 で 256 ワード以上の行幅を指定したときの転送と図形の位置を修正 | Use all nine 72020 pitch bits for transfers and figures |
| [0211](0211-gdc-display-pitch.patch) · [解説](0211-gdc-display-pitch.md) | バグ修正 | 広い行幅で同じ走査線が繰り返し表示される問題を修正 | Preserve the full pitch during text and graphics scanout |
| [0212](0212-gdc-master-pitch-redraw.patch) · [解説](0212-gdc-master-pitch-redraw.md) | バグ修正 | 文字側の行幅だけを変更しても次の画面に反映されるように修正 | Refresh text immediately after changing master pitch |
| [0213](0213-text-wide-underline.patch) · [解説](0213-text-wide-underline.md) | バグ修正 | 倍幅文字の描画領域の右端で下線に未設定の色が使われる問題を修正 | Use the last populated colour for the double-width underline |
| [0214](0214-text-cursor-shape.patch) · [解説](0214-text-cursor-shape.md) | バグ修正 | カーソルを移動せずに高さや位置を設定しても次の画面に反映 | Repaint a stationary cursor when its raster limits change |
| [0215](0215-bios-floppy-padding.patch) · [解説](0215-bios-floppy-padding.md) | バグ修正 | セクタ途中で書き込みを終えたときに以前のデータが残る問題を修正 | Zero the unused tail of a partial floppy BIOS write |
| [0216](0216-bios-floppy-result-id.patch) · [解説](0216-bios-floppy-result-id.md) | バグ修正 | 最終セクタの次の番地と転送したヘッドを区別し、転送不足を通知 | Report the next floppy ID, last transfer head and early end of cylinder |
| [0217](0217-bios-floppy-mode-bits.patch) · [解説](0217-bios-floppy-mode-bits.md) | バグ修正 | 640 KB 用の片面・両面とトラック密度を 4 台それぞれに反映 | Apply all four floppy side and track density settings from AL |
| [0218](0218-bios-floppy-id-wrap.patch) · [解説](0218-bios-floppy-id-wrap.md) | バグ修正 | フロッピーで ID を一周分読むと勝手に隣のトラックへ進む問題を修正 | Keep repeated BIOS READ ID calls on the selected floppy track |
| [0219](0219-bios-floppy-request-eot.patch) · [解説](0219-bios-floppy-request-eot.md) | バグ修正 | 以前の FDC 操作のセクタ数で別のディスクへの転送が失敗する問題を修正 | Keep an old FDC end-of-track value out of BIOS transfers |
| [0220](0220-gdc-attribute-splits.patch) · [解説](0220-gdc-attribute-splits.md) | バグ修正 | 属性色表示で行を繰り返すと画面の切替位置がずれる問題を修正 | Count scanlines at graphics splits in attribute colour mode |
| [0221](0221-gdc-text-mode-redraw.patch) · [解説](0221-gdc-text-mode-redraw.md) | バグ修正 | 40 桁切替や縦線と簡易グラフィックの切替時に既存の文字も更新 | Refresh text on column and semigraphics mode changes |
| [0222](0222-gdc-attribute-pages.patch) · [解説](0222-gdc-attribute-pages.md) | バグ修正 | 属性色の変更やパレットによる表示切替を裏画面にも反映 | Refresh cached attribute colours on both graphics pages |
| [0223](0223-gdc-text-output-mix.patch) · [解説](0223-gdc-text-output-mix.md) | バグ修正 | 文字表示を切り替えた後に以前の色が残る問題を修正 | Rebuild graphics when text output changes the mono renderer |
| [0224](0224-i286-shift-results.patch) · [解説](0224-i286-shift-results.md) | バグ修正 | V30 の大きなシフト回数と、両 CPU の回転後のフラグを修正 | Use the full V30 shift count and match both chips’ shift and rotate flags |
| [0225](0225-i286-shift-cycles.patch) · [解説](0225-i286-shift-cycles.md) | バグ修正 | 286 でシフト回数の上位 3 ビットによる余分な待ち時間を解消 | Charge only the effective 286 shift and rotate count |
| [0226](0226-gdc-sync-pitch.patch) · [解説](0226-gdc-sync-pitch.md) | バグ修正 | 同期の設定後も古い行幅が残り、次の行の位置がずれる問題を修正 | Reload pitch from active line width on SYNC and RESET |
| [0227](0227-gdc-vsync-irq-edge.patch) · [解説](0227-gdc-vsync-irq-edge.md) | 機能追加 | 垂直同期の開始時と終了時から IRQ2 の位置を選択 | Select the leading or trailing edge of vertical sync for IRQ2 |
| [0228](0228-gdc-restore-clock.patch) · [解説](0228-gdc-restore-clock.md) | バグ修正 | 表示幅の変更中に保存すると復元後の水平帰線がずれる問題を修正 | Preserve the current raster timing when restoring a pending SYNC change |
| [0229](0229-gdc-raster-edge.patch) · [解説](0229-gdc-raster-edge.md) | バグ修正 | 帰線の境界をまたいで読んだ同期と帰線の状態を修正 | Read GDC status consistently across pending raster edges |
| [9001](9001-rs-voodoo2-retrace.patch) · [解説](9001-rs-voodoo2-retrace.md) | バグ修正 | 同期信号の立ち上がりで Voodoo2 の画面切り替えを1回だけ進める | Advance Voodoo2 swaps once at the start of the GDC sync pulse |
| [9002](9002-rs-x87-status.patch) · [解説](9002-rs-x87-status.md) | バグ修正 | RS の x87 でも実数・整数の保存と比較で状態語を正しく更新する | Share x87 store and comparison status with the RS core |

[旧0010](retired/0010-ymfm-opl3-key-request.patch)（[解説](retired/0010-ymfm-opl3-key-request.md)）は、[新しいOPL3のキー処理](../../Sources/NP2Core/ymfm/np2_opl.cpp)への移行時に廃止しました。The OPL3 adapter supersedes the retired 0010 patch.

各パッチのヘッダーに対象ファイル、理由、上流への報告状況を記載しています。パッチとコピーには、変更したファイルの[上流のライセンス](../../THIRD-PARTY-NOTICES.md)が適用されます。

[コアの比較試験](../../Docs/ja/performance.md)で基準版から外す高速化パッチは `NNNN-perf-what.patch` と命名します。`Scripts/benchmark-core` はファイル名で対象を選びます。0011 の V30 修正と 0025 のシングルステップ修正は両方の版に入ります。

[0028](0028-fmgen-quiet.patch) も高速化ですが、オプション音源の fmgen 用です。コアの比較では残し、[音源の比較](../../Scripts/benchmark-sound)では基準版から外します。

[0188](0188-ia32-x87-store-rounding.md) は 0180・0187 の保存処理を 0106 有効時だけ短縮します。基準版では通常の変換を使います。単体で書き出す高速化パッチには含めません。

0188 needs 0180 and 0187 and runs only with 0106 enabled. The reference build uses the ordinary conversion. The standalone export omits 0188.

RS では、ファイル名に `-rs-` を含む変更もコアの基準版から外します。 共通パッチの後で適用する RS 専用の差分には 9000 番台を使います。通常版で番号が増えても適用順を保てます。

## 上流に適用する / Standalone patch

NP2AのIA-32版では以下の3件を有効にしています。他の移植先ではコンパイラのオプションで選択できます。0106の[演算ヘッダー](../../Sources/NP2Core/port/include/np2a_x87_math.h)は書き出したパッチに含まれます。0100や0105などの修正は別途適用できます。

NP2A enables these three optimisations for IA-32. Other ports can select them with compiler flags. The exported patch includes the [arithmetic header](../../Sources/NP2Core/port/include/np2a_x87_math.h) for 0106. Correctness fixes such as 0100 and 0105 are available separately.

| Patch | Compiler | Flag | 対象 / Scope |
| --- | --- | --- | --- |
| 0078 | C | `-DNP2A_EGC_FILL` | EGCの塗りつぶし / EGC fills |
| 0099 | C | `-DNP2A_REP_PAGES` | 連続するRAMページの転送 / Contiguous RAM transfers |
| 0106 | C++ | `-DNP2A_X87_MATH` | x87の演算 / SoftFloat3 with `__uint128_t` |

NP2Aのルートで[書き出しスクリプト](../../Scripts/export-core-patch)を実行すると、高速化だけをまとめたパッチができます。パッチ先頭の `Base-commit` と同じ版の、変更のない別のNP2kai作業ツリーを指定してください。NP2A内の `Vendor/NP2kai` は変更しません。分割版の高速化パッチとの重複適用はできません。

ファイル名に `-rs-` が入る差分はRS専用のため、この書き出しには入りません。

From the NP2A root, [export](../../Scripts/export-core-patch) the optimisations as one patch. Replace the path below with a separate clean NP2kai checkout at the patch's `Base-commit`. Leave NP2A's submodule intact. Apply either the combined patch or the individual performance patches once.

```sh
upstream=/path/to/NP2kai
Scripts/export-core-patch > NP2kai-performance.patch
git -C "$upstream" apply --check "$PWD/NP2kai-performance.patch"
git -C "$upstream" apply "$PWD/NP2kai-performance.patch"
```

V30選択の修正は独立しています。必要な場合のみ次も適用します。各パッチは `git apply -R` で個別に戻せます。

The V30 selection fix is optional and independent. Apply it separately if needed. Use `git apply -R` to undo either patch.

```sh
git -C "$upstream" apply --check "$PWD/Patches/NP2kai/0011-i286-preserve-v30-on-reset.patch"
git -C "$upstream" apply "$PWD/Patches/NP2kai/0011-i286-preserve-v30-on-reset.patch"
```

### 音源パッチ / Sound patch

[CMake・Libretro 用のビルド差分](build/ymfm-fix.patch) · [解説](build/ymfm-fix.md)

[ymfm-fixのヘッダー差分と設計資料 / Header patches and design notes](../ymfm-fix/README.md)

`Scripts/export-sound-patch --fmgen-optimisation`で、上流への音源パッチを単独で生成できます。依存先のymfm-fix、ビルド方法、fmgenを選ぶ条件は[FM音源](../../Docs/ja/sound.md)を参照してください。

`Scripts/export-sound-patch --fmgen-optimisation` produces the standalone sound patch. The [sound guide](../../Docs/en/sound.md) covers the ymfm-fix revision, build commands and optional fmgen terms.

### シングルステップの修正 / Single-step fix

NP2Aは[0025](0025-i286-single-step.patch)を標準で適用します。80286とV30でトラップフラグを再設定した際に、次の命令の実行前に割り込みが入る問題を修正します。上流に適用する場合は、高速化パッチ、V30選択の修正とは独立して選べます。[再現手順と検証結果](../../Docs/upstream-reports/9-i286-single-step.md)も参照してください。

NP2A includes [0025](0025-i286-single-step.patch) by default. It corrects early INT 1 delivery when TF is rearmed on the 80286 or V30. For upstream builds, apply it independently of the optimisations and the V30 reset fix. See the [test and rationale](../../Docs/upstream-reports/9-i286-single-step.md).

```sh
git -C "$upstream" apply --check "$PWD/Patches/NP2kai/0025-i286-single-step.patch"
git -C "$upstream" apply "$PWD/Patches/NP2kai/0025-i286-single-step.patch"
```

### SDL3で両コアをビルドする / Build both SDL3 targets

macOS arm64での例です。CMake、Ninja、SDL3、SDL3_ttfを使用します。上の手順でパッチを適用した作業ツリーを指定します。

Example for macOS arm64 with CMake, Ninja, SDL3 and SDL3_ttf. Use the patched checkout from the previous step.

```sh
cmake -S "$upstream" -B "$upstream/build-sdl3" -G Ninja -DCMAKE_BUILD_TYPE=Release \
  '-DCMAKE_C_FLAGS_INIT=-DNP2A_EGC_FILL -DNP2A_REP_PAGES' -DCMAKE_CXX_FLAGS_INIT=-DNP2A_X87_MATH \
  -DBUILD_WX=OFF -DBUILD_X=OFF -DBUILD_SDL=ON -DUSE_SDL=3 \
  -DBUILD_I286=ON -DUSE_NETWORK=OFF
cmake --build "$upstream/build-sdl3" --target sdlnp2kai sdlnp21kai
```

NP2Aのルートで [Scripts/test-core-patch](../../Scripts/test-core-patch) を実行すると、上流のLibretro版で高速化パッチの適用前後を[自動比較](../../Docs/ja/performance.md#np2kai単体での検査)できます。`--sdl3` を付けるとSDL3版で3種類のCPUを検査します。

Run [Scripts/test-core-patch](../../Scripts/test-core-patch) from the NP2A root to [compare upstream Libretro builds](../../Docs/en/performance.md#test-the-patch-on-upstream-np2kai) with and without the exported patch. Use `--sdl3` to check all three CPUs with the SDL3 executables.

## パッチを追加する

1. 移植固有の機能は[移植層](../../Sources/NP2Core/port/)に実装します。不具合の修正や高速化は目的ごとに分け、原則としてコアが直接コンパイルするソースを対象にします。ヘッダーの変更は、参照元と検索順を `Scripts/patch-upstream` が個別に検査するものに限ります。`sound/fmgen`で許可するパッチは、[変更表記](../../Notices/fmgen/NP2A.txt)のある0028と0032に限定しています。
2. 元ファイルを作業用にコピーし、既存のパッチが同じファイルを変更している場合は先に適用します。この状態と修正後の差分を上流と同じ改行で作ります。ファイル名順に適用できるよう`NNNN-what.patch`とし、[下記の共通書式](#format)で英語のヘッダーを付けます。
3. [Package.swift](../../Package.swift)の`NP2A-PATCHED-SOURCES`に上流ルートからの相対パスを1回だけ追加します。
4. [書式](#解説の書式)に沿って同名の解説を作り、[一覧](#パッチ一覧)に差分と解説のリンク、種別、日英の要約を追記します。
5. [適用順と確認する動作](review.md)に前提と試験方法を追記し、[検査](#checks)を実行します。差分、解説、適用済みコピー、ソース一覧と生成ファイルを一緒に確認します。

[Scripts/patch-upstream](../../Scripts/patch-upstream)は名前順にパッチを適用し、コピーの置き場所に合わせて相対インクルードを調整します。`--check`は書き込まずに、パッチの適用可否、コピーの全バイト、ソース一覧を照合します。コピーの直接編集は再生成時に上書きされます。

### 解説の書式

差分の隣に、拡張子だけを `.md` に替えた日本語の解説を置きます。[0001 の例](0001-opna-reset-fmgen-leak.md)と同じく各項目は短い一文にします。適用の前提や詳しい測定記録は [review.md](review.md) と個別の試験資料にまとめます。

```markdown
# NNNN 短い題名（種別）

- **効果**　どの条件で何が改善するかを書きます。
- **変更点**　その効果を生む処理を一つ説明します。
- **確認**　試す操作と期待する結果を書きます。

[差分](NNNN-what.patch) · [適用順と試験](review.md#該当する節のアンカー) · [一覧](README.md#パッチ一覧)
```

- 一覧の先頭セルは `[NNNN](NNNN-what.patch) · [解説](NNNN-what.md)` とし、題名の番号と種別を一覧に合わせます。
- 高速化では対象の処理と条件を示し、未測定の倍率や互換性は断定しません。
- `Scripts/test-patch-order --notes-only` で書式と相互リンクを確認できます。通常の順序検査でも同じ確認を行います。

## 上流更新と廃止

[Scripts/bump-upstream](../../Scripts/bump-upstream)で更新する際も同じ順序で適用します。
[NP21/W の先行修正](np21w.md) は、適用できた場合も関連ファイルの変更を確認します。`Scripts/review-np21w` で、候補から重複するパッチを仮に外した結果を照合できます。

| 結果 | 対応 |
| --- | --- |
| `applies` | 新しい上流ファイルからコピーを再生成 |
| `applies, hunks moved` | 表示されたファイルと差分の位置を確認。先行パッチでも行はずれるため、[個別の適用順](review.md)と一括適用で内容が合えば公開済みの差分はそのまま使う |
| `upstream has it` | 上流に同じ変更があることを確認して廃止 |
| `conflict` | 上流の修正で解決したか確認し、必要なら新しい版で差分を作り直す |

廃止時は差分と解説を一緒に削除し、一覧と試験表の行を外します。記録として残す場合は両方を `retired/` へ移し、リンクも更新します。ほかのパッチが触れないファイルだけをソース一覧から外します。再生成で不要なコピーも削除されます。

## English

[NP21/W overlap review](np21w.md) lists backports and related fixes. `Scripts/review-np21w <kai-commit>` flags changed files even if every patch still applies. Add `--without 0117 0142` to compare the entire patched series at the pin with the candidate after omitting just those two patches. This comparison does not change either checkout.

The [review table](review.md) gives a tested application order for each patch and lists the behaviour to exercise. Run `Scripts/test-patch-order 0148` to apply and reverse the font change in a temporary directory. Run `Scripts/test-font-transfer` to compare the character data with NP2kai.

The [patch index above](#パッチ一覧) lists changes to the pinned NP2kai sources in application order. Select a number for the diff or the adjacent 解説 link for a brief Japanese note on its effect, implementation and verification. The type gives the primary purpose. Keep `Vendor/NP2kai` pristine. Both cores compile the [checked-in copies](../../Sources/NP2Core/patched/). Patches and copies retain the [original file licences](../../THIRD-PARTY-NOTICES.md).

Name optimisations excluded from the [core reference build](../../Docs/en/performance.md) `NNNN-perf-what.patch`. `Scripts/benchmark-core` selects patches by filename. Both builds include the V30 reset and repeated single-step fixes.

[0028](0028-fmgen-quiet.patch) speeds up the optional fmgen engine. Both core builds keep it. [The sound benchmark](../../Scripts/benchmark-sound) omits it from its reference build.

The RS branch also leaves all `-rs-` patches out of the core reference build and the standalone upstream export.

1. Put port-specific features in the [port layer](../../Sources/NP2Core/port/). Use one patch per fix or optimisation. Target directly compiled sources. A header requires explicit checks of all includers and search paths in `Scripts/patch-upstream`. The only accepted changes in `sound/fmgen` are 0028 and 0032, accompanied by their [change notice](../../Notices/fmgen/NP2A.txt).
2. Work on a scratch copy. Apply earlier patches touching the file first. Diff that baseline against your fix, preserving upstream line endings. Choose a `NNNN-what.patch` filename in application order and prepend the English header below.
3. List each affected path once in `NP2A-PATCHED-SOURCES` in [Package.swift](../../Package.swift), relative to the upstream root.
4. Add a Japanese note beside the patch with the same basename, using the [three-point template](#解説の書式). Link both files from the index and add the type and bilingual summary.
5. List prerequisites and checks in the [review table](review.md). Run `Scripts/test-patch-order --notes-only` for a quick format and link check, then run the [full checks](#checks).

[Scripts/patch-upstream](../../Scripts/patch-upstream) applies patches in filename order and adjusts relative includes in the copies. Direct edits to the copies are overwritten. With `--check` it verifies applicability, every byte of each copy and the manifest without rewriting anything.

When [updating upstream](../../Docs/en/maintenance.md), `applies` means the copy can be regenerated. For `applies, hunks moved`, check the reported file and hunk in both the [review sequence](review.md) and the full series. Keep released patches intact if earlier edits only shifted the lines. For `upstream has it`, verify the upstream change and retire the patch. On `conflict`, check whether the new code fixes the problem, then retire or rework the patch.

Retire the patch and its note together, remove both table entries and update any links to archived copies. Remove only paths untouched by remaining patches from the source list. Regenerating removes the obsolete copies.

## Format

```text
Subject: <file>: <what the patch does>
Upstream-Status: not reported | reported <URL> | fixed upstream in <commit>
Since: <introducing upstream commit, if known>

What: <the change>
Why: <the problem and how it was observed>
```

```sh
diff -u -L "a/$path" -L "b/$path" "$before" "$after"
```

## Checks

```sh
Scripts/patch-upstream
Scripts/patch-upstream --check
Scripts/test-patch-order
Scripts/test-font-transfer
Scripts/benchmark-core --repeat 0
Scripts/port-contract
swift build
swift test
Scripts/build-mac --test
```

[Mac版のビルド](../../Docs/ja/build.md) · [Mac build guide](../../Docs/en/build.md)

Copyright (c) 2026 shunnag. This README is covered by the [MIT licence](../../LICENSE).
