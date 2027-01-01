# Neko Project 21/W への提案用パッチ

[配布ページ](https://simk98.github.io/np21w/download.html#np21w-main)の ver0.86 rev108β8 および β7 の本体に含まれる `np21w-src-rev108-scanlines-v2.zip` 用です。NP2Aのビルドでは使用しません。上流への送付は行っていません。

[β8の更新](https://simk98.github.io/np21w/version.html)で線と色の処理が本体に加わりました。共通の22件に版ごとの修正を加え、β8には計27件、β7には計23件を使用します。共通のファイル名は初出の `rev108b7-` で始まります。各版の内部ZIPは同名で、試験時に内容を区別します。

| 版 | その版だけで使う差分 | ソースZIPのSHA-256 |
| --- | --- | --- |
| β8 | [矩形のグラデーション](rev108b8-npdisp-gradient.patch)・[太い矩形](rev108b8-npdisp-geometric.patch)・[再開フラグ](rev108b8-ia32-resume.patch)・[V30のフラグ](rev108b8-v30-flags.patch)・[範囲判定と2語の読み込み](rev108b7-i286-pairs.patch) | `59fa63ce755474d18d5c6b0f0e49e14ff99c1a6a489eb2b986ca85e82e0f78b1` |
| β7 | [線と色の処理](rev108b7-npdisp-effects.patch) | `c47f566fc6f70ccfb5b9317a2a4f363c8b4d9fe44dde23e3303c8ccdc1a3b482` |

| 提案する差分 | 確認する動作 | 個別試験 |
| --- | --- | --- |
| [再開フラグ（β8）](rev108b8-ia32-resume.patch) | 命令とデータのブレークポイント、MOV DR、反復命令の途中と終了時 | [test-resume.py](test-resume.py) |
| [SYSENTERとSYSEXIT](rev108b7-sep-clock.patch) | システムコールでの残りクロック、セレクター、特権レベル | [test-sep-clock.py](test-sep-clock.py) |
| [PITとRDTSC](rev108b7-pit-tsc.patch) | タイマーを早めた直後の時刻、リセット、倍率の計算 | [test-pit-tsc.py](test-pit-tsc.py) |
| [SSEとSSE2](rev108b7-sse-alias.patch) | UNPCKLPSとSHUFPDで同じXMMレジスタを読み書きするときの順序 | [test-sse-alias.py](test-sse-alias.py) |
| [MMXとSSE2のシフト](rev108b7-packed-shift.patch) | PSRADの上位2要素、シフト量と境界値 | [test-sse-alias.py](test-sse-alias.py) |
| [MOVSS](rev108b7-movss.patch) | 32ビットの転送で宛先上位を保持するレジスタ形と消去するメモリ読み込み | [test-sse-alias.py](test-sse-alias.py) |
| [80286のLOCK](rev108b7-i286-lock.patch) | NP2 x64で先行するセグメント指定と反復指定を維持 | [test-i286-lock.py](test-i286-lock.py) |
| [V30のフラグ（β8）](rev108b8-v30-flags.patch) | NP2 x64でAHに読み戻す値、PUSHFと割り込みが保存する値 | [test-v30-flags.py](test-v30-flags.py) |
| [範囲判定と2語の読み込み](rev108b7-i286-pairs.patch) | NP2 x64で符号付きの範囲、セグメント末尾の読み出しと復帰先を修正 | [test-i286-pairs.py](test-i286-pairs.py) |
| [システム・IDE・サウンドのBIOS](rev108b7-rom-complete.patch) | 短いROMから一部のデータがメモリに残る | [test-rom.py](test-rom.py) |
| [GP-IB BIOS](rev108b7-gpib-reset.patch) | ファイルの閉じ忘れと短いROMの一部がメモリに残る問題 | [test-gpib.py](test-gpib.py) |
| [保存と復元](rev108b7-device-state.patch) | 転送前のCirrusとPCIにホストのアドレスを残さない | [test-state.py](test-state.py) |
| [NT共有ドライブ](rev108b7-hostdrvnt.patch) | 一覧の最後の1件とバッファ不足時の再試行 | [test-hostdrive.py](test-hostdrive.py) |
| [NPDISP](rev108b7-npdisp-row.patch) | 画面内の重なる矩形を最大1行の退避で転送 | [test-npdisp.py](test-npdisp.py) |
| [NPDISPの複数領域](rev108b7-npdisp-regions.patch) | 離れた可視領域の間にある隙間を読み出さずに一括退避 | [test-regions.py](test-regions.py) |
| [NPDISPの拡大縮小](rev108b7-npdisp-scale.patch) | COLORONCOLORで各出力画素の中心を転送元へ写す | [修正前と修正後の比較](test-effects.py) |
| [NPDISPの楕円](rev108b7-npdisp-ellipse.patch) | Windows 2000 の輪郭に合わせて楕円を GDI に戻し、従来の近似描画も選択可能にする | [test-ellipse.py](test-ellipse.py) |
| [NPDISPの太い矩形（β8）](rev108b8-npdisp-geometric.patch) | 直角と面取りの位置を補正し、丸い角の判定をWindowsへ戻す | [test-geometric.py](test-geometric.py) |
| [NPDISPの補間（β8）](rev108b8-npdisp-gradient.patch) | 矩形の途中で1階調ずれる色をWindows 2000の結果に合わせる | [test-effects.py](test-effects.py) |
| [NPDISPの線と色（β7）](rev108b7-npdisp-effects.patch) | 単色の線、グラデーション、透過色、半透明合成を32ビットの画面に描く | [test-effects.py](test-effects.py) |
| [Cirrus](rev108b7-cirrus-packed.patch) | 通常の画素書き込みで16・32ビット分の判定を共有 | [test-packed.py](test-packed.py) |
| [PCI BIOS](rev108b7-pci-find.patch) | 同一型番の2枚目を検索し、3枚目で終了 | [test-pci-find.py](test-pci-find.py) |
| [PCIのファンクションと構成書き込み](rev108b7-pci-function.patch) | 同じ1枚への応答を機能0に限り、BIOS経由の書き込みでもレジスタを保護 | [test-pci-function.py](test-pci-function.py) |
| [PCI 構成ヘッダー](rev108b7-pci-header.patch) | 割り込み情報が機器固有レジスタに重ならない | [test-pci-header.py](test-pci-header.py) |
| [NPMOUSEの初期化](rev108b7-npmouse-lock.patch) | NP2の識別に失敗してもロックと割り込みレベルを元に戻す | [test-npmouse.py](test-npmouse.py) |
| [NPMOUSEのビルド](rev108b7-npmouse-kdprint.patch) | WDMのKdPrintマクロで通常版とデバッグ版をビルドする | [test-npmouse.py](test-npmouse.py) の `--bin` |
| [Windowsホスト](rev108b7-wheel-host.patch)と[NPMOUSE](rev108b7-npmouse-wheel.patch) | シームレス操作中に縦ホイールをWindows 2000へ渡す | [test-wheel.py](test-wheel.py) |

各試験は上記のソースZIPをそのまま受け取り、一時フォルダで対象の差分だけを適用します。MacではPython 3.9以降、Git、ClangとClang++を用意し、リポジトリのルートで次のように実行します。Windowsのディスクやゲスト用ドライバは不要です。

NP2A-RSの作業ツリーからレビュー用のZIPを作るには、下記の `src` を指定して `Scripts/export-np21w "$src" review.zip` を実行します。差分、単独試験、実行手順、著作権表示と検証用のハッシュが入ります。元のソースZIPは含めません。既存の出力先は上書きしません。

```sh
src="/path/to/np21w-src-rev108-scanlines-v2.zip"
python3 Patches/NP21W/test-sep-clock.py "$src"
python3 Patches/NP21W/test-pit-tsc.py "$src"
python3 Patches/NP21W/test-i286-lock.py "$src"
python3 Patches/NP21W/test-rom.py "$src"
python3 Patches/NP21W/test-gpib.py "$src"
python3 Patches/NP21W/test-state.py "$src"
python3 Patches/NP21W/test-hostdrive.py "$src"
python3 Patches/NP21W/test-npdisp.py "$src" --sanitize
python3 Patches/NP21W/test-regions.py "$src" --sanitize
python3 Patches/NP21W/test-regions.py "$src" --timing
python3 Patches/NP21W/test-effects.py "$src" --sanitize
python3 Patches/NP21W/test-packed.py "$src"
python3 Patches/NP21W/test-sse-alias.py "$src" --np2kai
python3 Patches/NP21W/test-pci-find.py "$src"
python3 Patches/NP21W/test-pci-header.py "$src"
python3 Patches/NP21W/test-pci-function.py "$src"
python3 Patches/NP21W/test-npmouse.py "$src"
python3 Patches/NP21W/test-wheel.py "$src"
```

## NP2 x64でLOCKより前の指定が消える

β7・β8の `win9x/np2vs2019.vcxproj` のRelease x64は、80286に `i286c` を使います。Win32側は `i286x`、NP21側はIA-32なので、この変更の対象外です。

- ESとSSを別のセグメントにして、BP=8、AX=57B3hから `26 F0 89 46 00` を実行します。修正前はF0で一度処理が切れ、続行するとSS:8に書き込みます。修正後は1命令でES:8に書き込み、次の命令で通常のセグメントに戻ります。
- DF=0、CX=3から `F2 F0 AA` を実行します。修正前は反復が外れ、1回しか書き込みません。修正後は3回書き込みます。途中で実行時間を使い切った場合は、次の実行区間の先頭から続けられるよう、命令開始位置を先頭の接頭辞に戻します。
- F0を現在の命令表の中で処理します。2クロックの消費と接頭辞の上限は維持します。V30は初期化時に80286の表をコピーするため、3表とも従来のF0処理を明示します。F1の動作も保ちます。

[単独試験](test-i286-lock.py)では実際の接頭辞処理と命令表を読み、オペランドの代わりに実行時の状態を記録します。両版で修正前の分断を再現し、修正後は10通りの命令列、セグメントの復帰、接頭辞7個と8個の境界、F1、V30の3表を確認しました。アドレス検査と未定義動作の検査を有効にしています。

```sh
python3 Patches/NP21W/test-i286-lock.py "$src" --bin /path/to/llvm-mingw/bin
```

`--bin` を指定すると、公式のRelease x64設定を読み、修正前後の `i286c_mn.c` と `v30patch.c` をLLVM-MinGWでコンパイルします。両版の計4組とも命令列が変わり、公開する命令表と関数名は同じで、警告の増加はありませんでした。

実際のメモリ書き込み、反復再開と[実機記録](https://github.com/SingleStepTests/80286/tree/9cfe9fa10a10738dc41c9c3f7c3402ec052d6642)の照合は、同じ修正を施した[NP2kaiベースのNP2Aで実施](https://github.com/shunnag/NP2A/blob/0d7d2bc726ab565362fbe238c76e379a0af5ffd4/Docs/upstream-reports/15-i286-lock-prefix.md)しました。80286の対象113,743件で記録との差が17件から0件になりました。NP2 x64実行ファイル全体の動作や外部バスの排他制御は未検証です。

## β8のV30でフラグを保存するとき

NP2 x64のV30を選び、TF、IF、DF、OFをクリアしてから `MOV AH,28h`、`SAHF`、`LAHF`、`PUSHF`、`INT 3` の順に実行します。

| 割り込みハンドラ開始時 | β8 | 差分適用後 |
| --- | ---: | ---: |
| AH | 28h | 02h |
| 直前のPUSHFが積んだ語（SP+6） | F028h | F002h |
| 割り込みが積んだ語（SP+4） | 0028h | F002h |

[NECの命令資料](https://www.ardent-tool.com/CPU/docs/NEC/V20-V30/v_series.pdf#page=109)で未定義のAHのビットは、[µPD70116C-8の記録](https://github.com/wickerwaka/nuV30/blob/5375b6a089eadd2562180d7b062d719948d747f2/tests/v30/v0.1/README.md)に合わせます。共通の命令で下位バイトを整え、V30の保存時だけ上位4ビットを立てます。80286の上位4ビット、OFの保持、割り込みの条件と命令クロックは維持します。

```sh
python3 Patches/NP21W/test-v30-flags.py "$src" --bin /path/to/llvm-mingw/bin
```

[単独試験](test-v30-flags.py)はβ8の命令処理と割り込み処理を取り出して、試験用のスタックで両CPUのAH全256通りとフラグ全65,536通りを確認します。`--bin` を指定すると、変更前後の `i286c.c`、`i286c_mn.c`、`v30patch.c` をNP2 Release x64の設定でコンパイルします。NP2全体の起動、8080エミュレーション、Win32のアセンブリ版とNP21のIA-32コアは対象外です。

## 80286とV30で2語を読む命令

- **効果**　下限が負の場合にも正しく判定し、範囲外のとき80286は接頭辞から、V30は次の命令から再開します。
- **変更点**　BOUND、LES、LDSで各語の開始位置を16ビットに収めます。FFFFhから始まる語はV30では2回に分けて読み、80286の実モードでは例外にします。
- **確認**　[単独試験](test-i286-pairs.py)はβ7・β8の命令処理を取り出し、FFFChからFFFFhまでの読み出し、符号付きの上下限、レジスタと復帰先を調べます。

```sh
python3 Patches/NP21W/test-i286-pairs.py "$src" --bin /path/to/llvm-mingw/bin
```

`--bin` を付けるとNP2 Release x64の設定で `i286c_mn.c` をコンパイルします。
接頭辞自体は[LOCKの試験](test-i286-lock.py)で確認します。NP2全体の起動、Win32のアセンブリ版とNP21のIA-32コアは対象外です。

## β8で命令を再開するときのRF

[Intel SDM Vol. 3Bの19.3.1.1節](https://cdrdv2-public.intel.com/843857/253669-sdm-vol-3b-dec-24.pdf#page=153)に合わせて、例外や割り込みで保存するEFLAGSのRFを決めます。β8ではDR7を設定していないときの一般のフォルトでもRFが立つようになりました。次の差分は残る二つのケースを扱います。

- 命令アドレスのブレークポイントで停止した場合はRFを立てません。デバッガが保存したRFを1にすれば再開時だけ判定を飛ばせます。同じベクタ1でもDR7.GDによるMOV DRのフォルトは従来どおりRFを立てます。
- REPの残りを実行するため命令の先頭に戻る時点でRFを立てます。これで単一ステップ、データのブレークポイント、実行時間の区切りで同じ結果になります。カウンタが0になったとき、比較条件が外れたとき、REPプレフィックスを無視する分岐命令では立てません。

```sh
python3 Patches/NP21W/test-resume.py "$src" --sanitize
```

β8の例外処理、MOV DR、命令ループとデバッグ判定を取り出し、デバッグレジスタ対応あり・なしで修正前の差を再現して修正後を検査します。16・32ビットのカウンタ、REP MOVS、REPE CMPS、REPNE SCASを使います。命令の各要素と高速反復のコールバックは模擬し、割り込み処理への引き渡し時点の値を確認します。ゲストでのスタックの検査にはNP2Aの[保護モードの試験](../../Tests/CoreBench/resume.S)も参照できます。

## SYSENTERとSYSEXITの実行時間

β7でシステムコール時のセグメント切り替えが修正されました。β7とβ8の通常版では、成功した `SYSENTER` と `SYSEXIT` のどちらも `CPU_REMCLOCK` を減らしません。両命令が呼ぶセグメントの読み込み処理に、検査を通った後で1命令あたり12クロックを計上する[差分](rev108b7-sep-clock.patch)です。12はNP2A-RSのスケジューリングに合わせた仮の値です。対象はIA-32の通常実行で、WHPXは変更しません。

[単体試験](test-sep-clock.py)は配布ソースから両命令、CS・SS・CPLの更新処理、クロックのマクロを取り出します。残り240クロックから10往復すると、両版とも変更前は240、変更後は0になりました。セレクターが無効な2例と特権レベル違反の1例は、例外ハンドラーに渡す前の残り時間を維持します。試験ではフラグ更新と例外通知を簡略化し、ディスパッチャーやゲストOSは動かしません。

## PITとRDTSC

PC-9821で実行中のプログラムがPITの期限を早めると、`nevent_set` は実行区間の長さと残り時間を同じだけ減らします。区間に入った時点で時刻に足した値は変わらないため、直後に残り時間だけを引くと時刻が先に進み、区間を抜けると元に戻ります。

[提案](rev108b7-pit-tsc.patch)では、読み出し時にも区間終了時と同じ計算で加算分を置き換えます。クロック倍率を掛ける前に64ビットに広げ、`CPU_SHUT` がカウンターを消去した場合は差し引く予定の加算分だけを復元します。HAXMとWHPXがホストのカウンターを読むコードには手を加えていません。

[試験](test-pit-tsc.py)はZIPから取り出した `nevent_set`、`RDTSC`、区間の入り口・リセット・終了の計算を使います。4,096クロックの区間で96クロック経過後に16クロック後のイベントを予約し、次の区間の16クロック目と比較すると、修正前は4,080 → 128、修正後は96 → 128でした。`CONSTTSC` の両設定で、倍率比が整数の8,192区間と端数を含む4,096区間をASan・UBSan付きで確認しました。

試験用に外側のループと機器、リセットによるカウンター消去を模擬しています。NP21/WのWindows実行ファイルでは未検証です。NP2A側は[起動セクタ](../../Tests/CoreBench/pit-interval.S)から実際にPITを書き換えます。[移植方法と試験結果](../../Docs/RS/port.md)も参照してください。

## 同一レジスタの並べ替え

`UNPCKLPS xmm0,xmm0` の低位から2要素が A, B なら、結果は A, A, B, B です。元のコードは2番目の値を先に書き換え、最後も A にします。`SHUFPD xmm0,xmm0,1` は64ビットずつ入れ替えるところ、高位が両方に入ります。差分は必要な値を読む順番と一時退避だけを変え、ビットをそのまま移します。アドレス計算、例外判定、消費クロックには触れません。

試験は [NP2Aと共通のハーネス](../../Tests/CoreBench/sse-alias.c) に、元のオペランド読み込み関数と命令本体を組み込みます。宛先8本、入力8本とメモリ、SHUFPDの即値256通りを検査します。18,504件中、元の両コアでUNPCKLPSが8件、SHUFPDが512件失敗し、修正後は全件一致しました。NP21/Wは配布ソースから切り出した処理の試験です。NP2A側では [実際のゲスト命令](../../Tests/RS/sse-alias.inc) でも検査します。

[MOVSSの旧形式](https://www.felixcloutier.com/x86/movss) では、レジスタからレジスタに転送したとき、宛先の上位96ビットは残ります。メモリからの読み込みでのみ消去します。元の `F3 0F 10` はどちらでも消去していたので、読み込み元によって処理を分けました。逆方向の `F3 0F 11` も含め整数のまま値を移します。別パッチで単独適用できます。両コアとも144件中64件の不一致が解消し、[実行中のページ境界での確認](../../Tests/RS/media-pages.inc) もNP2AのCore i設定で通りました。

## パック整数のシフト

[シフト用の差分](rev108b7-packed-shift.patch)は、MMXとSSE2の演算部分に適用します。並べ替えとMOVSSの修正は前提になりません。

- `PSRAD xmm0,xmm1` で、xmm0を下位から `81234567 12345678 f0000000 76543210`、xmm1を4とします。[Intelの仕様](https://intel.github.io/SDM/instruction/PSRAW-PSRAD-PSRAQ.html)による結果は `f8123456 01234567 ff000000 07654321` です。従来はループの上限が2で、後ろの2個が元の値のまま残りました。
- SSE2の可変シフトは[入力の下位64ビット](https://clang.llvm.org/doxygen/emmintrin_8h.html)でシフト量を指定します。従来は上位64ビットのどこかが1でも過大な値と判定していました。メモリの読み込みは128ビットのまま維持します。入力と出力が重なるときもシフト量は先に決定します。
- 算術右シフトは16ビットなら15、32ビットなら31を上限にできます。負数は各ビットを反転して論理右シフトし、再度反転します。シフト量0から最大値までCでビット幅以上のシフトを行わず、負の符号付き整数の右シフトにも依存しません。

[共通の試験](../../Tests/CoreBench/packed-shift.c)で修正前の上位2要素の不一致を16件、シフト量の不一致を96件確認しました。修正後は両コアとも180,992件が1ビットずつ求めた答えと一致しました。即値全256通り、レジスタ、メモリ、同一レジスタ、32ビットに収まらない量を含みます。NP21/W用はrev108β7の該当関数を切り出した検査です。[PC-9821の起動ディスク試験](../../Tests/RS/sse-shifts.inc)はNP2A-RSで実行できます。

## Windows 2000用NPMOUSEを確認する

`np2tool/npmouse/w2k/npmouse.c` の `SendNP2Check` は「NP2」の照合途中で戻るときにロックを解放していません。[取得前のIRQLを使って解放](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/nf-wdm-kereleasespinlock)する差分を用意しました。元の関数を使い、初期IRQL 0・1・2と、正常応答・先頭・中央・末尾の不一致を組み合わせた模擬ポート試験で、解放漏れは12件中9件から0件になりました。通常の初期化はIRQL 0で行います。既に起動したゲストの速度への効果は見込んでいません。

もう一つの差分は[二重の括弧を要求するKdPrint](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/nf-wdm-kdprint)に合わせます。下のコマンドで未修正のマクロ展開エラーを再現し、修正後は `DBG=0` と `DBG=1` の両方でx86向けにリンクします。インポートは `ntoskrnl.exe` と `HAL.dll` だけで、デバッグ時だけ `DbgPrint` を参照します。確認したのは配布ZIPに含まれるソースで、既存の配布バイナリへの適用状況は不明です。

```sh
python3 Patches/NP21W/test-npmouse.py "$src" --bin /path/to/llvm-mingw/bin
```

### 任意機能として縦ホイールを渡す

この組み合わせでのみ、ホストとゲストの両方を更新します。初期化とビルドの修正は単独でも使えます。Windowsホストへの変更は `rev108b7-wheel-host.patch` だけです。NPMOUSEをビルドするときは `npmouse-lock`、`npmouse-kdprint`、`npmouse-wheel` の順に適用します。元のCP932のまま `git apply` を使ってください。

ホストでキャプチャなしの操作を有効にし、終了後に設定ファイルの `WHEELACT` を `5` にします。ShiftまたはCtrlを押した時も渡したい場合に限って `WHEELAC2` も `5` にします。既存の0〜4の意味と既定値は維持しています。現段階で5を選べるメニューはありません。

[07EFh の問い合わせ](../../Docs/RS/windows2000-wheel.md#np21w-に提案できる部分)が成立するまで移動は発生しません。ウィンドウが前面にあり、表示領域内でキャプチャしていないときにだけ、[WM_MOUSEWHEELの符号付き差分](https://learn.microsoft.com/en-us/windows/win32/inputdev/wm-mousewheel)を受け取ります。半目盛りを保持し、フォーカスを失ったときや画面外へ出たときには破棄します。キャプチャ時にも未送信の入力を捨てますが、相対座標での `mw1` によるドライバの認識はポートのリセットまで維持します。ゲストには1回の読み出しで±31目盛りまで渡せます。ゲスト側には元の `getmpos` も残ります。

```sh
bin=/path/to/llvm-mingw/bin
python3 Patches/NP21W/test-wheel.py "$src" --bin "$bin"
# 以下はNP2A-RSのチェックアウトと、電源を切った検証用HDIが必要
python3 Patches/NP21W/test-wheel.py "$src" --bin "$bin" --hdi "$disk"
python3 Patches/NP21W/test-wheel.py "$src" --bin "$bin" --hdi "$disk" --legacy
```

- オプションなしでは、差分を適用した実際の関数を模擬ポートで接続します。全65,536座標、目盛りの累積、相殺、壊れた返信、複数ボタン、移動の重複をASan・UBSanで検査します。
- 初期の提案では、相対座標でのゲスト起動時の問い合わせを記録せず、画面に入ってすぐの最初の1目盛りを捨てていました。模擬ポートで再現し、修正後は最初の1目盛りだけを正しい符号で送り、ゲストが未対応のままなら余分なマウス移動を起こさないことを確認しました。
- `--bin` ではホストの `mousemng.cpp`、`np2.cpp`、`np2sysp.c` をWin32・x64用に変更前後でコンパイルしました。いずれも追加警告なしで、増えた外部関数はマウス関連の3つです。ホスト本体のリンクとWindows上のUI動作は未確認です。ゲスト用のドライバは通常版とデバッグ版をx86用にリンクしました。
- `--hdi` は[RSの試験と同じ環境](../../Docs/RS/windows2000-wheel.md)で、公開ソースからその場で作ったNPMOUSEを複製にのみ導入します。ホストはMac用RSです。Windows 2000 SP4・2 CPUで4回のホイール入力が先頭行1→4→10→4→1に対応し、入力位置は変わりませんでした。ボタンの押下と解放、キャプチャ中の抑止、元のドライバへの復元も確認しました。`--legacy` はホストから新しいコマンドを外す試験です。

## エミュレータ本体の変更対象をWindows向けにコンパイルする

ホイール関係とNP2 x64の80286を除くNP21本体用の差分を対象にします。β8は20件で20ファイル、β7は18件で19ファイルに変更が入ります。個別にも適用できるパッチを、[試験スクリプト](test-win-objects.py) の `PATCHES` の順で重ねます。同じファイルに変更を加える画面転送の各修正、SSE2の並べ替えとパック整数シフトも併用します。まとめて確認する場合は、元のソースZIPと [LLVM-MinGW](https://github.com/mstorsjo/llvm-mingw/releases/tag/20261215) を用意します。次の試験はソースを一時ディレクトリに展開し、適用前と適用後の両方をコンパイルします。ZIP内のビルドイベントや実行ファイルは使いません。ホイールは上記の別試験で扱います。

```sh
python3 Patches/NP21W/test-win-objects.py \
  /path/to/np21w-src-rev108-scanlines-v2.zip \
  --bin /path/to/llvm-mingw/bin
```

M4 MaxとLLVM-MinGW 20261215（Clang 23.1.8、UCRT）で、`win9x/np21vs2019.vcxproj` のReleaseの定義とヘッダ検索順を使用しました。Clang用にCP932をUTF-8に変換し、元のMSVC側と同じ `sigjmp_buf` と `siglongjmp` の別名を指定しました。Cではさらに空の引数リストを引数なしとして扱うC23と `tchar.h` を使いました。Cirrusと共有ドライブに元からあるポインタ型の不一致は警告として両方で比較しました。別のソース版に差し替えた場合は照合を中止します。

β8の `exception.c` では、最適化により分岐表の第1ベクタの飛び先だけが変わり、命令列が同じになりました。命令列を比較するため、このファイルだけ前後とも `-fno-jump-tables` を指定します。

β8ではWin32・x64計40組で新しい警告はなく、既存の外部関数名もすべて維持しました。`npdisp_w2k_effects.cpp` と `npdisp_w2k_output.cpp` は個別に検査し、どちらのファイルも警告数は変更前後ともWin32で0件、x64で1件です。

次はβ7の結果です。

| ファイル | Win32の警告数 | x64の警告数 | 外部関数名の数（各対象） |
| --- | ---: | ---: | ---: |
| `bios/bios.c` | 4 → 4 | 5 → 5 | 15 |
| `cbus/ideio.c` | 74 → 74 | 75 → 75 | 12 |
| `sound/soundrom.c` | 0 → 0 | 1 → 1 | 6 |
| `cbus/gpibio.c` | 0 → 0 | 1 → 1 | 7 |
| `statsave.c` | 6 → 6 | 7 → 7 | 6 |
| `generic/hostdrvnt.c` | 11 → 11 | 12 → 12 | 11 |
| `wab/cirrus_vga.c` | 17 → 17 | 18 → 18 | 113 |
| `wab/npdisp2k/npdisp_w2k_blt.cpp` | 0 → 0 | 1 → 1 | 9 |
| `wab/npdisp2k/npdisp_w2k.cpp` | 0 → 0 | 1 → 1 | 31 |
| `wab/npdisp2k/npdisp_w2k_gdi.cpp` | 0 → 0 | 1 → 1 | 1 |
| `wab/npdisp2k/npdisp_w2k_output.cpp` | 0 → 0 | 1 → 1 | 25 |
| `wab/npdisp2k/npdisp_w2k_stretch.cpp` | 0 → 0 | 1 → 1 | 11 → 12 |
| `bios/bios1a.c` | 0 → 0 | 1 → 1 | 5 |
| `io/pcidev.c` | 0 → 0 | 1 → 1 | 12 |
| `i386c/ia32/instructions/sse/sse.c` | 0 → 0 | 1 → 1 | 72 |
| `i386c/ia32/instructions/sse2/sse2.c` | 5 → 5 | 6 → 6 | 138 |
| `i386c/ia32/instructions/mmx/mmx.c` | 13 → 13 | 14 → 14 | 52 |
| `i386c/ia32/instructions/system_inst.c` | 0 → 0 | 1 → 1 | 36 |
| `pccore.c` | 4 → 4 | 5 → 5 | 15 → 16 |

38組すべてでCOFFの対象CPU、命令を含むセクションの変化、既存の外部関数名の維持、警告内容の追加がないことを確認しました。新規の外部関数はGDIが呼ぶ `npdisp_w2k_hostCallEffects` と、RDTSCが呼ぶ `pccore_tsc_now` です。後者は `system_inst.c` からの参照名と `pccore.c` が定義する名前がWin32とx64の両方で一致することも検査しました。これは変更対象をファイルごとにビルドした結果です。WindowsでのMSVCによる全体のリンクと起動、実際のユーザー操作の確認は残ります。各動作の試験は以下の項目を参照してください。

## 複数の可視領域をまたぐスクロール

対象は画面から同じ画面への転送で、書き込み先が転送元と重なる場合です。元のコードは可視部分を囲む長方形を丸ごと保存します。左上と右下しか見えていないときも、その間の画素を読みます。一方、矩形ごとに読み書きを交互に行うと、後で読みたい画素が既に前の矩形の描画で変わっている可能性があります。

[提案](rev108b7-npdisp-regions.patch)では描画順を維持し、最初の書き込みに先立って全領域の転送元を確保します。複数の矩形が外接長方形の半分以下を占める場合だけ、行ごとに詰めて保存します。常に詰める案ではほぼ全画面の場合に169.33から207.27 µsへ悪化したので、密な場合は連続した長い行を従来どおり読み出します。半分という境界は今回の試験用の目安です。

| 四隅の領域 | 要求する作業領域のバイト数 | 適用前 | 適用後 |
|---|---:|---:|---:|
| 最大32×32 | 3,103,884 → 16,384 | 71.17 µs | 1.17 µs |
| 最大256×256 | 3,103,884 → 1,048,576 | 103.20 µs | 46.23 µs |
| ほぼ全画面 | 3,103,884 → 3,103,884 | 171.70 µs | 169.80 µs |

M4 Max、Clang `-O2` で[元のBitBlt関数とパッチ適用後の関数](test-regions.cpp)をそれぞれ呼びました。1024×768、32ビット、右へ7・下へ5画素のXORです。1標本は32回の平均で、適用前、後、後、前の順を5組実行した各10標本の中央値です。表は単独適用での結果です。Windows全体の速度や常駐メモリの変化はこの試験では分かりません。

画素の比較では8・16・24・32ビット、15通りの移動、3通りの面積、全256種類の3入力論理演算で、行末の余白まで46,080面が一致しました。単一矩形の[行退避パッチ](rev108b7-npdisp-row.patch)の有無を切り替えて同じ試験を行います。ゲストメモリの読み出し、時間計上、画面の更新通知はテスト用です。単色ブラシを使います。

### 日本語版Windows 2000 SP4からの要求

[RS2D試験ドライバ](../../Docs/RS/windows2000-rs2d.md)の出した同じ128要求を、NP21/Wの元のBitBlt関数、提案を適用した関数、NP2A-RSのC実装の順に独立した画面で処理し、毎回1024×768画素すべてを照合しました。3通りで差分はありませんでした。画面間の退避を詰めた37要求、従来どおり退避した37要求、退避不要の54要求で、要求した退避量の合計は6,131,988から3,792,452バイトになりました。計時用ビルドとは分けています。

```sh
# NP2A-RSのチェックアウト内。Xe10でセットアップ済み、電源オフの検証用HDIを使用
Scripts/test-rs-2d --hdi "$disk" --llvm-mingw "$llvm" --np21w-source "$src"
```

公開版NPDISP 0.3はこの条件で可視領域の一覧を送りませんでした。提案を利用するには、ゲスト側から複数矩形をまとめて送る変更も必要です。WindowsホストでのNP21/W全体の動作と速度は未検証です。

## Windows 2000で拡大縮小後の色を合わせる

[対象の差分](rev108b7-npdisp-scale.patch)だけでrev108β8とβ7に適用できます。変更は `npdisp_w2k_stretch.cpp` の座標計算だけです。`COLORONCOLOR` の転送で、出力先の各画素の中心を転送元に写します。[MicrosoftのDrvStretchBltの矩形定義](https://learn.microsoft.com/en-us/windows/win32/api/winddi/nf-winddi-drvstretchblt)と日本語版SP4の32ビット表示を照合しました。たとえば横4画素を2画素に縮める場合、左から0番と2番を選ぶとずれます。1番と3番を選ぶとWindowsの結果と合います。

```text
転送元の位置 = floor((2 × 出力先矩形内の位置 + 1) × 元の長さ / (2 × 出力先の長さ))
```

クリップ前の矩形を基準にして、乗算前に64ビットへ拡張します。元の画像の退避、画面の更新範囲、ROPの判定、クロック計算は既存のままです。

下記の `test-effects.py` はパッチ適用前の関数も別の名前空間で呼びます。負の行間隔、パディング、左上のクリップを含む8・16・24・32ビットの単体試験では、画素中心から別途計算した41,740画素に対する不一致が21,052から0になりました。

### 途中の画面を比較する理由

配布版の `np21x64w.exe`（rev108β8）で Windows 2000 SP4 と NPDISP 0.4 を使い、
1024×768、32 ビット、1 CPU、PCI 有効、2D 支援を有効にして確認しました。
実行環境は Apple M4 Max 上の CrossOver 26.3 です。次の転送で上書きされる画素を
見落とさないように、転送ごとに表示と DIB を比較しました。最後の画像は全画素が一致しました。

[RSINDEX](../../Tests/RS/Work/win32-index.c) は RS ツリーで使える Windows 用の試験です。
未修正の配布版では最初の不一致で停止するので、比較を続けて相違数も数える診断版を
ローカルで実行しました。転送と比較の条件は同じです。1・4・8・32 ビット、行の向き、
3 種のモード、クリップを変えた 120 回と最後の 1 回で、合計 4,100,811 画素を調べました。
差が出たのは 32 ビットの `COLORONCOLOR` のみです。

次の表は [test-effects.cpp](test-effects.cpp) の `index32()` が再現する範囲です。
単一の矩形をクリップに使い、DIB の上からと下からの 2 通りで試します。
出力先は 237×143 画素、左上を原点とします。クリップの右端と下端は含みません。

| 転送元の幅×高さ | 転送先の幅×高さ | クリップ | 修正前の相違数（各方向） | 修正後 |
| --- | --- | --- | ---: | ---: |
| 111×43 | 222×129 | 全域 | 0 | 0 |
| 229×84 | 229×114 | 全域 | 9,618 | 0 |
| 33×141 | 190×141 | (23, 9) から (171, 136) | 1,500 | 0 |
| 218×123 | 161×87 | 全域 | 12,494 | 0 |

```sh
python3 Patches/NP21W/test-effects.py "$src" --sanitize
```

β7 と β8 の両方で、修正前の RGB の相違は 2 方向の合計 47,224 画素でした。
配布版の Windows 試験で観測した総数と一致します。パッチ適用後は 0 です。
この単体試験では参照色を各画素の中心から独立に求め、同じ要求を修正前後の
C++ に渡します。修正後の確認範囲はこの関数とディスパッチャです。
Windows 用の本体を再ビルドして 121 回を再実行した結果とは区別してください。

`--hdi` を付けた場合は、[RSSCALE](../../Tests/RS/Work/win32-scale.c)の各要求について修正前の処理を画面の複製に、修正後を実際の出力に適用します。32ビットで受理した事前検査286件のうち280件、続く128件のすべてで出力に差がありました。修正後の画面はクリップ、重なる領域などを含め、Windowsが独立に描いたDIBと全271,128画素で一致しました。チェックサムは `cb9ac722` です。8・16・24ビットは単体試験までです。2つの処理の比較を含むため、このモードは速度評価には使えません。

## 楕円を Windows 2000 の描画に合わせる

[この差分](rev108b7-npdisp-ellipse.patch)は、NPDISP 0.4 の楕円の処理だけをゲストの GDI に戻します。
β7 と β8 のホストは、楕円の外接矩形から中心と半径を求め、各画素の中心で内周と外周を計算します。
一方、Windows 2000 の GDI は、塗りと線で同じパスを折れ線に変換して使うことがあります。
楕円の輪郭と太い線のピクセルを、外接矩形だけから再現するのは困難です。
クリップ矩形を処理済みでも、最初の書き込みと更新範囲の登録の前に `HOSTCALL_UNSUPPORTED` を返します。
矩形、一般パス、線、文字、拡大縮小の処理はそのままです。

**適用すると、楕円を続けて描く場合は遅くなる可能性があります。** このファイルの差分を外すか、
`NPDISP_W2K_ENABLE_HOST_ELLIPSE=1` をコンパイラで定義すれば従来の描画に戻せます。
β8 の `NPDSPACC` の設定を下げても、Windows 2000 の `HOST_OUTPUT` 自体は有効です。

### 確認方法

[独立した検査プログラム](test-ellipse-dib.c)を32ビット向けにビルドし、Windows 2000 の
1024×768、32ビットのデスクトップで実行します。他のウインドウと重ならないようにしてください。
画面と上から下へ走査するメモリ上の DIB に同じ操作を行い、各段階で画面を読み戻します。
成功は終了コード0、画素不一致は1、GDIの操作失敗は2です。比較では上位8ビットを除きます。

```sh
i686-w64-mingw32-clang -march=i486 -mno-sse -mno-mmx -Oz -ffreestanding \
  -fno-builtin -fno-stack-protector -D_WIN32_WINNT=0x0500 -c \
  Patches/NP21W/test-ellipse-dib.c -o ellipse.obj
lld-link /machine:x86 /nodefaultlib /osversion:5.00 /subsystem:windows,5.00 \
  /entry:start /out:ellipse.exe ellipse.obj /libpath:/path/to/llvm-mingw/i686-w64-mingw32/lib \
  libkernel32.a libuser32.a libgdi32.a
python3 Patches/NP21W/test-ellipse.py --sanitize /path/to/np21w-src-rev108-scanlines-v2.zip
```

円と横長・縦長の楕円16種類を使います。先に12種類の小さい図形、次に64、80ドットの円を含む4種類です。
各組でペンの幅1、0、ペンなし、3、8、線と塗りを同色、塗りなし、幅2の順に、
位置やクリップを変えながら6回ずつ描きます。合計768回、96画面、3,253,536画素です。
画面の比較値は、左上から行順に FNV-1a の初期値2166136261に対して、画素単位で排他的論理和を取り、
16777619を掛けて下位32ビットを残したものです。グループのマスクは下位8ビットが小さい図形、
上位8ビットが大きい図形で、1画素でもずれた項目のビットを立てます。

| Windows 2000 SP4 日本語版での実行条件 | DIB | 画面 | 相違画素 | マスク |
| --- | --- | --- | ---: | --- |
| 本家 β8 x64、NPDISP 0.4、CrossOver 26.3、1 CPU | `90d969be` | `f6b9542e` | 42,945 | `ffff` |
| NP2A-RS、NPDISP 0.4、ホストの楕円描画なし、1 CPU | `90d969be` | `90d969be` | 0 | `0000` |

両方とも PCI 有効、256 MiB。本家の値は配布版での再現結果です。RS の対照試験では純正ドライバで
楕円を GDI に任せた際の結果を確認しました。パッチを適用した本家実行ファイルの Windows 上での実測は残っています。
同じ操作を行う従来の RSOVAL でも本家の画面の値と相違画素数が一致しています。

**反転と線の向きも調べる場合**は、上記のコンパイル時に `-DELLIPSE_TRANSFORMS` を追加します。
通常と時計回り、左右反転、上下反転の 4 通りで、太線、幾何ペン、XOR を含む 16 種類を描きます。
計 6,144 回、768 画面、26,028,288 画素です。マスクは小さい図形と大きい図形に各 16 ビットを使います。
RS の Windows 2000 SP4 での DIB の比較値は `9656b93e` でした。
同じ外接矩形と線分数でも、頂点の順序や座標が違うと画面の端点がずれることがあります。
輪郭を再利用する実装では、平行移動後の点列も照合してください。

[ホスト側の試験](test-ellipse.py)は配布ソースから楕円の分岐、走査線、クリップ処理を抽出します。
6サイズ、4種類の線幅、線・塗り・両方、1領域・分割領域の144件で、
既定では画面も描画件数も変更せずに処理を戻し、従来の計算を有効にすると各行と描画件数が修正前と一致します。
矩形と楕円の両方を示す矛盾した要求は従来どおり不正な要求として扱います。

## β8の太い矩形の位置をWindows 2000と比べる

[修正案](rev108b8-npdisp-geometric.patch)は32ビット画面で座標が整数の矩形を対象に、
直角と面取りの辺を半画素移動してから従来の計算に渡します。例えば
`Rectangle(dc,20,20,61,61)` で幅1の直角のペンを使うと、Windows 2000のメモリ上の
ビットマップでは左端が20、右端が60ですが、β8の関数は19と59に描きます。
[Rectangle の終点の扱い](https://learn.microsoft.com/en-us/windows/win32/api/wingdi/nf-wingdi-rectangle)
に加え、幾何ペンの太さと角の形を区別する必要があります。
直角と面取りで小数の座標を使う場合や、ペン幅が辺の長さ以上の場合は元の処理を使います。
他の色数は変更しません。

32ビット画面で丸い角を指定すると、修正案では書き込み前に `UNSUPPORTED` を返し、
Windowsに描画を任せます。NPDISP 0.4の矩形命令にはペンの端の形、描く方向、開始点が
含まれません。例えば同じ幅3と `PS_JOIN_ROUND` を使っても、Windows 2000で
`PS_ENDCAP_FLAT` から `PS_ENDCAP_ROUND` へ変えると左上の1画素で結果が異なります。
実際に送信された命令はどちらも116バイトで、角と形状を表すフラグは `0x1c` でした。
単に半画素移動して円弧を計算してもこの違いは再現できません。

[Windows用の試験](test-geometric-dib.c)は80×80画素のメモリ上のビットマップと
実際に表示する領域に、幅1〜32のペンで同じ矩形を描きます。32ビットのデスクトップで、
試験中は左上の小窓にマウスポインタや別の窓を重ねないようにします。
日本語版Windows 2000 SP4で、角の形3種類、幅32種類、方向2通り、端の形3種類を
組み合わせて、メモリ上の画像と画面を比較しました。NPDISP 0.4とNP2A-RSで576件、
計3,686,400画素が一致しました。RSでは、丸い角のうち、調べた条件で同じ輪郭に
なる16種類の幅を処理し、それ以外の96件をWindowsに戻しました。

メモリ上では通常の矩形に加え、四隅それぞれから始まる閉じたパスと、
塗りつぶしの有無を変えて、計5,760件の輪郭を比較します。結果の中央の列は、
幅ごとに輪郭が一定なら下位から順に1を立てます。直角と面取りは `ffffffff`、
丸い角は `555555d1` です。先頭の列は端を平らにして反時計回りに描いた矩形の
背景・線・内部を3値にして幅1から32まで行順に集計した値です。

```sh
i686-w64-mingw32-clang -march=i486 -mno-sse -mno-mmx -Oz -ffreestanding \
  -fno-builtin -fno-stack-protector -D_WIN32_WINNT=0x0500 -c \
  Patches/NP21W/test-geometric-dib.c -o rect.obj
lld-link /machine:x86 /nodefaultlib /osversion:5.00 /subsystem:windows,5.00 \
  /entry:start /out:rect.exe rect.obj /libpath:/path/to/llvm-mingw/i686-w64-mingw32/lib \
  libkernel32.a libuser32.a libgdi32.a
python3 Patches/NP21W/test-geometric.py /path/to/np21w-src-rev108-scanlines-v2.zip
```

[Mac側の試験](test-geometric.py)はβ8のソースから矩形と切り抜きの関数を取り出し、
直角と面取りで修正前後の64枚ずつを比べます。各行の最終書き込みを試験側で受け、線と内部の重なりも検出します。
Win32とx64で確認したのは元のファイルと修正後のファイルのコンパイルまでです。
丸い角ではβ8の集計値が `affdbd4d`、Windows 2000は `67cf0eb4` です。
修正案で塗りつぶしと切り抜きを変えた128件が書き込み前にWindowsへ戻ることを確認しました。
Windows版NP21/W本体での実行は未確認です。

| 角の形 | β8 の集計値 | 修正後とWindows 2000の集計値 | 変わった枚数 | 変わった画素数 |
| --- | --- | --- | ---: | ---: |
| 直角 | `cfcd2c45` | `535ebc45` | 16 / 32 | 5,056 |
| 面取り | `6644a725` | `dae02f95` | 32 / 32 | 4,592 |

## β8の矩形グラデーションを日本語版Windows 2000 SP4と比べる

青を202から97まで縦125画素で変化させると、起点から25画素目でβ8は181、Windows 2000のメモリ上のビットマップは180になります。[修正案](rev108b8-npdisp-gradient.patch)は16ビットの各成分について小数部32ビットの増分を負の無限大方向に丸め、クリップ前の端からの距離を掛けます。実測と合う計算方法で、Windows内部の実装を特定したわけではありません。

下の試験をβ8とNPDISP 0.4で実行し、同じ要求ごとに修正前と修正後のRGBを比べました。検査区間は145件中53件で計1,014画素が変わりました。続く計測区間では52件中26件で計23,192画素が変わりました。重なって後で上書きされる画素も数えています。検査区間の線23件、透過色と半透明各1件も含め、修正後の最終画面は計271,128画素で差分0、チェックサムは `8adbd2ee` でした。拡大縮小も同じ画素数で差分0、`cb9ac722` でした。

## β7のNPDISPで線、透過色、半透明、グラデーションを処理する

0.3のゲストドライバとrev108β7の通信定義にはこの4種類があります。[差分](rev108b7-npdisp-effects.patch)では、32ビット時に `HOST_LINE` と `HOST_EFFECTS` を返し、`npdisp_w2k_hostCallGdi` から既存の転送処理と同じファイルに渡します。追加の依存やWindows側ドライバの再インストールは不要です。CPUクロックは既存の `npdisp_w2k_chargePixels` を通します。

単色の水平・垂直・45度の線は終点を除きます。矩形のグラデーションでは減少方向の補間の切り下げが重要です。透過色と半透明は拡大縮小なし、色変換なしのコピーを扱います。転送元を先に保存するため、同じ画面上で矩形が重なる場合や、負の行間隔をたどった最後のページを読めない場合も、途中まで描いた状態でWindowsに戻りません。原点の移動、複数矩形のクリップ、半透明度の2種類の同時指定などはWindows側に任せます。RS固有のNEON処理は含めていません。

### β8とβ7の確認手順

`test-effects.py` はソースZIPの照合後に版ごとの1件と拡大縮小の差分を適用します。まず実際の構造体、ディスパッチャ、矩形の交差、転送元の退避と描画関数を抜き出して[単体試験](test-effects.cpp)を実行します。NP2A-RSのチェックアウトがあれば、さらに[ゲストのRSFX試験](../../Tests/RS/Work/win32-fx.c)が行えます。

```sh
export LLD_LINK=/path/to/llvm-mingw/bin/lld-link
python3 Patches/NP21W/test-effects.py "$src" --sanitize --hdi "/path/to/NPDISP.hdi"
```

`--hdi` は自動ログオンできる日本語版SP4、2 CPU、PCIなし、86音源、NPDISP 0.4または0.3で1024×768、32ビットの終了済みディスクが対象です。複製を作り、一時ビルドしたRSで動かします。4操作と拡大縮小はパッチ適用後のC++を通し、ゲストページの読み取り、画面出力、CPU、文字描画はRSが担当します。`--sanitize` は前半の単体試験に適用されます。

β7と0.3の実測では検査区間で線11件、透過色1件、半透明1件、グラデーション145件を処理しました。続く128件は透過色26件、半透明50件、グラデーション52件を処理し、Windowsのメモリ上のビットマップと合計271,128画素で差分0、RGBのチェックサムは `8adbd2ee` でした。実際のNP21/Wのページ変換、表示、クロック、速度はWindowsホストで改めて確認が必要です。

## PCIの割り込み設定とボード固有のレジスタ

[標準ヘッダーの配置](https://github.com/torvalds/linux/blob/master/include/uapi/linux/pci_regs.h)では、Type 00h は64バイトで、34h に1バイトの Capabilities Pointer、3Ch に Interrupt Line、3Dh に Interrupt Pin が入ります。`io/pcidev.h` の `capsptr` が2バイトなので、直後の予約領域3バイトとアラインメントを合わせると、割り込み情報は40hと41hへずれます。Voodoo2なら40hは `initEnable` です。

[1行の変更](rev108b7-pci-header.patch)でヘッダーが68バイトから64バイトになります。テストでは元の型をそのままコンパイルし、40hに `D0800801h` を置いたあとに割り込みとレイテンシの4バイトを設定します。変更前は40hの値が壊れ、変更後は3Ch〜3Fhだけが変わります。設定領域全体は256バイトの共用体で、サイズはそのままです。旧ステート内の誤った位置の値を移動する処理はありません。採用時は各内蔵ブリッジ・Cirrusの初期値とPCIルーティング表もコールドブートで確認してください。

## PCIで同一型番を2枚探す

[PCI BIOS 2.1 §4.1.2](https://www-online.kek.jp/~yasu/Parallel-CAMAC/bios21spec.pdf#page=13) の Find PCI Device（AX=B102h）はSIで一致順を指定します。元の処理は毎回先頭を返すため、SIを増やして列挙するプログラムが終了できません。クラス検索と同様に、有効でベンダーとデバイスの両IDが一致したときだけ番号を減らします。DX=FFFFh には BAD_VENDOR_ID を返します。

スロット5と28の両方に `121A:0002` を置いた試験では、SI=0ならBX=0028h、1なら00E0h、2以降ならCF=1、AH=86hになります。SI全域と不正なベンダーIDの計65,537件で、不一致が65,536件から0件になりました。NP21/Wでは配布ソースの該当分岐を抽出して検査し、[NP2kai版](../NP2kai/0121-pci-find.patch)では実際のコアに対し16ビットとBIOS32の両方の呼び出しを試しています。どのカードを有効にするかは変更しません。PC-98側の割り込み入口やWindowsのPnPがこの関数を利用するかは別途確認が必要です。

## PCIの同じカードを重複して数えない

機能番号0〜7をすべて調べると、現状は同じ構成空間が8回見えます。[提案する変更](rev108b7-pci-function.patch)は1スロットに1機能分の設定しか持たないこの版で、機能0だけを有効にします。将来マルチファンクション機器を実装する場合は、それぞれの機能に構成空間を持たせてから追加します。

[個別試験](test-pci-function.py)では元のソースZIPからポート処理、構成ヘッダー、BIOS分岐を取り出し、スロット12の1枚を検査します。ポートとBIOSの検出は両方とも8件から1件になり、未実装機能への書き込み通知は21回から0回になりました。BIOSの1、2、4バイト書き込みではすべて読み出し専用ビットを維持し、デバイスへ各1回通知し、CF8hのアドレスを元に戻しました。機能1の書き込みでD000領域の設定が変わらないことも確認しました。

[NP2kai版](../NP2kai/0127-pci-function.patch)では同じ問題を[通常コアの機器試験](../../Tests/CoreBench/Devices/cirrus.inc)で確認できます。NP21/W用の変更は仮想カードを追加せず、上記の2枚目検索と構成ヘッダーの差分から独立して適用できます。

## システム・IDE・サウンドのBIOSを最後まで読めなかったとき

元の処理はゲストメモリへ直接読み込み、後からバイト数を調べます。
例えば8,191バイトの `ide.rom` を渡すと、先頭に内蔵BIOSを配置しても、
その末尾から読み込みの終わりまではファイルの内容が残ります。
[差分](rev108b7-rom-complete.patch)は読み出し先を一時領域に変更します。
システムは96 KiB、IDEは8 KiB、サウンドは16 KiBがそろったときだけ反映します。
領域を確保できなかった場合もファイルを閉じ、従来の読み出し失敗時の処理に進みます。
候補名の探索順、内蔵IDE BIOS、正常時のマッピングは維持します。可変長のSCSI ROMには適用しません。

[試験](test-rom.py)は各版の読み込み処理と内蔵IDE BIOSのデータを使います。
[模擬ファイル](test-rom.c)で、ファイルなし、0バイト、1バイト、半分、1バイト不足、ちょうど、1バイト超過を試します。
システムのE8000h、IDEのD8000h、サウンドのD0000hとD4000hで、範囲内の全バイト、両端の外側、割り当てビット、開閉と一時領域の解放を確認します。
β7・β8とも、変更前は28件中11件で一部のデータが残りました。システムが3件、IDEが2件、サウンドが各3件です。
変更後は一時領域を確保できない条件も加えた各56件で残留は0件でした。
AddressSanitizerとUndefinedBehaviorSanitizerを有効にしています。実機ROMやWindowsの起動はこの試験には不要です。

## GP-IB BIOSのファイルの閉じ忘れと短い読み出し

[差分](rev108b7-gpib-reset.patch)は `cbus/gpibio.c` の `gpibio_reset` だけを変えます。
元の処理はメモリスイッチ4のビット5を見る前に `gpib.rom` を開きます。
無効の場合と、有効でも読み出しが8,192バイトに満たない場合に、ファイルを開いたまま戻ります。
スイッチを先に確認し、有効なら一時領域に読み出してファイルを閉じます。全量がそろったときだけゲストメモリに転送します。
読み込みに成功した場合の D4000h～D5FFFh の割り当て、IRQ、モード、アドレスの扱いは従来どおりです。
機器のコマンド処理は追加しません。

[個別試験](test-gpib.py)では、各版の関数を取り出して[模擬ファイル](test-gpib.c)を使います。
ファイルなし、0・1・8,191・8,192・8,193バイトの6条件とスイッチのオン・オフを
組み合わせ、各32回、計384回リセットします。β7・β8のどちらも、開いたままの件数は
256件（無効時160件、短い読み出し96件）から0件になりました。無効時にはファイルを開く処理を呼び出しません。
有効時に1または8,191バイトだけ残るケースも各64件から0件になりました。全8,192バイトと割り当てビット、両端の隣のバイトも確認します。
さらに一時領域の確保失敗時にメモリが変化せず、ファイルを閉じることも別途確認します。
実機ROMを配布物に含める必要はありません。

NP2kaiでは[開閉の修正](../NP2kai/0146-gpib-reset-open.patch)と、システム・IDE・サウンド・GP-IBに共通する読み込みの修正（0149）に分けています。
NP2A独自のROM選択設定には依存しません。

## 保存中のホストアドレスをなくす

Windows 2000の同じ処理を複数回再生したところ、CirrusとPCIの保存内容にプロセスごとの差がありました。[差分](rev108b7-device-state.patch)は次の2点を変更します。

- Cirrusの初回BitBLT前は転送位置のポインタがNULLになり得ます。そこで配列先頭との差を求めるとCの動作が未定義です。未開始時は2個のゼロを書き、復元時も開始位置が終了位置より後ろの場合や、終了位置がバッファ末尾を超える場合は先頭に戻します。転送中の有効なオフセットと末尾の直後は保存できます。
- PCIの構造体をそのまま保存するとレジスタ書き込み関数のアドレスが残ります。保存時は複製上で各スロットの `regwfn` を消します。復元時も旧ファイルの値を消し、従来の `pcidev_bind` と `pc98_cirrus_vga_load` で実行中の関数を設定します。

レコード長、バージョン、PCI設定空間、関数の再登録順を維持します。ポインタ幅が異なるビルド間の互換性や、転送の途中で保存した場合のROPの再現は別件です。

## 再現方法

配布物の中にあるソースZIPのSHA-256は `c47f566fc6f70ccfb5b9317a2a4f363c8b4d9fe44dde23e3303c8ccdc1a3b482` です。リポジトリのルートで以下を実行します。

```sh
python3 Patches/NP21W/test-state.py /path/to/np21w-src-rev108-scanlines-v2.zip
```

Python 3、Git、Clangが必要です。テストは対象5ファイルの内容を照合し、一時ディレクトリで差分を適用します。変更したCの処理、元のPCI型、転送位置を進めるマクロを取り出し、メモリ上の入出力でASanとUBSanを有効にして実行します。Windowsやゲストディスクは不要です。対象版と異なるファイルは自動で更新せず、再登録経路と構造体を再確認してください。

M4 Max上で全32スロット、旧形式、メモリ確保失敗、PCI以外のレコード、転送前と8,193通りの位置、範囲外3例を確認しました。対応するNP2kai版では [0108](../NP2kai/0108-device-state.patch) と [実際のコアを使う試験](../../Scripts/test-core-devices)に加えて、Windows 2000を起動して復元を確認しています。

**上流での確認項目**　NP21/WのWindows版全体は未ビルドです。採用前にWindowsの32ビット版・64ビット版で、PCIの有無と内蔵Cirrusの有無を変えて保存し、別プロセスで復元してからPCI設定の読み書きと画面転送を確認してください。

## NT共有ドライブの一覧とバッファの境界

[Hostdrv for Windows NT 1.5](https://simk98.github.io/np21w/help/hostdrv.html) でWindows 2000から共有ドライブを開くと、Mac版ではドライブが見えても一覧が空になりました。長さの判定がホストの `MAX_PATH` に依存し、Windows向けの616バイトがMac上で8,288バイトになっていました。さらに、元の複数件処理は長さが1件分と一致すると0件、2件分なら1件しか返せません。この境界条件はWindowsで `MAX_PATH=260` でも発生します。

[差分](rev108b7-hostdrvnt.patch)はWin32版の従来の固定長を保ちます。ファイル名の開始位置94バイトと260個のUTF-16コード単位を合わせ、[Microsoftの配置規則](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/ntifs/ns-ntifs-_file_both_dir_information)に従い8の倍数に切り上げます。616はこのドライバとの取り決めで、NT一般の固定長ではありません。

- 1件指定のときは長さを確かめてから検索を進めます。容量不足で再試行したとき先頭の1件を失いません。
- 複数件のときは残り領域と1件の長さが同じなら格納します。各件のサイズと名前の末尾をクリアし、最後のレコードの先頭4バイトだけをゼロにします。

```sh
python3 Patches/NP21W/test-hostdrive.py /path/to/np21w-src-rev108-scanlines-v2.zip
```

テストは公式ソースのハッシュを確認し、差分の適用後に実際の型、長さの計算、初期化、単独・複数の格納ループをコンパイルします。検索カーソルとゲストメモリはテスト用です。両方のパス長について615、616、1,231〜1,848バイトの境界と再試行を確認しました。WindowsホストではNTFSの短縮名、長い名前、空ディレクトリ、エクスプローラの再読み込みも確認してください。

RSのフォルダ選択、読み取り専用の実装、ポートの接続は [0116](../NP2kai/0116-rs-hostdrive.patch) と [ntshare.c](../../Sources/NP2Core/rs/ntshare.c) に分離しています。

## NPDISPの画面内転送で退避する範囲を減らす

rev108β7は、重なった領域に対する論理演算で転送元を事前に保存しています。[差分](rev108b7-npdisp-row.patch)は結果を保ったまま、ブラシを使わない単一矩形で必要な退避を最大1行に抑えます。複数の矩形が絡む場合やブラシが必要な場合には従来の経路を使います。ゲストのクロック計算、描画範囲の通知、ドライバとの通信は変更しません。

- 下へ移動する場合は下の行から、上へ移動する場合は上の行から処理します。
- 同じ行を右へ移動する論理演算で、未処理の画素に上書きする場合だけ元の1行を保存します。単純コピーは従来の `memmove` で処理します。
- 1024×768・32ビットの矩形を右に1画素ずらしてXORする例では、バッファの要求サイズが3,145,728バイトから4,096バイトになります。すでに確保済みの領域が解放されることや、プロセスの常駐メモリがその分減ることは意味しません。

```sh
python3 Patches/NP21W/test-npdisp.py /path/to/np21w-src-rev108-scanlines-v2.zip --sanitize
```

公式ソースをハッシュで照合し、元の矩形退避とパッチ後の処理を同じプログラムに組み込みます。M4 Maxで8・16・24・32ビット、転送元を使う12演算、全方向の重なり、幅の広い行など14,161例を比較し、行の余白も含めて一致しました。対象は転送関数です。Windowsホストの本体では、クリッピングやフレーム更新も含めた確認が必要です。

ゲスト側で確認するには [Windows 2000用の試験ディスク](../../Docs/RS/windows2000-desktop.md#動作を確かめる) の `DRAW.BAT` を使います。PC-9800版SP4では、同一ビットマップ上の重なるXORで、比較用のメモリ描画も転送前の値から求めた結果と異なることがありました。この操作だけは元の画素を別に保存して判定し、`screen=0` が正解です。RSの結果は[測定記録](../../Docs/RS/windows2000-performance.md)に記載しています。

## Cirrusの画素書き込みの判定をまとめる

PC-9800版Windows 2000 SP4でXe10を使うと、ドライバがMMIOを有効にしたまま、制御レジスタから離れた画素にも32ビット単位で書き込みます。従来はバイトごとに同じモードと転送先を調べていました。[差分](rev108b7-cirrus-packed.patch)は、連続した通常の画素に収まる16・32ビット書き込みだけ、最初に一度判定します。メモリの境界、MMIO、プレーナ、色展開、BitBLTへのデータ転送、ビッグエンディアンでは元の処理を使います。5446用の特例と更新通知の呼び出し順も維持します。

```sh
python3 Patches/NP21W/test-packed.py /path/to/np21w-src-rev108-scanlines-v2.zip --timing
```

このリポジトリ内で `--np2kai` も付けると、[0118](../NP2kai/0118-perf-cirrus-packed.patch) の適用前後も調べます。各ソースにつき通常と `TARGET_WORDS_BIGENDIAN` の2通りでそれぞれ2,621,440例をASan・UBSan付きで比較しました。VRAMと更新フラグ、模擬したMMIO・BitBLTなどの呼び出し記録が全例で一致しました。ビッグエンディアンは条件コンパイルの試験です。

| rev108β7の書き込み幅 | 位置 | 変更前 | 変更後 |
| --- | --- | ---: | ---: |
| 16ビット | 整列 | 57.381 ms | 26.135 ms |
| 16ビット | 1バイトずらす | 57.212 ms | 26.196 ms |
| 32ビット | 整列 | 55.296 ms | 13.853 ms |
| 32ビット | 1バイトずらす | 57.279 ms | 13.834 ms |

`--timing` はM4 Max・Clang `-O3` で関数だけを計測した例です。1行1,600バイトの画面で320×192画素・16ビット色の矩形を256回書き込み、前後の順序を交互に変えた10試行の中央値です。`cpu_physical_memory_set_dirty` は対象ソースと同じ空の関数です。各試行で4 MiB全体も比較しています。Windowsホストでのアプリ全体の速度は別途測定が必要です。
