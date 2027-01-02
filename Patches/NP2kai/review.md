# NP2kaiの変更を個別に確認する

[変更内容と英訳](README.md) · [上流向けの報告案](../../Docs/upstream-reports/README.md)

対象のNP2kaiは `5939e0c6d5985c4c08fc70f289a83290e5d3e6f7` です。番号は[パッチ一覧](README.md#パッチ一覧)と同じです。番号を開くと、対象ソース、変更理由、報告状況と差分を読めます。

## 表の使い方

- 「先に当てる番号」は、未変更のNP2kaiからその行を再現するために実際に確認した順序です。行ごとに最初から始め、記載の順に各1回、最後に左端の差分を当てます。先行番号をさらに展開する必要はありません。横線は単独で適用できることを示します。
- 先行差分には、周囲の文脈を合わせるためだけの変更も含まれます。列挙した差分がすべて機能上必要とは限りません。上流への提案時には変更したい処理だけを見直し、対象版の前後の行に合わせて独立した差分を用意します。
- 「確認する動作」は移植先での検査項目です。行ごとに上流版をビルドして動作を保証するものではありません。各節の試験はNP2A側での再現の入口です。特に外部音源、専用ヘッダー、ポート側のコールバックはビルド条件も確認してください。

```sh
Scripts/test-patch-order 0146 0147 0148
Scripts/test-patch-order
Scripts/patch-upstream --check
```

[順序の検査](../../Scripts/test-patch-order)はNP2kaiのGitオブジェクトから一時ディレクトリに対象ファイルを復元し、順に適用してから逆順で外し、改行を含め元のバイト列に戻ることを検査します。番号を省くと全行の検査に加え、共通差分だけの組み合わせも検査します。`Vendor/NP2kai` と管理中のコピーは書き換えません。コピーの再現性とインクルードの検査には最後のコマンドを使います。

**For upstream review.** Start each row at the revision above. Apply the middle column once from left to right, then the patch linked at the left. A dash means it applies on its own. Some predecessors supply only diff context. The check verifies application and byte-for-byte reversal. Check the build requirements in the patch headers and exercise the behaviour on the target port before proposing a change. See the [English index](README.md#パッチ一覧).

## 実機ROMとフォント

[ROMの選択](../../Docs/ja/disks.md#romと保存ファイル) · [フォントの検査](../../Scripts/test-font) · [メモリ経由との比較](../../Scripts/test-font-transfer)

上流向けに[GP-IBの再現手順](../../Docs/upstream-reports/10-gpib-reset.md)、[ROMの選択方法](../../Docs/upstream-reports/11-select-roms.md)、[フォント転送の仕組み](../../Docs/upstream-reports/12-font-transfer.md)を分けて記載しました。`0148` の転送部分だけを調べるには `Scripts/test-font-transfer --sanitize` を実行します。2種類の合成字形と64通りの読み込み指定を組み合わせて、変更前のファイル読み込みと変更後の2経路で文字データ全体を照合します。

| 差分 | 先に当てる番号 | 確認する動作 |
| --- | --- | --- |
| [0146](0146-gpib-reset-open.patch) | — | GP-IBスイッチのオンとオフ、正しい長さと短いROMでリセットを繰り返し、開いた回数と閉じた回数を照合する。 |
| [0147](0147-optional-external-roms.patch) | 0146 | システムとIDEは既存フラグで選ぶ。追加の各グループをオフにし、別名や代替ファイルでも読まれないこと、述語を持たないポートの従来動作を確認する。 |
| [0148](0148-memory-font.patch) | 0146 0147 | 読み取り専用のフォルダに古い `font.tmp` を残し、ANK・漢字の部分読み込み、外字、フォント変更後の字形を調べる。メモリ生成を使わない構成でも確認する。 |
| [0149](0149-rom-complete-read.patch) | 0146 0147 | 規定長の前後で各 ROM を入れ替え、読めないときの領域全体をファイルなしと比較する。音源の汎用名への切り替えと SCSI の可変長も別に確認する。 |
| [0150](0150-pci-rom-window.patch) | 0146 0147 | PC-9821 で PCI と IDE に別の合成データを与え、063Ch の各値、両端をまたぐ命令取得と書き込み、PCI 無効化、温間リセット、選択中の保存復元を試す。 |
| [0152](0152-optional-rom-load-events.patch) | 0146 0147 0148 0149 | 合成 ROM のバイト数と選択を変え、リセット時の通知とメモリを照合する。外部フォントと内蔵字形の混在、サウンド ROM の代替名、保存状態の復元も確認する。 |

## 音源とPCM

[ymfm-fix](../../Scripts/test-ymfm) · [fmgen](../../Scripts/test-fmgen) · [機器](../../Scripts/test-core-devices) · [音源差分の書き出し](../../Scripts/export-sound-patch)。`0027` は外部ライブラリと移植層を一緒に用意します。`0010` は[廃止済み](retired/0010-ymfm-opl3-key-request.patch)です。

| 差分 | 先に当てる番号 | 確認する動作 |
| --- | --- | --- |
| [0001](0001-opna-reset-fmgen-leak.patch) | — | fmgenで音源を繰り返しリセットし、前回のチップとADPCM領域が解放されることを確認する。 |
| [0002](0002-opl3-bind-one-generator-with-mame.patch) | — | YMF262の同じ音符をMAME有効・無効で再生し、発音の重なりと二重登録を調べる。 |
| [0003](0003-sound-room-for-32-streams.patch) | — | 多音源構成で16本を越えてミキサーに登録し、後から追加した信号と上限時の扱いを確認する。 |
| [0005](0005-oplgen-decay-end.patch) | — | OPLの減衰を無音まで進め、次の発音と停止位置を確認する。 |
| [0006](0006-opl-restore-held-notes.patch) | — | YM3812とY8950で鍵盤を押したまま保存し、別のマシンに復元して持続音とリズムを聴き比べる。 |
| [0026](0026-perf-pcm-queue.patch) | — | PCMを一部だけ消費して次を書き込み、未消費のステレオフレームの順序と長さを比較する。 |
| [0027](0027-ymfm-fix.patch) | 0001 | 各OPN系とOPL3で同じ時刻にレジスタを書き、クロック、割り込み、PCM、状態復元を照合する。 |
| [0028](0028-fmgen-quiet.patch) | — | fmgenで減衰表のゼロになる境界をまたぎ、切り替え直前と無音区間のPCMを照合する。 |
| [0029](0029-little-orchestra.patch) | — | Little Orchestra LでYM2203のFMとSSGを別々に鳴らし、左右とリセット後の接続を確認する。 |
| [0030](0030-ymfm-prescaler.patch) | — | YM2203とYM2608で2Dh〜2Fhのアドレスだけを書き、データ書き込み前に分周が切り替わるか確認する。 |
| [0031](0031-fmgen-split.patch) | 0001 0027 | Little Orchestra LとMultimedia OrchestraでFMとSSGの固定出力を分離し、逆側への混入を調べる。 |
| [0032](0032-fmgen-psg-state.patch) | — | fmgenのPSGで初回リセットと復元直後にカウンタとエンベロープを比較する。 |
| [0033](0033-wss-no-opna.patch) | — | 118系のPCM専用設定で使用しないOPNAの登録を調べ、FMを使う設定にも戻す。 |
| [0034](0034-fmgen-restore-volume.patch) | — | ADPCM再生中に保存し、音量を変えて読み込んだ後に現行ミキサーの利得が反映されるか確かめる。 |
| [0035](0035-opna-mixer.patch) | 0001 0027 | マスター音量を下げてリセットし、各パートへの二重適用とWaveStarの音源切り替えを確認する。 |
| [0036](0036-fmgen-board-capabilities.patch) | 0001 0027 0035 | 各ソケットで実装するSSG・リズム・ADPCM-Bだけが鳴るかを音源ごとに確認する。 |
| [0037](0037-fmgen-state-check.patch) | — | 互換性のない音源の状態を読み込ませ、事前検査で止まり、実行中の状態が変わらないことを確かめる。 |
| [0135](0135-wss-play-count.patch) | — | CS4231でDMAとPIOを切り替え、再生カウントが0と1のときのフレーム数と割り込み位置を比べる。 |
| [0136](0136-wss-interpolate.patch) | — | PCMリングの末尾に1フレームだけ残し、補間に使う終端値と回り込み後の左右を確認する。 |
| [0178](0178-tms3631-signed-level.patch) | — | 音量 0～15 の全組み合わせで最大 ±1,920 までを比較。整数診断で起動時の負数シフトが出ないことを確認。 |
| [0192](0192-beep-signed-level.patch) | — | Scripts/test-core-devices。位相、4 段階の音量、左右への加算、無音時のカウンタを確認。 |

## 起動・ディスク・PCI

[デバイスの試験](../../Scripts/test-core-devices)。未変更のディスクは読み取り専用にし、書き込みやリセットには複製を使います。

| 差分 | 先に当てる番号 | 確認する動作 |
| --- | --- | --- |
| [0004](0004-diskdrv-scsi-paths.patch) | — | SCSIの接続を別のファイルと空欄へ変更し、再起動後の各IDで古いパスが再利用されないか確認する。 |
| [0007](0007-diskdrv-failed-floppy.patch) | — | 挿入に失敗したFDの待ち状態と通知を調べ、続けて読み取り可能なFDを挿入する。 |
| [0008](0008-newdisk-initial-sectors.patch) | — | 新規THDとVirtual98の先頭セクタ、申告容量、最終セクタまでの読み出しを確認する。 |
| [0009](0009-newdisk-one-megabyte.patch) | — | 1 MBのNHD・HDIを作成して開き直し、ヘッダーの形状と最終セクタを照合する。 |
| [0080](0080-ia32-ide-work-byte.patch) | — | IDE作業領域とその隣への同じ書き込みを、ページキャッシュの初回と再利用時で比較する。 |
| [0108](0108-device-state.patch) | — | Cirrus・PCIを有効にして別プロセスで保存と復元を行い、アドレスの再構築と次フレームを比べる。 |
| [0117](0117-ide-init.patch) | — | IDE初期化コマンドをドライブあり・なしで実行し、デバイスの選択と終了ステータスを確認する。 |
| [0121](0121-pci-find.patch) | — | 同じ識別子のPCI機器を複数登録し、SIを0、1、該当なしの順に変えて返却先を比べる。 |
| [0123](0123-pci-header.patch) | — | PCIタイプ0の先頭64バイトと、その次の領域へのアクセスを分けて照合する。 |
| [0127](0127-pci-function.patch) | — | 機能番号0と未実装番号を読み分け、PCI BIOS経由で許可されたレジスタを書き戻す。 |
| [0137](0137-atapi-read-cd.patch) | — | Mode 1とXAで複数セクタをREAD CDし、選択した成分と長さ、トラック終端、読み出し失敗後の状態を確かめる。 |
| [0141](0141-atapi-cd-parity.patch) | 0137 | 既知の正常なMode 1とXA Form 1の生セクタを使い、PとQを片方ずつ変えた複製の読み取り結果を比べる。 |
| [0142](0142-scsi-boot-keys.patch) | — | SCSIのみで起動しTabで選択画面に入る。IDE・SASIを併用した場合に待ち時間が重ならないか確認する。 |
| [0144](0144-hostdrv-dos3-create.patch) | — | DOS 3でファイルを作成し、返されたハンドルを閉じずに書き込み、先頭へ戻して読み出す。 |
| [0165](0165-boot-keyboard-event.patch) | 0142 | 0142 の上で、キーボードより先に表示イベントが来る条件と、転送がない条件を比較。SENSE 後は待たない。 |
| [0202](0202-bios-disk-verify.patch) | — | AH=01h と 21h を使い、2 番目のセクタでの失敗、再試行回数、ES:BP の内容を確かめる。 |
| [0203](0203-bios-disk-read-retry.patch) | 0202 | AH=06h と 26h で 2 セクタ目だけを失敗させ、読み取り順と残るデータを比較する。 |
| [0204](0204-bios-disk-addresses.patch) | — | 255 ヘッドの IDE で DH または DL に FFh を渡し、次の位置を読み書きしないことを確認する。 |
| [0205](0205-bios-scsi-sense-heads.patch) | — | AH=84h の DH と CX を確認し、AH=24h で変更した設定が上書きされないことも調べる。 |
| [0206](0206-disk-image-transfer-range.patch) | — | 固定 VHD の末尾で 512 と 513 バイトを比較。範囲外の初期化でも画像を伸ばさないことを確認する。 |
| [0207](0207-disk-image-geometry.patch) | — | HDI と NHD の開始位置、他形式のセクタ総数、サイズ値の境界を照合する。 |
| [0215](0215-bios-floppy-padding.patch) | — | 2HD の 1,024 バイト単位で先頭 37 バイトを書き、残りが 0、隣接セクタは変更なしになることを確認する。 |
| [0216](0216-bios-floppy-result-id.patch) | — | 単一・複数トラック指定で結果の C/H/R/N と ST0 の HD を比較し、シリンダを超えた転送が 30h で止まることを確認する。 |
| [0217](0217-bios-floppy-mode-bits.patch) | — | AX=0E15h、8E1Ah の順に設定し、0493h が A5h となりドライブ選択や 05CAh が変わらないことを確認する。 |
| [0218](0218-bios-floppy-id-wrap.patch) | — | 2HD のシリンダ 76 で最初だけシークし、その後の READ ID がヘッドもシリンダも変えずに一周することを確認する。 |
| [0219](0219-bios-floppy-request-eot.patch) | — | EOT=18 の直後に 8 セクタの 2HD へ BIOS で書き、FDC 直接操作の範囲検査が維持されることも確認する。 |

## 画面・入力

[EGC・GDC の実機情報と修正の根拠](../../Docs/ja/display-evidence.md)には、実測された機種差、仕様書の該当箇所と実機で確かめたい点をまとめました。実機での `/C` は [N98 第7版以降](../../Docs/ja/dos.md)を使います。第8版の `/E` は CPU の先読み、[`/B`](../../Docs/upstream-reports/24-gdc-figures.md#observing-gdc-writes-in-extended-mode) は GDC の書き込みと後続 5 ワードを記録します。

[VRAMの差分を分ける](../../Docs/upstream-reports/8-vram-access.md) · [移植版との比較](../../Scripts/test-core-patch)。画面の最終色に加えて、次のフレームへ残る更新範囲とウェイトも比較します。

| 差分 | 先に当てる番号 | 確認する動作 |
| --- | --- | --- |
| [0016](0016-perf-planar.patch) | — | 16セル境界の前後で各プレーンを1ビットずつ変更し、arm64と従来の展開結果を比べる。 |
| [0017](0017-perf-palette.patch) | — | 16通りのパレット番号とその並べ替えでRGB16・RGB32両方の変換を照合する。 |
| [0019](0019-perf-extended-video.patch) | — | PC-9821の256色で1セルだけ変えた場合と連続範囲を変えた場合のパレット反映を比べる。 |
| [0023](0023-perf-vram-dword.patch) | — | 両VRAMページで最上位ビットを立てた32ビット値を読み、境界と2回分のワード待ちを確認する。 |
| [0040](0040-perf-dirty-planes.patch) | 0016 | 1セル、離れた数セル、混在タイルを続けて更新し、書き換えないセルと更新フラグも比べる。 |
| [0041](0041-perf-mixed-palette.patch) | 0017 | 文字と図形が重なる色、文字が透ける色を交互に置き、合成後の色を従来処理と照合する。 |
| [0078](0078-perf-egc-fill.patch) | 0013 0014 0015 | EGCの同値の16ビット書き込みを反復し、シフト・マスク・境界を変えて元の処理に戻る条件を見る。 |
| [0109](0109-absolute-mouse.patch) | — | 絶対位置の正規化座標と画素座標を別々に取得し、取得不能時の空応答も試す。 |
| [0110](0110-cirrus-scanout.patch) | — | Cirrusの各パックドピクセルモードでピッチと表示開始位置を変え、先頭と末尾の色を比較する。 |
| [0111](0111-perf-disabled-cirrus.patch) | 0012 0013 0021 0022 | Cirrusを無効にしたときの旧BAR範囲のRAM読み書きと、再有効化後のデバイスアクセスを試す。 |
| [0118](0118-perf-cirrus-packed.patch) | — | 同じワードとダブルワードをバイト単位でも書き、バンクや行をまたぐ場合の画面を照合する。 |
| [0157](0157-gdc-cursor-fifo.patch) | — | 両 GDC の CSRR を 1 バイトずつ読み、FIFO が空になる時点と MASK の結果を確認する。 |
| [0158](0158-gdc-write-data.patch) | — | 0157 のマスク読み出しと併せ、WDAT の 4 演算、バイト選択、方向、繰り返し後の位置を比べる。 |
| [0159](0159-gdc-read-data.patch) | 0158 | RDAT を上下各バイトとワードで試し、次の命令での中断と未読データの保存・再開を確認する。 |
| [0160](0160-gdc-72020-wmask.patch) | 0157 0158 0159 | WMASK と通常の MASK の組み合わせ、PN 有効時の CSRW 第 4 バイト、CSRR と RESET を両チップで比べる。 |
| [0163](0163-gdc-vsync-pulse.patch) | — | NP21/W の[実機調査](https://simk98.github.io/np21w/docs/vsync.html)の多数派を採用。時間は N98、IRQ2 の位置は [VSIRRCHK](../../Docs/ja/dos.md#vsirrchk-で同期と割り込み要求を比べる) で確認。Kai が同等の変更を取り込めば外す。 |
| [0164](0164-gdc-blanking-clock.patch) | 0163 | [μPD7220AD の出力波形](../../Docs/ja/display-evidence.md#μpd7220ad-の出力波形)と 24 kHz の設定を比較。VH は両ポートで独立に切り替え、旧保存状態の読み出しも試す。 |
| [0191](0191-ia32-bios-text-writes.patch) | — | Scripts/test-core-devices。文字と属性のバイト、更新印、メモリスイッチを照合。 |
| [0193](0193-gdc-figure-defaults.patch) | — | VECTW の全項目を設定した後、描画せずに方向だけ再指定し、省略した各項目を見る。 |
| [0194](0194-gdc-line-steps.patch) | 0157 0158 0159 0160 | DC だけを短くした線と途中から描く線を全 8 方向で調べ、CSRR の 5 バイトも比較する。 |
| [0195](0195-gdc-charger-planes.patch) | 0157 0158 0159 0160 0194 | 7Ch の下位 4 ビットを変え、互換モード 2 種類の描画と WDAT、EGC 拡張の切り替えを確かめる。`N98 /B` で FIGD と WDAT の境界を CPU の結果と比べる。 |
| [0196](0196-egc-mode-gate.patch) | — | N98 第7版の /C で 09A0h のモードが 0、1、1、0 と変わるか確認する。拡張解除の前に 04A0h を FFF0h にする。 |
| [0197](0197-gdc-rectangle-path.patch) | 0157 0158 0159 0160 0194 | DC=3、D=8、D2=26 の反転枠で四隅が残るか確かめ、行幅と方向を変えて繰り返す。 |
| [0198](0198-gdc-arc-radius.patch) | 0157 0158 0159 0160 0194 0197 | D=7、D2=14、DC=6、DM=1 の円弧で 6 点を確認し、位置を指定し直さずに続く点を打つ。 |
| [0199](0199-gdc-character-fill.patch) | 0157 0158 0159 0160 0194 | 背景を白にして非対称の文字を置き換え、傾斜や拡大を変えて模様と CSRR を調べる。 |
| [0200](0200-gdc-tile-words.patch) | 0157 0158 0159 0160 0194 0199 | 左右両方向、斜体、行端とプレーン境界で 1 点ずつ描く場合と結果と待ち時間を比べる。 |
| [0201](0201-gdc-figure-bits.patch) | 0157 0158 0159 0160 0194 0197 0198 0199 0200 | 単一ビットと複数ビットの MASK を使い分け、枠と円弧の位置と書き込み結果を比べる。 |
| [0208](0208-gdc-reset-parameters.patch) | 0157 0158 0159 0160 | 60h と A0h の待ち状態を比べながら、RESET と 8 バイトの設定、START を片側ずつ送る。 |
| [0209](0209-gdc-input-fifo.patch) | 0157 0158 0159 0160 0208 | PRAM を 15 と 16 バイト送り、満杯と空のビット、後続の読み出しを両ポートで照合する。 |
| [0210](0210-gdc-drawing-pitch.patch) | 0157 0158 0159 0160 0194 | PITCH=40 で PH を変え、READ、WRITE、FIGD の後の EAD が 40 または 296 ずつ進むことを確認する。 [N98 第9版の DGD 観測](../../Docs/upstream-reports/27-gdc-reset-pitch.md#dgd-and-vertical-steps)は PH と別に扱う。 |
| [0211](0211-gdc-display-pitch.patch) | 0157 0158 0159 0160 0194 0210 | 128 ワードの行幅と PH を使う行幅で、通常・拡張画面、40・80 桁の文字および属性合成の表示を照合する。 |
| [0212](0212-gdc-master-pitch-redraw.patch) | — | 62h と 60h から文字の行幅を変更し、変更時だけ文字側の再描画フラグが立つことを確認する。 |
| [0213](0213-text-wide-underline.patch) | — | 40 桁モードで内部描画領域の最終文字に下線を引き、8 色と隣接セルへの境界を照合する。 |
| [0214](0214-text-cursor-shape.patch) | 0157 0158 0159 0160 | 点滅を切り、CCHAR の開始行と最終行だけを変更して次の画面の反転位置と再描画範囲を比べる。 |
| [0220](0220-gdc-attribute-splits.patch) | 0157 0158 0159 0160 0194 0210 0211 | 行の反復、上下 3 本の表示位置差、領域別 IM とアドレスの折り返しを両画面・両桁数で通常表示と比較する。 |
| [0221](0221-gdc-text-mode-redraw.patch) | — | ポート 68h の 05h・04h と 01h・00h で、TRAM に触れずに文字幅と縦線が切り替わることを確認する。 |
| [0222](0222-gdc-attribute-pages.patch) | — | 属性合成で表裏を一度表示し、属性だけを変えてから切り替える。緑の選択ビットだけを変えた場合も両画面で確認する。 |
| [0223](0223-gdc-text-output-mix.patch) | 0157 0158 0159 0160 0208 | 文字側の STOP・START、RESET と BIOS の 0Dh・0Ch の後に、属性色の表示を両画面で全描画と比較する。 |
| [0226](0226-gdc-sync-pitch.patch) | — | [行幅の再設定](../../Docs/upstream-reports/27-gdc-reset-pitch.md#active-width-and-pitch)。PITCH が 96 のときに SYNC の第2引数へ 38 を書き、同じ再設定を繰り返しても 40 に戻ることを確認。RESET の検査には 0208、文字側の再描画には 0212 を使用。 |
| [0227](0227-gdc-vsync-irq-edge.patch) | 0163 | [実機調査と同じ VSIRRCHK](../../Docs/ja/display-evidence.md#同じプログラムによる修正前後の比較) で両方の位置を比較。同期中に割り込みを再許可して保存・復元し、設定変更で要求が重複しないことを確認。 |
| [0228](0228-gdc-restore-clock.patch) | — | ビルドには 0163・0164 の走査カウンタが必要。[表示幅の変更中に保存した場合](../../Docs/ja/display-evidence.md#表示幅の変更中に保存した場合)。両ポートの帰線と次の画面の幅、行数、旧形式からの再計算を確認。 |
| [0229](0229-gdc-raster-edge.patch) | 0163 0164 | [帰線境界の読み取り](../../Docs/upstream-reports/34-gdc-raster-edge.md)。60h と A0h でイベントの処理前後の同じクロックを比較。VH、前余白 0、次のイベントがない場合も確認。 |

## タイマ・クロック

[クロック試験](../../Scripts/test-core-clocks)。同じ倍率だけでなく、倍率変更直後と復元直後の最初のイベントも対象にします。

| 差分 | 先に当てる番号 | 確認する動作 |
| --- | --- | --- |
| [0038](0038-perf-vsync.patch) | 0012 0013 0014 0021 0024 | 垂直同期を待つループの途中で表示状態を変え、完了した反復回数と割り込み位置を照合する。 |
| [0060](0060-hrt-resume.patch) | — | 高分解能タイマの分周途中を保存し、復元後の最初のイベントとBIOSの32 Hzカウントを比べる。 |
| [0070](0070-device-clock-products.patch) | — | 高倍率と長い間隔を組み合わせ、デバイスとTSCの積を広い整数で求めた参照値に照らす。 |
| [0071](0071-audio-clock-precision.patch) | — | 音声サンプルとクロック間の往復を続け、PC-98のクロック比とスピーカー周期の丸めを確認する。 |
| [0072](0072-long-device-waits.patch) | — | 高倍率でも秒単位のディスク待ちが短縮されたり、直ちに満了したりしないことを確認する。 |
| [0073](0073-effective-multiplier.patch) | — | 高倍率でリセットし、ゲストからクロックを変更しても基準周波数の選択が維持されるか確かめる。 |
| [0104](0104-ia32-reset-tsc.patch) | — | 実行区間の途中でTSCを初期化し、残りの実行時間と次の割り込み位置を比べる。 |
| [0132](0132-ia32-pit-tsc.patch) | 0001 0012 0013 0014 0020 0021 0022 0024 0038 0039 0070 | PITの期限直前と直後のRDTSCを比較し、次のイベントへ進むときの連続性を確認する。 |
| [0161](0161-gdc-drawing-clock.patch) | — | N98 /G の 16,384 ワード転送を倍率 4・5・8・96 で比べる。符号付き 32 ビットを超える待ちには 0072 も使う。 |
| [0162](0162-artic-rollover.patch) | — | CPU の時刻と ARTIC の上限を別々にまたぎ、5Ch と 5Eh の結果を 64 ビット計算で照合する。 |

## CPUの命令実行とメモリ

[コア比較](../../Scripts/test-core-patch) · [実機との比較](../../Scripts/test-core-vectors) · [V30](../../Docs/upstream-reports/7-i286-v30-reset.md) · [シングルステップ](../../Docs/upstream-reports/9-i286-single-step.md)。フラグ、次の命令位置、書き込んだメモリ、経過クロックを一緒に見ます。

| 差分 | 先に当てる番号 | 確認する動作 |
| --- | --- | --- |
| [0011](0011-i286-preserve-v30-on-reset.patch) | — | V30を選択してリセットを繰り返し、80286に切り替えた場合と識別命令の結果を比較する。 |
| [0012](0012-perf-i286-ram.patch) | — | 通常RAMの読み書き上限を別々に設定し、境界上のバイト・ワード入力を両CPUで照合する。 |
| [0013](0013-perf-ia32-fetch.patch) | — | 命令の途中がページをまたぐ配置と低位RAMの最終位置で、次の命令位置と読み出した値を比べる。 |
| [0014](0014-perf-rep-transfers.patch) | — | REP MOVS・STOSの向きを変え、通常RAMの端とアドレス巻き戻り直前で残り回数と転送先を調べる。 |
| [0015](0015-perf-rep-compare.patch) | 0013 0014 | CMPS・SCASの途中と最終要素だけを不一致にし、停止位置とフラグ、次のページに進む条件を比べる。 |
| [0018](0018-perf-darwin-exceptions.patch) | — | Darwinの同期例外と通常終了を交互に発生させ、ゲストへ復帰する位置を確認する。他方式を使う構成と分ける。 |
| [0020](0020-perf-overlapping-movs.patch) | 0014 | MOVSで転送元と先を1〜数バイトずらし、反復中に書いた値が次の入力になる場合を1要素ずつの結果と比べる。 |
| [0021](0021-perf-i286-dispatch.patch) | 0012 | 80286とV30で同じ条件分岐を通し、成立・不成立時の処理と直後のレジスタ演算を試す。 |
| [0022](0022-perf-upper-memory.patch) | 0012 0013 0014 0021 | A20のオンとオフでHMAを読み書きし、ITFバンクを切り替えてF8000h側の読み出し先を確認する。 |
| [0024](0024-perf-ia32-registers.patch) | 0013 | レジスタ演算・即値・分岐を連続させ、2命令の間に処理を戻す場合のフラグと位置を照合する。 |
| [0025](0025-i286-single-step.patch) | — | TFを設定し直す命令の直後で、INT 1が発生するまでの命令数を両CPUで確認する。 |
| [0039](0039-perf-ia32-operands.patch) | 0012 0013 0014 0021 0022 0024 0038 | 命令列の途中でコードかデータのページを切り替え、以前の対応を持ち越さないことを確認する。 |
| [0042](0042-perf-string-loops.patch) | 0012 0013 0014 0020 0021 0022 0024 0038 0039 | STOSとLOOP、SCASとLOOPEで途中停止、回数の終端、メモリ範囲の端を照合する。 |
| [0043](0043-perf-ia32-stack.patch) | 0012 0013 0014 0020 0021 0022 0024 0038 0039 0042 | 実モードでスタック境界と短距離分岐を組み合わせ、即値転送の前後で同じ次命令へ進むかを調べる。 |
| [0044](0044-perf-i286-string-loops.patch) | 0012 0013 0014 0021 0022 | 80286とV30で同じSTOS・SCASループを実行し、方向と回数を変えて終端の値を比較する。 |
| [0045](0045-perf-i286-address.patch) | 0012 | 16ビットの実効アドレス24形式を、符号付き変位とセグメント指定の有無で試す。 |
| [0046](0046-perf-ia32-dispatch.patch) | 0012 0013 0014 0020 0021 0022 0024 0038 0039 0042 0043 | レジスタ同士のTESTと分岐をページ端で組み合わせ、次ページへ進む条件とフラグを比較する。 |
| [0047](0047-perf-i286-immediate.patch) | 0012 0013 0014 0021 0022 | 即値付き演算を命令境界に置き、符号拡張・上位バイト・次の命令の位置を比べる。 |
| [0067](0067-deterministic-ia32-registers.patch) | — | 同じ初期状態で未使用のx87領域と実モードの記述子を別プロセスで保存し、バイト単位で比較する。 |
| [0068](0068-perf-ia32-conventional-page.patch) | — | テキストRAM直前の最後の通常ページと、その次の表示領域で読み書きの経路を確認する。 |
| [0099](0099-perf-ia32-rep-pages.patch) | 0013 0014 0020 | MOVSとSTOSで連続ページ、非連続ページ、物理的に重なるページを組み合わせ、最初の未処理要素を比べる。 |
| [0151](0151-i286-lock-prefix.patch) | — | [80286のLOCK](../../Docs/upstream-reports/15-i286-lock-prefix.md)。`26 F0` と `F2 F0` の順序を入れ替え、書き込み先と反復再開位置、V30の3つの命令表を [機器試験](../../Scripts/test-core-devices) で調べる。 |
| [0153](0153-i286-trap-boundaries.patch) | 0025 | [80286 の INT 1](../../Docs/upstream-reports/16-i286-trap-boundaries.md)。SS と SP を続けて変更し、新しいスタックに積む IP と CS を確認。NOP の次が HLT の場合、TF を解除する POPF と IRET、次の命令の例外も両方の実行経路で調べる。 |
| [0154](0154-i286-visible-flags.patch) | — | [80286 の FLAGS](../../Docs/upstream-reports/17-i286-visible-flags.md)。SAHF と LAHF、POPF と IRET の後の PUSHF、割り込み時の保存値を検査。OF の保持と V30 の動作も確認する。 |
| [0155](0155-v30-visible-flags.patch) | 0154 | [V30 のフラグ保存](../../Docs/upstream-reports/18-v30-visible-flags.md)。AH を 28h にして SAHF、LAHF の順に実行し、02h を確認。PUSHF、INT、外部割り込みと NMI がスタックに保存する上位 4 ビットも照合する。 |
| [0156](0156-i286-word-pairs.patch) | — | [BOUND とポインタ読み込み](../../Docs/upstream-reports/19-i286-word-pairs.md)。負の下限、FFFDh〜FFFFh の読み出し、例外時の復帰先を確認。接頭辞は 0151、保存フラグは 0154 と 0155 も確認する。 |
| [0166](0166-i286-string-limits.patch) | — | [文字列とワード境界](../../Docs/upstream-reports/20-i286-segment-end.md)。反復途中の例外、両端が FFFFh の場合、0014・0015 の一括処理を比較。 |
| [0167](0167-i286-mov-immediate.patch) | — | [即値とワード境界](../../Docs/upstream-reports/20-i286-segment-end.md)。C6 C5 B5 は CH、C7 C6 C7 5D は SI のみを変更。 |
| [0168](0168-i286-word-operands.patch) | — | [ワード境界](../../Docs/upstream-reports/20-i286-segment-end.md)。0045 の有無でデータと例外スタックを比較。 |
| [0169](0169-i286-reserved-modrm.patch) | — | [予約指定の検査](../../Docs/upstream-reports/20-i286-segment-end.md)。8E で CS を指定した場合と 8F の予約指定ではデータに触れない。 |
| [0170](0170-i286-long-immediates.patch) | 0167 0168 | [命令長の検査](../../Docs/upstream-reports/20-i286-segment-end.md)。C7 の 10 バイトと 11 バイトを比較し、配布者の撤回記録を分離。 |
| [0171](0171-v30-pop-memory.patch) | — | [V30 の 8F](../../Docs/upstream-reports/20-i286-segment-end.md)。SP を含む 8 通りを 58～5F と比較。 |
| [0172](0172-i286-group3-word-limits.patch) | — | [乗除算](../../Docs/upstream-reports/21-i286-multiply-divide.md)。F7 各形式の境界違反でメモリと退避 IP を確認。 |
| [0173](0173-i286-wide-arithmetic.patch) | — | [乗除算](../../Docs/upstream-reports/21-i286-multiply-divide.md)。除数 −1 と最小の被除数、商 ±127、±128、±32767、±32768 を比較。 |
| [0174](0174-i286-product-flags.patch) | 0173 | [乗算後の状態](../../Docs/upstream-reports/21-i286-multiply-divide.md)。符号付き・なし、即値付きで積の上位が 0 や負になる場合を確認。 |
| [0175](0175-i286-divide-restart.patch) | — | [除算の再開位置](../../Docs/upstream-reports/21-i286-multiply-divide.md)。境界と整数範囲には 0172・0173 を併用。4 形式の 20,000 件で FLAGS をマスクせず、オペランド違反も含めて比較。 |
| [0176](0176-i286-ascii-adjust.patch) | — | [ASCII 調整](../../Docs/upstream-reports/21-i286-multiply-divide.md)。商と余りが異なる場合の ZF、AAD の基数と桁上がりを比較。 |
| [0177](0177-v30-arithmetic-flags.patch) | 0173 0174 | [V30 の乗除算](../../Docs/upstream-reports/21-i286-multiply-divide.md)。符号なし乗算の状態維持と、除算の 2 種類の例外フラグを確認。 |
| [0179](0179-ia32-x87-constant-loads.patch) | — | Scripts/test-core-x87-ops で 7 定数の全 84 件を十進計算と照合。 |
| [0180](0180-ia32-x87-integer-stores.patch) | — | Scripts/test-core-x87-ops で負の半整数、範囲外、変換後の C1 と例外を確認。 |
| [0181](0181-ia32-x87-packed-bcd.patch) | 0180 | Scripts/test-core-x87-ops で FBLD、FBSTP と 10 の 18 乗前後を照合。 |
| [0182](0182-ia32-x87-value-classes.patch) | — | Scripts/test-core-x87-ops で符号付きゼロ、非数、非対応形式、空き状態、環境保存を照合。 |
| [0183](0183-ia32-x87-compare-flags.patch) | 0182 | 0182 の分類を利用。Scripts/test-core-x87-ops で FCOM、FUCOM と整数フラグ版を比較。 |
| [0184](0184-ia32-x87-partial-remainder.patch) | 0182 0183 | 0182・0183 の分類と例外処理を利用。Scripts/test-core-x87-ops で部分剰余と継続フラグを確認。 |
| [0185](0185-ia32-x87-scale-exponent.patch) | 0182 0183 0184 | 0182～0184 の分類と正規化を利用。Scripts/test-core-x87-ops で指数、丸め方向と例外を照合。 |
| [0186](0186-ia32-x87-extract-exponent.patch) | 0182 0183 0184 0185 | 0182～0185 の分類、正規化と無限大の生成を利用。Scripts/test-core-x87-ops で往復を照合。 |
| [0187](0187-ia32-x87-real-stores.patch) | 0180 | 0180 の状態処理を利用。Scripts/test-core-x87-ops で FST、FSTP の全 3 幅と例外を照合。 |
| [0188](0188-ia32-x87-store-rounding.patch) | 0180 0187 | 0106 有効時の追加最適化。Scripts/test-core-x87-ops と benchmark-core の x87-mem、x87-orbit で比較。 |
| [0189](0189-ia32-unsigned-cpu-masks.patch) | — | 32 ビットの最上位。CPU 起動とページング切り替えをシフト診断付きで確認。 |
| [0190](0190-ia32-bios-page-status.patch) | — | Scripts/test-core-devices。4 KiB の境界で BIOS 転送の A と D を確認。 |
| [0224](0224-i286-shift-results.patch) | — | [シフトと回転](../../Docs/upstream-reports/31-i286-shifts.md)。CL 自体を回転する場合と回数 0、9、17、32、255 を両 CPU で比較。 |
| [0225](0225-i286-shift-cycles.patch) | — | [回数と時間](../../Docs/upstream-reports/31-i286-shifts.md)。レジスタ、主記憶、メモリのコールバックを通る場合の差を確認。 |

## IA-32のタスク・割り込み・例外

[実機記録](../../Scripts/test-core-vectors) · [Windows 2000の起動](../../Scripts/test-core-win2000)。例外を起こす命令、その時点で確定する書き込み、保存されるIPとフラグを記録します。

| 差分 | 先に当てる番号 | 確認する動作 |
| --- | --- | --- |
| [0053](0053-ia32-wait.patch) | — | WAITの直後に別の命令を置き、FPUの有無とオペランド幅を変えて命令数と例外位置を確認する。 |
| [0054](0054-ia32-address-size.patch) | — | テーブルとビット位置がアドレス幅の上限をまたぐとき、16ビットと32ビットで参照先を比べる。 |
| [0055](0055-ia32-bounds-frame.patch) | — | 負の上下限を持つBOUNDと、16ビットのスタックフレームをたどるENTERを別々に確認する。 |
| [0084](0084-ia32-live-task-maps.patch) | — | タスクのI/O許可と割り込みのマップを切り替え、変更直後の命令が参照する表を確認する。 |
| [0085](0085-ia32-v86-word-gate.patch) | — | 仮想8086モードから16ビットのゲートを通り、スタック上のセグメントと戻り位置を調べる。 |
| [0086](0086-ia32-smsw-register.patch) | — | SMSWの宛先をレジスタとメモリで切り替え、32ビットのレジスタ形式でCR0の上位も照合する。 |
| [0087](0087-ia32-286-task-registers.patch) | — | 286形式のタスクを読み込む前に各レジスタの上位を異なる値にし、切り替え後の値を比べる。 |
| [0088](0088-ia32-enter-final-stack.patch) | 0055 | ENTERで最後のスタック位置だけが範囲外になるようにし、例外発生時のSPとBPを比較する。 |
| [0091](0091-ia32-system-registers.patch) | — | CPU世代とCR4.DEを切り替え、制御・デバッグレジスタの別名と未定義の指定を調べる。 |
| [0092](0092-ia32-test-registers.patch) | — | 386、486とその後の世代でテストレジスタを読み書きし、命令を受理する条件を比べる。 |
| [0095](0095-ia32-single-step.patch) | — | TFを途中で更新し、REPの各要素を通すたびにトラップの位置と残数を確認する。 |
| [0098](0098-ia32-halt.patch) | — | 接頭辞付きのHLTで停止させ、割り込みとデバッグトラップの後に復帰するアドレスを調べる。 |
| [0138](0138-ia32-resume-flag.patch) | — | 例外発生とREP途中の割り込みで保存したフラグを読み、再開時のRFを照合する。 |
| [0139](0139-ia32-resume-compare.patch) | 0013 0014 0015 | CMPSとSCASの一括処理中に停止させ、再開後に既処理の要素を二度比較しないか確認する。 |
| [0140](0140-ia32-sysenter.patch) | 0001 0012 0013 0014 0020 0021 0022 0024 0038 0039 0092 | SYSENTERとSYSEXITを往復し、CS・SSの隠れた基底、上限、権限と実行幅を確認する。 |
| [0143](0143-ia32-exec-break.patch) | 0013 0014 0095 0098 | 実行ブレークポイントを有効・無効にし、対象命令の副作用が出る前に停止することと再開を確かめる。 |

## SIMD・x87

[SSE](../../Scripts/test-core-sse) · [文字列比較](../../Scripts/test-core-pcmp) · [x87](../../Scripts/test-core-x87)。`0106` の補助ヘッダーは[書き出し手順](README.md#上流に適用する--standalone-patch)に含まれます。

| 差分 | 先に当てる番号 | 確認する動作 |
| --- | --- | --- |
| [0050](0050-ia32-simd-buffers.patch) | — | SIMDメモリ入力を異なる位置に置き、最適化の有無で各レーンのビット列が同じか比較する。 |
| [0051](0051-ia32-mmx-tags.patch) | — | SSEのMMX形式の前後にx87演算とEMMSを配置し、レジスタの共有とタグを確認する。 |
| [0052](0052-ia32-sse2-movemask.patch) | — | MMXとXMMに異なる符号列を入れ、66 0F D7でXMMの全16バイトからマスクが得られるかを確認する。 |
| [0074](0074-mxcsr-task-switch.patch) | — | LDMXCSRとSTMXCSRで遅延コンテキスト保存時の例外順と再開位置、予約ビット指定時の元の値を調べる。 |
| [0077](0077-simd-fault.patch) | — | マスクされた例外とマスクを外したSIMD浮動小数点例外で、停止する命令と結果の書き戻しを比べる。 |
| [0083](0083-ia32-sse42-text.patch) | — | 明示長と終端文字形式で文字列の最後の要素だけを変え、ECXまたはXMM0とフラグを比較する。 |
| [0093](0093-ia32-media-operands.patch) | 0050 | SSE4.1のメモリ入力を有効なページの末尾に置き、各命令の定める幅で読み終わるかを確認する。 |
| [0094](0094-ia32-palignr.patch) | — | PALIGNRのシフト量を0、レジスタ幅前後、連結幅以上に変え、MMXとXMMでバイト順を確かめる。 |
| [0100](0100-ia32-x87-zero.patch) | — | 拡張精度の仮数がゼロの入力で符号と演算結果を照合し、未定義動作の検査を併用する。 |
| [0105](0105-ia32-x87-precision.patch) | — | 同じ入力で精度を24・53・64ビットと切り替え、丸め方向、演算結果、次の命令への影響を比べる。 |
| [0106](0106-perf-ia32-x87.patch) | — | 専用演算を有効・無効にし、通常値、ゼロ、境界と例外をSoftFloat3の結果に照らす。 |
| [0129](0129-ia32-sse-alias.patch) | — | UNPCKLPSとSHUFPDで入出力を同じレジスタにし、独立した入力を使った期待値と比較する。 |
| [0130](0130-ia32-movss.patch) | — | MOVSSのレジスタ間転送とメモリからの読み込みで、上位3レーンの保持とクリアを区別する。 |
| [0131](0131-ia32-packed-shift.patch) | — | シフト数の下位64ビットを変え、上位半分に別の値を置く。PSRADの全レーンで負の値も確認する。 |
