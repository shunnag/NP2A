# RSの検証を再現する

[操作](README.md) · [ビルド24の結果](build24.md) · [CPU](core.md) · [複数CPU](smp.md) · [Appleシリコン](host.md) · [描画の調査](timing.md) · [性能](results.md) · [移植](port.md)

## 外部ディスクを使わずに確認する

AppleシリコンのMacで、リポジトリのルートから実行します。Xcodeのフルインストール、Python 3.9以降、[トップの手順](../../README.md#macで試す)のサブモジュールが必要です。普段のアプリやディスクを開く必要はありません。

```sh
export DEVELOPER_DIR=/Applications/Xcode.app/Contents/Developer
Scripts/test-rs-suite
```

[このコマンド](../../Scripts/test-rs-suite)は一時ビルドを共有し、ClangでPC-98の起動ディスクを作って順に実行します。実機のBIOSやフォント、ゲーム、外部OSは不要です。エラー時はそこで止まり、終了コードが非ゼロになります。成功時の末尾は `NP2A-RS standalone tests OK` です。

| 試験 | 判定方法 |
| --- | --- |
| `test-rs-cpu` | 75通りの起動試験を自動とインタープリタで実行。例外番号・保存IP・レジスタ・メモリをゲスト自身が確認し、最後に `52539821` を返す。主要な変換経路で実際に生成コードを通った回数も確認する。 |
| `test-rs-lab` | 1・2・4・8 CPUの計算、共有カウンタ、画面への表示を検査。誤った期待値を入れたディスクで失敗することも確認する。`--x87` で[浮動小数点の12モード](README.md#cpu-labでx87を試す)を選べる。 |
| `test-rs-fallback` | 署名を変えた一時バイナリを使用。JITと仮想化の両方、JITだけ、どちらもない状態で、動作方式と540フレームの出力を照合する。 |
| `test-rs-clocks --quick` | 1 CPUのPIC・APIC、2 CPUのAPICで、各2種類の基準周波数・5倍率・2サンプルレートを検査する。 |
| `test-rs-smp --cpus 2 --states` | 2 CPUの保存・再開を連続運転と照合し、1 CPUの記録に切り替えたときの残存状態も調べる。 |

`Scripts/test-rs-suite --full` にはCPU Labのx87版と[保存状態からのディスク復元試験](windows2000-performance.md#同じ起動区間を比較する)も含まれます。クロックは25倍率・6レートの300構成、SMPは2・4・8 CPUで割り込み・ページング・同期・保存状態と5通りのスケジューラを照合します。さらにRSを含まない一時ビルドと、実行途中のCPU・RAM、PC-9821・80286・V30でのディスク起動を比較します。`--full` はこの範囲の一括指定です。以下の外部記録、OS、Macアプリ、負荷試験、移植の検証は個別に行います。

### Windows用の周辺機器を単体で調べる

`Scripts/test-rs-nd2-core` は、Xe10、NPDISP、追加SCSI、NT共有ドライブ、クリップボード、ジョイスティックを一時ビルドの中で検査します。`--asan` でAddressSanitizerを有効にできます。通常の機器検査は `Scripts/test-rs-suite --full` に含まれます。

Xe10の検査では実コア上でページテーブルを構成し、RAMからVRAMへの転送を512通りの条件で1命令ずつの実行と比較します。途中でCPUの持ち時間が切れる場合、ページの末尾で加算が桁あふれする場合、減算でオーバーフローする場合も含みます。CPUの保存領域とVRAMの1ページ全体が一致すること、画面モード・変換・権限が変わると書き込む前に通常処理へ戻ることを確認します。実際のWindows用には[画面の画素を照合する試験](windows2000-performance.md#画素の照合)もあります。

### Windows 2000のドライバと入力

Windowsを用意せずに、仮想HDDを複製する処理や失敗時の保護、描画結果、ホイールの受け渡しを調べられます。リポジトリのルートから実行します。

```sh
python3 Tests/RS/PCI/test-copy.py
python3 Tests/RS/ND2/test-setup.py
python3 Tests/RS/ND2/test-samples.py
Scripts/check-rs-win2000-samples
python3 Tests/RS/Mouse/test-copy.py
Scripts/test-rs-nd2 --sanitize
Scripts/test-rs-nd2-core --asan
Scripts/test-rs-voodoo2 --software-only --asan
```

| 実際のWindowsで確認する内容 | 手順と条件 |
|---|---|
| 2 CPU、Xe10から専用ディスプレイへの切り替え | [NPDISPの準備](windows2000-nd2.md#xe10の環境から設定済みの複製を作る)で `--output` を省略すると複製を残しません。 |
| DIB の上下反転とページ境界 | [RSUPLOAD](windows2000-effects.md#画像の上下と行間の余白を照合する) で画面とメモリ上の画像を 48 回比べます。 |
| 文字・線・半透明・画像の拡大縮小 | [GDIの比較](windows2000-nd2.md#比較する)でWindowsのメモリ上の画像と画面を照合します。 |
| 左右のボタン、ホイール、キャプチャ、復元 | [RSMOUSEの試験](windows2000-wheel.md#作り方と試験)にはNPMOUSE 1.1のW2K版を入れた複製を使います。 |
| 日本語のスクロール | [入力到着、描画の完了、画素の一致](windows2000-wheel.md#日本語のスクロールを測る)にはRSMOUSEを導入済みの複製を使います。 |
| PCIバスと増設カード | [PCIの準備](windows2000-pci.md)・[Voodoo2の試験](voodoo2.md#テストを自分で実行する)。`Scripts/test-rs-voodoo2 --verify-metal` はWindowsなしでも実行できます。 |

### 割り込みの期限を短縮したときの時計

`Scripts/test-rs-clocks` は、1 CPUのPIC構成、1 CPUでAPICを有効にした構成、2 CPUのAPIC構成を順に起動します。各構成で基準周波数2種類、倍率25種類、サンプルレート6種類を組み合わせ、上限の前後を含む900通りを検査します。`--quick` は60通りです。

[時計の試験](../../Tests/CoreBench/inspect.c)では、命令を実行する前に設定した終了予定を2,048クロックに短縮し、開始から37クロック後にもう一度RDTSCを読みます。APIC側の時計は起動時に0から始まり、PIC側では先に加算したクロックから未経過分を差し引きます。この試験では初期値を意図的に異なる値に設定し、どの時計を使ったかと、2回の読み取りの差が37かを確認します。

### リセット直後の時刻カウンター

[RESETTSC](../../Tests/RS/reset-tsc.S)はPC-98の起動ディスク上で、最初のRDTSCの上位32ビットがゼロで、その後も単調に増えることを調べます。`Scripts/test-rs-cpu --case RESETTSC --case TIMESTAMPS` でMSRへの書き込み、特権、TSC_AUXとあわせて確認できます。

Windows 2000のために1 CPUのAPICを試す過程で、通常の1 CPUでもリセット直後に値が巻き戻る問題を再現しました。イベントの実行前に終了予定時刻までを加算し、RDTSCで残り時間を差し引いているため、途中でCPUだけをリセットして加算分を消すと負の値に相当する64ビット整数を返します。[0104](../../Patches/NP2kai/0104-ia32-reset-tsc.patch)はCPUリセット時に、時間幅が途中で短縮されても最初に加算した `baseclk` を復元します。[0107](../../Patches/NP2kai/0107-rs-shutdown-reset.patch)でその直後にRSの追加CPUと変換キャッシュを初期化します。外部リセットと状態読み込みでは以前の予定時刻を引き継ぎません。

別の測定用FDで、起動直後にRDTSCPを読み、1万回の減算と分岐の後に再度読みました。倍率8の初回は修正前が2⁶⁴ − 169,067、修正後は4,271、2回目は94,297でした。倍率16の初回は2⁶⁴ − 320,898から4,303に変わりました。修正後は各倍率で、標準の1 CPU、1 CPU＋APIC、2 CPUの起動CPUが同じ値を返しました。数値はこのFDでの観測です。回帰試験は特定の開始時刻に固定していません。

### x87とSSEの精度、例外、メモリ

`Scripts/test-core-x87-ops --rs` は、DOS と同じ実モードで独立したゲストプログラムを実行します。[Arm64 の直接実行](../../Tests/RS/ND2/x87.inc) は `Scripts/test-rs-nd2-core` で別に確認します。丸めの境界、負の数、直後の読み戻し、`FXCH`、次の正確な変換を組み合わせ、出力ビットと PE・C1 を照合します。

[4バイトの転送と変換](../../Tests/RS/xmm-words.inc)では、未対応ページのプリフェッチ、境界直前のMOVD、MMXとXMMの上位ビット、MXCSRの丸めと例外を調べます。#PFでの再実行と#GP、#NM、#XMでレジスタやメモリの一部だけが変わっていないことも確認します。

[部分転送の試験](../../Tests/RS/xmm-moves.inc)では、8バイトだけ読み書きするMOVLPS、MOVHPS、MOVLPD、MOVHPDを調べます。レジスタ間ではMOVHLPSとMOVLHPSが反対側の半分を読み、転送先と転送元が同じ場合もあります。負のゼロやNaNのビット列、MOVMSKPS/PDの結果、比較とMXCSRも確認します。

```sh
Scripts/test-rs-cpu --case XMMWORDS --case XMMMOVES --case XMMPAGES --case MEDIA --case MEDIAPAGES
Scripts/test-rs-cpu --reference --case XMMMOVES --case MEDIA --case MEDIAPAGES
```

`XMMPAGES` はRS専用です。書き込み先の8バイトがページをまたぎ、後半へ書けないときは、先頭だけ書き換えられていないことと、修復して再実行できることを検査します。従来コアとは[オペランドが重なる場合のSSE修正](port.md)を分けて試します。

`Scripts/test-rs-suite --full` には、[演算と変換](../../Tests/CoreBench/x87.c)のSoftFloat照合、CPU実行中の比較、保存・再開が含まれます。[X87PAGES](../../Tests/RS/x87-pages.inc) はページ境界、読み取り専用ページ、別の仮想アドレスからのコード更新を検査します。[X87ROUND](../../Tests/RS/x87-round.S) は3種類の精度と4方向の丸めを切り替え、整数だけで計算した期待値を使います。

```sh
Scripts/test-rs-cpu --case X87ROUND --case X87PAGES --case PRECISION --case FPSTRIDE
Scripts/test-core-x87 --mpfr 10000000
python3 Tests/RS/x87-round.py
Scripts/test-rs-hot --suite x87 --suite simd --asan --samples 50000
Scripts/benchmark-rs-x87 --show-samples
Scripts/benchmark-rs-x87 --rounding --show-samples
```

2行目はMPFR・GMPと `pkg-config`、3行目は `qemu-system-i386` を使う追加検証です。QEMUでも[WindowsとCPU Labの積和](../../Tests/RS/Work/win32-x87.S)を12モードで実行します。各モードでレジスタ内とメモリ経由の答えを1ビットずつ変え、24回すべてで該当するモードと誤りの種類を返すことも検査します。

最後の2行は実験前のRSと当時のFPU制御処理をGitの履歴から読みます。`--repeat 0` を加えると時間を測らず、演算とステートの相互読み込みだけを確認できます。`--rounding` は仮数24・53・64ビットと4方向の丸めを組み合わせ、各条件で乗算と加算を400回ずつ繰り返した結果を整数で求めた期待値と比べます。[再現条件、測定値と適用範囲](x87.md)も参照してください。

Windowsの[RSSMP.EXE](windows2000.md#使えるcpuを1つずつ調べる)と共通の演算をOSなしで確認できます。1行目は各CPU数でJITとインタープリタの全フレームと最終RAMを比較します。2行目はビルド済みのMacアプリで4 CPUの検査を実行し、画面を新しいフォルダに保存します。

```sh
Scripts/test-rs-lab --x87
Scripts/test-rs-app --app out/NP2A-RS.app --cpus 4 --x87 --screens out/x87-screens
```

[FPSTRIDE](../../Tests/RS/fp-stride.inc) は16バイト境界を維持する配列と、最初または2回目にずれる配列を検査します。複数CPUでは、`Scripts/test-rs-smp --worker-case fp-stream` でタイマー割り込みとページ変換を含めて検査できます。`Scripts/benchmark-rs-smp --case fp-stream --fixed` で同じ総仕事量の結果をCの計算とも比較できます。

### TSOを利用できない場合

[実行方式の切り替え](host.md#tsoを使える範囲)は、単体で応答を変える試験と、実際にHypervisorを使ってゲストを動かす試験の両方で検証します。

```sh
Scripts/test-rs-host
Scripts/test-rs-host --no-tso
Scripts/test-rs-fallback --simulate-tso
```

最後のコマンドには、仮想化を利用できるAppleシリコンのMacが必要です。TSOは任意です。TSOの実動作も必須にする場合は `--require-tso` を付けます。[一時ビルドの応答](../../Tests/RS/hvf-replies.h)は、試験用ファイルをコピーしたディレクトリ内だけで切り替えます。通常の8条件のあと、次の7条件で同じ起動ディスクを使います。

- TSOレジスタがない、設定を拒否、設定を無視、変更後に読み返せない場合は、通常のArm順序の仮想CPUで実行します。最後の条件では仮想CPUを作り直します。
- 作り直せない、TSOを明示的に解除できない、起動時の確認後に仮想CPUを確保できない場合は、直接JITに戻ります。最後の条件だけ実行中のエラーが1回必要です。

全15条件で実際の動作方式を検査し、540フレームの記録がインタープリタと一致しました。通常のアプリには試験用の応答を入れていません。

### 制御・デバッグ・診断レジスタ

`Scripts/test-rs-cpu --case SYS386 --case SYS486 --case SYS486SX --case SYSMODERN --case PRIV386 --case PRIV486` は、[実モード](../../Tests/RS/system.S)で読み書きや不正命令例外を、[保護モード](../../Tests/RS/task.inc)でCPL 3からの6回の特権命令について例外の種類、エラーコード、復帰先、レジスタを検査します。`PRIV486` では同じ組に入れた別のエントリが `INVLPG` 後にも残ることを調べます。`--reference` では `SYSMODERN` にCore i Gen 1を使い、[本流から分けた構成](port.md)でも同じコードを実行できます。

`FETCH` は[コピーした命令列](../../Tests/RS/fetch.inc)の即値の前半と後半を、ページングしていない基本RAMの `40000h` とHMAの `108000h` の両側に置きます。別の処理から後半だけを書き換えた場合と、同じ分岐の先で実行する命令の値を直前で書き換えた場合の両方を調べます。

[KERNELCSとKERNELPG](../../Tests/RS/kernel.inc) は同じセレクタ・命令位置の参照先を4,096周にわたり交互に変え、32ビットの遠距離転送と割り込み復帰を検査します。ページングの有無を変え、アクセス済みビットの設定、OF・CF・IOPLの復元、CALLとIRETでの `#NP` の修復と再実行、記述子とスタックの重なりも確認します。自動では短縮した経路の遠距離転送が12,000回以上、割り込み復帰が4,000回以上必要です。`--reference` で従来のCore i Gen 1設定でも同じディスクを試せます。

### 命令単位で止める試験

[実モードの診断](../../Tests/RS/trace-step.S)は、`INT 1` のハンドラからTFを立てたまま戻ります。修正前は、次の命令の手前で同じIPが2回記録され、`CLI` の後は停止しなくなりました。`POPF` や `IRET` がTFを立てた場合に停止するのは、[その次の命令を実行した後](https://www.scs.stanford.edu/nyu/04fa/lab/i386/s12_03.htm)です。[0095](../../Patches/NP2kai/0095-ia32-single-step.patch)では命令開始時にTFを記録します。命令自体がTFを下ろす場合とソフトウェア割り込みでハンドラに入る場合を区別します。

- `STI` はマスク可能な割り込みを遅らせます。`MOV SS` と `POP SS` はデバッグ例外も次の命令の後へ送ります。`CLI` でTFは解除されません。
- REPの各要素で停止し、続きがあるときだけ先頭を指します。初期CXがゼロならメモリには触れずに先へ進みます。旧386の一部には[2回に1回しか停止しない正誤表](https://pcjs.jdmulloy.com/documents/manuals/intel/80386/)があり、ここでは通常の仕様を採りました。
- 実モードでは36件のIPとCX、DR6のBSを確認します。QEMU TCGの別試験では、最後に残り回数がゼロでもREP先頭で1回余分に停止してから次に進みました。QEMUの停止回数を正解とはしていません。
- [保護モードのSMP試験](../../Tests/RS/smp-trace.inc)ではCPUごとに異なる回数の `REP STOSD` を実行します。2・4・8 CPUとも自動とインタープリタで記録が一致し、8 CPUでは合計4,124回の停止とRAMの内容も一致しました。

### 待機と割り込みからの復帰

`Scripts/test-rs-cpu --case HALT` は[実モードの起動コード](../../Tests/RS/halt.S)で、通常の `HLT` と、2つのプレフィックスを付けた `66 67 F4` を実行します。[80386の説明](https://www.scs.stanford.edu/05au-cs240c/lab/i386/HLT.htm)に従い、割り込みでスタックへ積むIPは命令の直後とします。修正前はプレフィックスがあると画面のIRQ2で2バイト、TFによるデバッグ例外で3バイト手前でした。デバッグ例外の後にもう一度IRQ2を発生させ、待機中の印が残らないことも確認します。

[0098](../../Patches/NP2kai/0098-ia32-halt.patch) では最後の `F4` の位置で待機し、割り込みやデバッグ例外を受け取ったときにだけ次へ進めます。待機中の命令を読み直しません。DMAは引き続き動かします。この修正は0095と独立して適用できます。

[保護モードの試験](../../Tests/RS/smp-halt.inc)では、相手の待機中に `F4` を `NOP` に書き換え、待機を続けることを確認してからプロセッサ間割り込みを送ります。役割を交替してもう一度行います。修正前には書き換えだけで起きてしまいました。修正後は2・4・8 CPUで自動とインタープリタのいずれも両方の割り込みを受け、復帰先は `1FF01h` と `1FF23h` でした。

### 入力命令の途中で変わるメモリ

`Scripts/test-rs-hot --suite ports --samples 250000` では、[試験用の機器](../../Tests/CoreBench/inspect.c)が入力ごとに値を変えます。途中で実行時間を使い切る場合や、次の命令が調べるビットを変える場合も試します。ポート番号とデータのほか、機器が読み取ったIP、残りクロック、レジスタ、フラグの記録も照合します。

ページング中に2回目の `IN` 処理で即値が変わったときは、その入力を同じ初期状態から2通りの方法で実行します。

1. 実行中のページの命令を書き換えます。
2. 元のページをそのまま残し、新しい命令を別の物理ページに用意します。2回目の入力でページ表の対応を切り替え、当該ページのTLBエントリを無効にします。

両方でCPUの最終状態、機器が記録した値、時刻と読み書きの回数が一致する必要があります。I/Oへのアクセス許可は別の `Scripts/test-rs-cpu --case PORTS` で調べます。

25万件の入力のうち7,894件でこの交換を実行しました。従来コア、RSのインタープリタ、自動ですべて一致しました。別の一時ビルドで機器側の `tlb_flush_page(0x60000)` だけを外したときは、3方式とも入力番号2,627で差を検出しました。書き換えた場合は終了IPが `702h` で入力が21回、古い対応を残した場合は `706h` で3回でした。

### システムポートのアドレス

`Scripts/test-rs-cpu --case IOALIAS --case IO16` は[同じ起動コード](../../Tests/RS/io-alias.S)で `SYSIOMSK=00d1` と `ff00` を比較します。Windowsや外部のディスクは不要です。

- 各アドレスについて、`00F0h` の読み取り、A20を有効にする `00F2h` の書き込み、CPUをリセットする `00F0h` の書き込みに相当するかを検査します。
- 上位バイトが `01h`、`02h`、`03h`、`10h` の場合、前者でのみ同じ機器に届きます。`04h` では両方とも届かず、`00h` ならどちらも届きます。失敗時は `bad0` に続く4桁が検査中のポート番号です。
- リセットの直前に `37h` に `0Eh` を書いてSHUT0をクリアし、`0000:0404h` に復帰用のSPとSSを置きます。リセットが起きると[内蔵BIOS](https://github.com/AZO234/NP2kai/blob/5939e0c6d5985c4c08fc70f289a83290e5d3e6f7/romimage/BIOS/BIOSFD80.ASM#L22-L30)の `RETF` で指定先に復帰し、起きなければ `OUT` の次の命令に進みます。検査するのは一時的なエミュレータ内だけです。
- [Windows 2000のセットアップ](windows2000.md#デバイスの検出中に再起動するとき)では16ビットのアドレスを使います。以前のソフトが前提とする応答も独立に検査できます。

### ページをまたぐ転送

`Scripts/test-rs-cpu --case REPPAGES` は[専用の32ビットコード](../../Tests/RS/rep-pages.inc)で `REP STOSD` と `REP MOVSD` を調べます。連続するページの途中から別の物理ページを割り当て、書き換えてはいけない領域の値も検査します。2つの仮想アドレスに同じ物理領域を割り当てる試験では、4バイトずつ転送先を先へずらし、直前の書き込みを次の要素で読み返します。

書き込み禁止の宛先や未割り当ての転送元にまたがる要素で、ページフォルトを発生させます。最初の1,024要素が完了し、残り8要素を示すECX、ESIまたはEDI、CR2とエラーコードが正しく、未完了のデータを先に転送していないことを検査します。ハンドラで対応するページを割り当てて戻り、残りも含めた最終結果を照合します。

`Scripts/test-rs-hot --suite rep-pages --samples 250000` はページの割り当て、TLBが温まっている範囲、特権レベル、書き込み保護、アドレス幅、転送単位、残り時間を変えます。各要素を全バイト読み取ってから書き込む[参照計算](../../Tests/CoreBench/inspect.c)と、従来コア、RSの自動・インタープリタを比較します。25万入力で転送結果・再開位置・残り時間が参照と一致し、CPUの記録とページ表のチェックサムは3方式で一致しました。REP本体は共通のC実装を通ります。

## PC-9800版Windows 2000の起動とHAL

### PC-9821の初期設定と復元

`Scripts/build-mac --test` は一時フォルダを使い、1 CPUからの復元、リセット後の2 CPUとAPIC、Mac側の実行方式だけを戻した場合の即時反映、Windows 2000の確認画面でボードだけを変更した場合のリセット案内を調べます。PC-9821のレポートには `machineTypeSwitch.rsDefaults` と、日本語・英語の確認画面が残ります。

初期設定のままゲストを試すには、PCIなし・Xe10・86音源のPC-9800 MPS環境をシャットダウンし、HDIかNHDのパスを `SYSTEM_DISK` に指定します。次の試験は一時コピーを使い、INI、CPU数、実行方式を外から指定しません。8画面の設定がすべて初期値と一致し、2 CPUが起動して画面が800×600になることを確認します。

```sh
Scripts/test-rs-app-win2000 --defaults --disk "$SYSTEM_DISK" --expect-size 800x600 --frames 18200 --trace-pacing
```

自動ログオン後にデスクトップが表示され、86音源のドライバが入っている場合は、`--rsinfo-fd 15500` を追加すると、試験用FDからプログラムを起動して音声信号も検査できます。

### 速度、音声、画面を分けて読む

`Scripts/test-rs-app-win2000` の `Normal speed` は早送り後にエミュレータが進めたフレーム数から求めます。ゲームの描画回数は `--gpu-log` で別に調べます。

- `underruns` は音声キューが不足した回数、`frames dropped` は捨てた音声フレーム数です。`Padded audio` は不足分を無音で補った長さです。音声をミュートした試験でも集計します。
- `Renderer timing` の `framesNotShown` は Metal が取り込む前に後続の画面に置き換わった発行分です。`droppedPresents` は混雑や描画先の不足で描画できなかった回数で、同じ画面の再試行もあります。両方を足して映像の欠落数にはできません。
- `--presentation-window` では `Window timing` の `windowRefreshes`、`windowDraws`、`windowRetries` が実ウインドウの区間です。`framesPublished` は再生開始時の発行数を引いた値です。ほかの値は描画側の累計で、起動直後の 1 枚を含む場合があります。旧版から届かなかった項目は省きます。
- `draws` は描画の送信回数です。実際に表示された画像は `--presentation-window --flips --gpu-log` と [`--delivery`](../../Scripts/report-rs-gpu) で、Metal から表示時刻が返ったものを数えます。

### 起動後の画面が進まないとき

`Scripts/test-rs-app-win2000` に `--final-png end.png --shot-at 15750=desktop.png` を追加すると、
指定した途中の画面と最終画面を所有者だけが読めるファイルに保存します。フレーム番号は
`--frames` より小さくし、保存先には未使用の名前を指定してください。
画質検査の `no timed multi-scene flips` は、条件に合う画面の切り替えを記録できなかったという意味です。
画面を見て、起動したアプリの版や選択項目が入力手順と合っているかを確認してください。

最終フレームまで進んだ場合は、検査が不合格でも、対象ディスクと実行条件、指定した全画面の
照合が済めば画像を保存します。途中終了やタイムアウトは対象外です。
Windows のデスクトップや登録情報が写り得るため、画像は公開しないでください。

### 起動ディスクとHALの確認

手元にWindowsがなくても、`python3 Tests/RS/Win32/replay.py` で、追加CPUの個別実行・一括実行やCPUごとの停止命令の回数を比較する[照合処理](../../Scripts/benchmark-rs-win2000)を検査できます。これは `Scripts/test-rs-suite --full` に含まれます。`Scripts/check-rs-win2000-samples` は[Windowsでの演算](windows2000.md#windowsでの測定結果)と[起動、描画、待機の測定結果](windows2000-performance.md)を元の試行から集計し、表と照合します。`--html Windows2000.html` を付けると、検算した値からオフラインで開けるグラフを作ります。出力先には新しいファイルを指定してください。

署名済みアプリの[コマンドライン起動](windows2000-desktop.md#コマンドラインから起動する)も、Windowsなしで確認できます。

```sh
swift test --filter RSWindows2000LaunchTests
Scripts/build-mac --test
Scripts/test-rs-app-cli --app out/NP2A-RS.app
```

最初の試験ではNP2Aで作ったHDIとNHDを最初のフレームの前に接続し、設定ファイルとディスクが変わらないことを確認します。実際の音声出力ノードに対し、音を補充しない間に各バッファで何回分の音が不足するかも調べます。最後の試験では専用の一時フォルダに空のイメージを作り、ヘッダの異常、読み書きの権限、使用中のロック、日英の表示と終了コードを調べます。普段接続しているディスクは使いません。

以下の追加試験にはお手持ちのWindowsを使います。

- 停止済みのHDIまたはNHDから[署名済みMacアプリを試す](windows2000-performance.md#macアプリの負荷)には `Scripts/test-rs-app-win2000 --disk "$SYSTEM_DISK"` を使います。実行ごとに一時コピーを作り、終了後に元のファイルのハッシュを再確認します。画面、音源、PCIはインストール時の構成に合わせてください。
- 日本語版のCDから[自動検出とF5の選択](windows2000.md#cdだけを使った再試験)を15通り試します。既存の仮想HDDを使わず、使用許諾画面で止まります。
- インストール済みの検証用HDIは、シャットダウン後に[HALとカーネルの照合](windows2000.md#インストール先の確認)ができます。[SP4とKB891861 v2](windows2000.md#service-pack-4と更新プログラム-ロールアップ-1)の場合はそれぞれの更新ファイルを指定します。
- [Win32プログラム](windows2000.md#windows上でcpuと浮動小数点を確認する)で、Windowsが認識したCPU数と、CPUごとのx87の設定、計算結果、[スレッド切り替え時のレジスタ](windows2000.md#同じcpu上で2つのスレッドを切り替える)を検査します。[ゲスト内の計算の計測](windows2000.md#ゲスト内の計算だけをmacで計時する)には、起動ごとに停止済みHDIの複製を使います。
- [停止命令の計測](windows2000.md#停止命令を直接数える)を追加するには `--idle-frames` に待機区間のフレーム数を指定します。CPU Labでカウンタが動くことを確かめてから、デスクトップ待機中と計算中で `HLT` の回数を分けて記録します。

## 公開版と直接比較する

[NP2A 0.86.104.260905.24](https://github.com/shunnag/NP2A/releases/tag/v0.86.104.260905.24) の `ca946a28` をローカルのGit履歴から展開します。[比較スクリプト](../../Scripts/test-rs-release)は公開時のプログラム、検査用コード、起動ディスクを使い、公開版と `NP2A_RS=0`、公開版と `NP2A_RS=1` をそれぞれ比較します。依存先3件も公開時のコミットに固定します。配布アプリのインストールや手元の設定の読み込みは行いません。

既定では PC-9821 を比較し、`--all-cores` で PC-9801 の 80286 と V30 を加えます。
ビルド22以降は [0153](../../Patches/NP2kai/0153-i286-trap-boundaries.md) と [0154](../../Patches/NP2kai/0154-i286-visible-flags.md) の修正が入っています。80286 も公開版と直接比較できます。

```sh
Scripts/test-rs-release --stress 12800
Scripts/test-rs-release --all-cores --stress 12800 --freedos "$media/fd98_2hd.img" \
  --freedos-hdi "$media/fd98_hd_250m.hdi" --elks "$media/fd1232-pc98.img"
```

[0229](../../Patches/NP2kai/0229-gdc-raster-edge.md) で GDC を読む結果が変わり、内蔵 BIOS の待ち時間にも差が出ます。
既定では次の 2 組を一時フォルダで作ります。両方とも公開時の検査器で、全フレームと保存状態の双方向を比較します。

| GDC | 比較元 | RS 無効・有効の比較先 |
| --- | --- | --- |
| 公開時 | 公開版そのまま | RS から 0229 だけを外す |
| 修正後 | 公開版に 0229 だけを追加 | 現在の RS そのまま |

- `--direct-release` は公開版と現在の RS をそのまま比較します。[最初の相違](build24.md#帰線境界と公開版の比較)を再現し、相違箇所で停止します。
- `--shared-main` は [共通部分](../../Scripts/export-rs)と現在の RS を比較します。検査器、起動ディスクの生成コード、依存先を公開時に固定し、80286 と GDC の共通実装を照合します。
  [比較先 8b9c06ce](https://github.com/shunnag/NP2A/commit/8b9c06cedc5a4cb86e39bab9c475f631c6e84476) は N98 第 9 版、[表示の修正と検査](../ja/display-evidence.md)、[観測ログの比較](../ja/dos.md#実機の観測値を-np2a-と比べる)、音声診断を含みます。
`Scripts/benchmark-core` が使う検査コードは公開版に固定します。別に起動する DOS 用プログラム群（`Tests/CoreBench/DOS`）は、この比較先と RS でソースが完全に一致することを検査します。

2.4576 MHz×8、44,100 HzでPC-9821の81項目に画面診断と音楽を加えます。`--all-cores` では80286とV30でも各38項目を実行します。2行目は[4通りのOS起動](#機種別のosとディスク)も各CPUで比較します。実行時間を比較するときは `--repeat 5 --show-samples` を付けます。既定の計時は修正後の組だけで、基準版と RS 有効時の PC-9821 を比較します。

[IDE初期化の修正0117](windows2000-performance.md#ide初期化と本流との比較)がビルド16に入ったため、両方のBIOSをそのまま使えます。検証前に `sxsibios.c` の一致を確認します。メモリ上のFLAGSを含め、公開版の検査器が出す全フィールドを照合します。以前の2種類のBIOSを切り替えた比較は[ビルド15時点の手順](https://github.com/shunnag/NP2A/blob/dd450a655244584750fa03c1caafbac46006df48/Docs/RS/tests.md#公開版と直接比較する)に残しました。

10種類のPC-9821テストと、80286・V30の混合処理でそれぞれ両方向にステートを読み込み、続く48フレームを比較します。ステートファイル自身にはホストのポインタなどが入るため、再開後の動作を照合します。追加CPUがある場合は[複数CPUの試験](smp.md)で別に確認します。

[ビルド24での検証](build24.md)ではOS起動を含めて342件を照合します。RSの有効・無効でそれぞれPC-9821は19群、80286は11群、V30は9群の入力を1群あたり12,800件ずつ検査します。

[ビルド12との比較](https://github.com/shunnag/NP2A/blob/bead74580d422f4d469c1bd963d5b2a4aeac1fe5/Docs/RS/tests.md#公開版と直接比較する)で差が出たWAIT、タイマー、TSSのI/Oマップはすでに本流で修正されています。ビルド18との比較でも、過去に差が出た項目を含めて全件の一致を求めています。

### ビルド21との比較記録

ビルド21との直接比較に `--all-cores` を付けると、80286 の `alu` の 271 フレーム目でメモリの差を検出して止まります。
[0154](../upstream-reports/17-i286-visible-flags.md) で、スタックに保存される FLAGS のビット 1 が 1 になったためです。
元の起動ディスクを使い、検証用コアだけで 266～277 フレームの RAM を取り出すと、
変化は 271 フレームの物理アドレス `003FCh` の 1 バイト（`44h` から `46h`）でした。
ビルド21に [0153](../upstream-reports/16-i286-trap-boundaries.md) だけを加えた時点では全 561 記録が一致し、
0154 まで適用するとこの 1 記録だけが異なります。比較対象から RAM や特定のビットを除く処理はありません。

[共通の修正を取り込んだ版](https://github.com/shunnag/NP2A/blob/ceab78f7888c9569075e75c870a4a3e143692dc4/Docs/RS/port.md)で、RS の有効・無効をそれぞれ検査しました。表の件数は2構成の合計です。

| 比較する版 | 機種 | 結果 |
| --- | --- | --- |
| 公開版21 と RS | PC-9821 | OS 起動を含む 174 件すべて一致 |
| 公開版21 と RS | V30 | 公開版の `compare_suite` で V30 だけを別に実行。OS 起動を含む 84 件すべて一致 |
| 公開版21 と RS | 80286 | `mixed` の保存までの 561 記録で相違は上記と同じ 271 フレーム目の 1 件。互いの保存状態で再開後は一致 |
| `main` の `7a094ce8` と RS | 全機種 | `--shared-main --all-cores` で OS 起動を含む 342 件すべて一致 |

80286 の旧版との読み込みは、[検査器](../../Scripts/benchmark-core)の `run` で、両版にそれぞれ
`mixed` を 560 フレーム実行させて `save` し、各ファイルを両方の版で `resume` して確認しました。
各回とも 48 フレームと終了時の記録が一致しました。ビルド21と当時の RS の 80286 全項目が一致したとは扱いません。

## モード切り替えとページングの診断

[barotto/test386.asm](https://github.com/barotto/test386.asm/tree/cfd052d1e64d5375dea5a681c1eadeed64ceda2c) はエミュレータ向けの独立した診断プログラムです。実CPUでの記録とは分けて扱います。NASM 2.16.03 または 3.02 を用意して実行します。

```sh
Scripts/test-rs-post --source out/test386.zip --download
Scripts/test-rs-post --source out/test386.zip --i386
```

[この試験](../../Scripts/test-rs-post)は指定した版のソースだけを取得し、再実行では `--download` を外せます。`--nasm` で実行ファイルも指定できます。128 KiBのROMと出力ポートの設定は一時コピーに加えます。NASM 3では即値を含むMOVのサイズ指定をメモリオペランド側に移します。圧縮ファイルと生成したROMをそれぞれSHA-256で検証し、[RAM専用の試験環境](../../Tests/RS/Post)でリセットベクタから起動します。アプリには組み込みません。

1. 元の判定では **POST 11hで停止** します。仮想アドレス `0049F000h` のページが不在のとき、ディレクトリエントリは `00003023h` になり、参照済みを示すAビットが立ちます。診断側はAビットが立たないことを期待します。
2. 次にフォルト時のAビットの検査だけを変えます。訪問した有効な上位エントリにはAを要求し、末端には保護違反の場合だけAを要求します。書き込み済みのDビットがクリアされていることと各ページフォルトは検査し続けます。この条件では **33個のPOSTを経てFFhまで進行** しました。元のROMの合格とは数えません。
3. 新しい `RS-CPU (IA-32)` の演算ログは自動とインタープリタでバイト単位で一致し、配布された参照値とは44,926行中44,922行が一致しました。違いは `AX=0181h` を7ビット回転するROLとRCLのOF、および次のテストへの入力の4行です。複数ビット回転の[OFは未定義](https://www.felixcloutier.com/x86/rcl:rcr:rol:ror)です。行番号・変更ビットを含めて検査します。`--strict` は既知の差も失敗とします。

4. `--i386` はIntel 80386を選んで診断側の `CPU_FAMILY=3` と `TEST_UNDEF=1` を使います。元の判定ではやはり11hで停止し、Aビットだけ期待値を変えた場合は両方式とも追加のフラグ検査を通過しました。**演算ログは44,926行すべて一致** です。

[80386DX/SXのTLB更新手順](https://vtda.org/books/Computing/Hardware/ISASystemArchitectureThirdEd_TomShanleyDonAnderson.pdf#page=188)では、PDEのAビットを設定するサイクルがPTEの読み出しに先行します。[Intelのマニュアル](https://kib.kiev.ua/x86docs/Intel/486/230985-003_386DX_Microprocessor_Programmers_Reference_Manual_1990.pdf#page=141)にも通常の読出し・書込みの前にAを設定する説明があります。保護違反まで含めた全実機の動作は確認できていません。元の診断の判定だけを理由に、PC-98のページ変換は変更していません。

[タスク関連の起動試験](../../Tests/RS/task.inc)は別に、PC-9821の通常のメモリとデバイスを使います。`TASKMAP`、`VMGATE`、`VME`、`TASK16`、`ENTERPAGE`、`ENTERWORD` は `Scripts/test-rs-cpu --reference` でも実行可能です。2機種と2方式で6本ずつ、合計24件を検証しました。

## DOS で両方の GDC を調べる

[公開版と同じ N98・G98・T98](../ja/dos.md) を FreeDOS(98) の一時コピーで動かします。下の例は各プログラムで 3 CPU、3 起動経路、μPD7220 と μPD72020、2.5 と 5 MHz、3 倍率を組み合わせた 108 構成です。`--rs` を外すと比較用の従来コアを使います。DOS のプログラムは共通です。

```sh
check_dos_display() {
    Scripts/test-core-dos --rs --freedos "$media/fd98_2hd.img" \
        --freedos-hdi "$media/fd98_hd_250m.hdi" \
        --multiplier 1 --multiplier 8 --multiplier 96 "$@"
}
check_dos_display
check_dos_display --display
check_dos_display --text
```

[垂直同期と Voodoo2](../../Tests/RS/Voodoo2/bus.inc) は `Scripts/test-rs-voodoo2 --verify-metal` で別に確認します。2 回分の画面交換を予約し、垂直同期信号の前後で残り回数と偶数・奇数行の画素を検査します。前の待ち時間を 0 に設定したとき、μPD7220 は待ちを省き、μPD72020 は 64 行待ちます。

## 実CPUの命令記録

### 4 種類の標準記録と 80286・V30 の追加記録

`--rs` は同じツリーの RS 無効時と有効時を比較します。機種を省くと標準は 80386、追加試験は選んだ機種になります。実機記録とも一致することを求めるには `--strict` を付けます。

```sh
Scripts/test-core-vectors --data out/cpu-vectors --rs --download \
    --cpu 80286 --cpu 80386 --cpu v30 --cpu v20 --report out/standard.tsv
cmp Docs/core-vectors.tsv out/standard.tsv
Scripts/test-core-vectors --rs --i286-pairs --strict --ram-bus --data out/cpu-vectors --download
Scripts/test-core-vectors --rs --v30-flags --strict --ram-bus --data out/cpu-vectors --download
```

`--ram-bus` を外すと通常のメモリ配置で比較します。追加試験ではセグメントと FLAGS の 16 ビット全体も照合し、配布元の撤回分を TSV の `revoked` 列に記録します。62h・C4h・C5h は無効なレジスタ指定を含めて ModR/M で集計します。

### 80386EX の全記録

[SingleStepTests/80386](https://github.com/SingleStepTests/80386/tree/96d4dca7dca4111928391204e0bec7b15ebae757) のIntel 80386EX実モード記録を使用します。初回は大きなダウンロードが発生します。ファイル一覧は[80386.txt](../../Tests/RS/80386.txt)に固定し、圧縮ファイルと名前の組み合わせをSHA-256で照合します。2回目からは `--download` を外せます。TSVは未使用のファイル名を指定します。

```sh
mkdir -p out/rs-report
Scripts/test-rs-faults --data out/cpu-vectors --download --all --report out/rs-report/rs.tsv
Scripts/test-rs-faults --data out/cpu-vectors --legacy --all --report out/rs-report/legacy.tsv
Scripts/test-rs-faults --data out/cpu-vectors --i386 --all --report out/rs-report/i386.tsv
Scripts/test-core-vectors --rs --extended --ram-bus --data out/cpu-vectors --report out/rs-report/parity.tsv
```

### 新CPUの命令と例外

[最初の3本](../../Scripts/test-rs-faults)は941ファイルの全件を使います。`--all` を省略すると例外・ソフトウェア割り込みだけです。比較用の従来コアは同じブランチの修正を使い、RSを組み込みません。下表のRS側では新しい `RS-CPU (IA-32)` を選択します。3本目の `--i386` は後述の比較に使います。

| 実機の結果 | 記録数 | 従来コアの一致 | RSの一致 | RSの例外種別の差 | RSのフラグだけの差 | RSのほかの差 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 除算 `#DE` | 996 | 18 | 18 | 0 | 976 | 2 |
| 範囲 `#BR` | 1,846 | 1,842 | 1,843 | 0 | 0 | 3 |
| 不正命令 `#UD` | 34,870 | 3,615 | 34,870 | 0 | 0 | 0 |
| スタック `#SS` | 16,566 | 0 | 16,442 | 113 | 0 | 11 |
| 一般保護 `#GP` | 93,259 | 636 | 93,097 | 141 | 21 | 0 |
| 明示的な割り込み | 2,767 | 2,767 | 2,767 | 0 | 0 | 0 |
| 通常完了 | 1,608,396 | 1,592,323 | 1,592,601 | 557 | 0 | 15,238 |
| 合計 | 1,758,700 | 1,601,201 | 1,741,638 | 811 | 997 | 15,254 |

この比率は記録に含まれる命令・入力の重みに依存します。PC-98のソフトが動く確率を表すものではありません。特に、意図的に作られたセグメント境界や不正なModR/Mが多数含まれています。

- [試験用バス](../../Tests/CoreBench/Vectors/ram-bus.inc)でVRAM・ROM相当の穴を含む先頭 `110000h` バイトをRAMに置き換え、A20を有効にします。[1命令試験](../../Tests/CoreBench/Vectors/inspect.c)は例外をゲストに届けた直後に停止し、汎用・セグメントレジスタ、IP、指定フラグ、メモリ全体と保存フレームを比較します。RAMに想定外の書き込みがあった場合も差になります。
- I/Oは実機器の手前で分離します。入力は全ビット1、出力は破棄します。ポート・幅・方向・回数と、出力値の順序を含む32ビットの集計値を検査します。通常の `CLTS` はTSを立ててから解除を確認します。例外を伴うREPは途中から再開し、通常のREPは自分の命令を書き換える場合に備えて完了する分の時間を与えます。
- 記録装置が追加したHLTの位置にも注意が必要です。`66 0F 8x` が自分の `0F` に分岐する8件と、`RET imm16` が同じ命令に戻る1件は、実際の1回目の分岐先を条件に、もう1命令だけ実行します。命令末尾が `FFFFh` で次の命令取得が失敗する場合も確認します。
- `--strict` は実機との差が1件でもあれば失敗します。通常実行もRSで件数が減った場合、未分類の差が出た場合、種類別・原因別の差が基準を超えた場合に失敗します。基準数の変化だけでは同数の別の失敗を見逃すため、回帰を調べる際はTSVも比較してください。

### 残った17,062件

差を下表の1か所ずつに計上します。記録を期待値で上書きしたり、都合の悪い入力を除外したりしていません。

| 件数 | 記録と実装の相違 |
| ---: | --- |
| 6,508 | インデックスなしで倍率指定のあるSIB。386EXは基底を拡大する場合があります。RSは後の世代と同じくインデックスのない倍率を無視します。例外記録のうち種別が違った254件はすべてここに含まれます。 |
| 7,310 | 16ビットのSHLD・SHRDでシフト数17以上。[結果が未定義の範囲](https://www.felixcloutier.com/x86/shld)です。上のSIBと重なる場合はSIBに計上します。 |
| 2,205 | 16ビットスタックでのPOPADでESPの上位だけが異なります。RSは[保存されたSPの枠を読み飛ばす](https://www.felixcloutier.com/x86/popa:popad)動作を維持します。 |
| 976 ＋ 21 | 除算例外での中間フラグと、計算が終わった後で次の命令取得に失敗した場合の未定義フラグ。保存フレームの対応するビットも調べます。 |
| 11 | セグメント末尾で遠ポインタの後半またはBOUNDの上限が先頭に回り込む例。RSでは範囲外として例外を出します。 |
| 11 | 例外を伴うPUSHA・POPAで一部のメモリやレジスタが更新されたままの記録です。 |
| 9 | 8ビットのIDIVで商が収まらず、記録ではALが `80h` になり、RSでは `#DE`。関連する[386DXの正誤表](https://datasheets.chipdb.org/Intel/x86/386/specupdt/27287401.pdf#page=14)があり、RSは商が収まらない場合の例外を維持します。 |
| 6 | `IN` の読み取りが[386EXのREMAPCFG](https://kib.kiev.ua/x86docs/Intel/486/272485-002.pdf#page=58)の `22h` や `23h` にかかる例。[記録装置の設定](https://github.com/dbalsom/arduinoX86/blob/e3eff752853a343fb7e1e0b929e9ff5a1d21ddae/platformio/ArduinoX86/asm/cpu_setup_386ex.asm)と、試験の全ビット1の入力は異なります。予約ビットの読出値は模倣していません。 |
| 5 | 例外の保存フレームが割り込みベクトル表に重なる例。保存とベクトル読出しの順序で転送先が異なります。 |

### Intel 80386の設定

`--i386` は通常完了の未定義の算術フラグまで検査します。全1,758,700件のうち **1,758,694件** が一致し、差は上表のREMAPCFGにかかる6件だけでした。例外・ソフトウェア割り込み150,304件での差はありません。[実測と推定の詳細](i386.md)には、桁ごとに求めた除算例外のフラグ、負の乗数の扱い、例外直前までのスタック更新を記載しました。`Scripts/test-rs-isa --rosetta` はこの計算をAppleシリコンとx86_64の両方で確認します。

### 従来CPUの互換性

4本目の[比較](../../Scripts/test-core-vectors)ではRSに従来のCPUを見せ、通常の実行ループとタイミングを検査します。例外150,304件、専用の機器・割り込み制御が必要な19,712件、長いプレフィックス300件をこの比較から除いた **1,588,384件が両ビルドで一致** しました。実機記録との一致は1,572,608件です。上の1命令試験とは実行方式、入力範囲、フラグの扱いが異なります。

各記録の開始時には [試験器](../../Tests/CoreBench/Vectors/inspect.c) で CPU の停止状態も解除します。`NOP` や `LDS` などで同じ実行区間に計測用の末尾の `HLT` まで進むと、以前は次の記録も停止したままでした。この初期化で消えた 43,220 件は試験器の誤差です。実行中のゲストの `HLT` と割り込みの挙動は変更していません。

RSを含めず本流の試験を繰り返すときは、次の手順で[以前の集計](../core-vectors.tsv)と直接比較できます。例外や除外の理由を増やした941ファイル用の集計とは列を分けました。

```sh
Scripts/test-core-vectors --data out/cpu-vectors --download --report out/core-vectors.tsv
cmp Docs/core-vectors.tsv out/core-vectors.tsv
```

80286で113,743件、80386で305,268件、V30で17,349件、V20で260,880件の計697,240件を比較しました。最適化を外したビルドと有効にしたビルドの実行結果は同じでした。実機との相違は順に17・522・0・2件で、従来の表とバイト単位で一致しています。V20は命令の記録を比較するためのデータセットです。アプリにV20の機種設定を追加してはいません。

## 変換と並列実行

[連結先の命令列の照合](../../Tests/RS/translate.c)は、命令列の長さを0〜112バイト、読み出せる範囲を0〜144バイトに変えて調べます。読み出せる範囲の末尾を割り当ての末尾に合わせ、先頭の位置もずらします。1バイトずつ値を変える935,144件では、命令列の内側の変化を検出し、直後の変化を無視します。32バイトから2か所を選ぶ全496通りを1〜32バイトの各長さで調べる15,872件では、最初の相違が命令列の内側にあれば必ず検出します。範囲を越えた読み出しはAddressSanitizerで検出します。[実コアの試験](rs-cpu.md#連結先の命令列を照合する)ではページ境界と32ビット空間の末尾も扱います。

[ユーザーモードのメモリ転送試験](../../Tests/RS/translate.c)は、AL・AX・EAX、MOVUPS・MOVLPS・MOVHPS・MOVSS・MOVSDを扱います。各転送の読み書き、4種類のページ先頭、読み出しと書き込みの許可の全4通り、4,096通りのオフセットの組合せは1,048,576件です。アドレス空間の最後のページ、命令と書き込み先が重なる場合、上位のレーンを残す命令とゼロにする命令を含みます。読み出し専用から書き込み専用に切り替えたときに古い許可が残らず、直接参照先を失ったときとページの失効時に両方の許可が消えることも確認します。単体で実行するときは `Scripts/test-rs-translate --sanitize` を使います。

負荷を上げる例です。`--require-` で指定した機能が使えないホストでは、その試験が失敗します。アプリの起動要件は[Mac版の説明](README.md)を参照してください。

```sh
Scripts/test-rs-isa --rosetta
Scripts/test-rs-simd --rosetta 32768
Scripts/test-rs-pcmp --rosetta 32768
Scripts/test-rs-floating --qemu --rosetta --require-afp 65536
Scripts/test-rs-host --require-tso
Scripts/test-rs-host --no-tso --require-vm
Scripts/test-rs-ordering --require-tso 1000000
Scripts/test-rs-translate --sanitize --vm 1500000
Scripts/test-rs-regions --sanitize 3200000
Scripts/test-rs-apic
Scripts/test-rs-workers
Scripts/test-rs-boost
Scripts/test-rs-smp --workers --require-overlap --require-afp
Scripts/test-rs-hot --asan --samples 80000
Scripts/benchmark-core --rs --core pc9821 --core pc9801 --asan --stress 16000
```

- `--rosetta` は比較対象としてホスト用x86_64プログラムを実行します。`--qemu` は `qemu-system-i386` を使います。どちらも指定しない試験も可能です。Linux/98をソースから組み立てる場合には別途QEMUが必要です。
- [整数とフラグ](../../Tests/RS/isa.c)、[ワイド演算](../../Tests/RS/arithmetic.c)、[整数SIMD](../../Tests/RS/packed.c)、[浮動小数点](../../Tests/RS/floating.c)を個別に比較します。今回の計測では除算34,603,008件、整数SIMD 8,781,824件、SSEの演算と状態29,618,176件を通しました。比較・丸め・変換97,316,864件のうち、NaNと非正規化数を含むCMPORD・CMPUNORDでRosettaだけがDEフラグを追加したものが2,468件ありました。QEMUでの比較も含め、判定基準を[テストコード](../../Tests/RS/floating.c)に明記しています。`--strict` ではこの差も検出します。
- [内積と隣り合う要素の加減算](../../Tests/RS/floating-horizontal.inc)は、16通りのMXCSR条件で、全256通りの選択値を含む8,585,216組をRosetta上のx86命令と照合しました。同じ入力をAFPありとなしの両方に通し、生成コードの結果が確定した16,426,572件はすべて一致しました。残り743,860件では、AFPなしの経路が確定前に戻りました。複数のNaNを足す順序に起因する表現の違いは別に数え、今回の比較では0件でした。
- [SSE4.1のデータ操作](../../Tests/RS/media-vectors.inc)は3,538,944件、[即値による並べ替え](../../Tests/RS/shuffle-vectors.inc)は786,432件を比較しました。入力と出力が重なったり、書き込み先が暗黙の入力XMM0だったりする条件を含みます。[ページ末尾の転送](../../Tests/RS/media-pages.inc)は、1・2・4・8バイトを読み書きする場合と実際に次のページへまたがる場合を区別します。
- [SSE4.2の文字列比較](../../Tests/RS/pcmp.c)は制御バイト256種類、明示長と終端文字の両方、32,768組の入力を使用し、16,777,216組の位置・マスク・フラグを照合しました。Arm64のSIMD版、通常のC、要素ごとの独立した計算、Rosetta経由のx86命令で一致しました。ゲストの[通常の実行](../../Tests/RS/text.inc)と[ページフォルトからの再開](../../Tests/RS/text-fault.inc)も個別に確認します。
- [命令列](../../Tests/RS/translate.c)は約1,104万命令の候補から4,443,680通りの実行状態、[分岐を含む領域](../../Tests/RS/regions.c)は50,000グラフ、3,200,000状態、31,655,500ブロックを検証しました。参照先が同じ物理ページを指す、RETの復帰先が違う、時間切れが分岐の合流と重なる、という場合も含みます。
- 近いアドレスをまとめたページ確認を1,145,095回実行しました。58,953回は個別の確認へ移り、そのうち25,530回はページをまたいでいました。[ゲストの試験](../../Tests/RS/region.inc)では16,384回の処理後に2枚目のページを外します。最初の加算だけを終えた時点で2番目の命令の `#PF` が発生し、書き込み回数、CR2、復帰先とキャリーを使った3番目の加算が正しいか検査します。
- 同じ[Arm64の変換試験](../../Tests/RS/translate.c)で、一括保存・復帰と `LEAVE` 18,432件、遠距離呼び出しと復帰12,288件、`INT` と `IRET` 65,792件を検査します。最後の試験は256個のベクタすべてを使い、直前の演算で生じるオーバーフローと、変更せず引き継ぐキャリーの両方を確認します。
- 制御レジスタの読み書き36,864件、ページ無効化の実効アドレス12,288件を追加で確認します。後者は全256通りのSIB（倍率、インデックス、基底の指定）を含み、メモリを一切与えずに実行します。
- AddressSanitizerとUndefinedBehaviorSanitizerでC側のメモリと演算を検証します。生成したArm命令自体にはClangの計測コードが入りません。実行前後のレジスタとメモリ、書き込み範囲の前後、途中で打ち切った位置を対照実装と比較します。
- 独立したスレッド試験はThreadSanitizer付きで100,000回、499,995個の仕事が各1回処理されることを確認しました。SMPの実機能は[31種類の処理](../../Scripts/test-rs-smp)で逐次実行も含めて照合し、Mac側の計算時間の重なりも測ります。実際に並行した回数はMacの負荷で変わります。
- `test-rs-hot` は14種類それぞれに80,000入力を与え、自動とインタープリタのそれぞれで1,120,000件のCPUとRAMの記録を従来コアと照合しました。`benchmark-core` の負荷試験と異なり、各経路の実行回数も確認します。

### 命令表を呼ぶ回数

[Scripts/test-rs-helpers](../../Scripts/test-rs-helpers) は一時フォルダに通常のRSと計測用のRSを別々に作ります。通常のアプリにはカウンターを入れません。各ディスク・CPU数でインタープリタと自動を両方動かし、計4回のフレームごとの記録を照合します。終了時に[下位2 MiBのメモリ全体と拡張メモリのCRC32](../../Tests/CoreBench/inspect.c)も比べます。ディスクの内容、追加CPUの起動数、ゲスト自身の成功判定も調べます。結果に差が出た場合は集計前に停止します。

```sh
# CPU Labを自動生成して1・2・4・8 CPUで試す
Scripts/test-rs-helpers

# 作成済みのディスクを指定して特定の条件を試す
Scripts/test-rs-helpers --disk-dir out/RS-tests --guest Linux98 --cpus 8

# 6種類 × 4構成。出力先は新しいファイルを指定
Scripts/test-rs-helpers --disk-dir out/RS-tests --table out/helpers.tsv
```

CPU Labは毎回組み立てます。全条件の再現には[OSの作成手順](smp.md)に従い、`Linux98.hdm`、`Linux98-PCM.hdm`、`Linux98-Limiter.hdm`、`Linux98-Median.hdm`、`xv6.hdm` を指定フォルダに用意します。xv6は `--compute 8` 付き、SYSENTERへの置き換えなしです。計測開始時に各ディスクのSHA-256を表示します。[結果の読み方](core.md#従来の命令表を呼ぶ頻度)も参照してください。

## 機種別のOSとディスク

[FreeDOS(98)とELKSの入手元・版](../ja/performance.md#osを起動して比較する)を参照してください。`csdpmi7b.zip` は[FreeDOSアーカイブ](https://www.ibiblio.org/pub/micro/pc-stuff/freedos/files/util/system/cwsdpmi/)のものです。`$media` をこれらのファイルを置いたディレクトリに設定します。

```sh
Scripts/test-rs-dos --freedos "$media/fd98_2hd.img" --cwsdpmi "$media/csdpmi7b.zip" --modern
Scripts/benchmark-core --rs --asan --freedos "$media/fd98_2hd.img" \
  --freedos-hdi "$media/fd98_hd_250m.hdi" --elks "$media/fd1232-pc98.img"
Scripts/test-rs-smp --freedos "$media/fd98_2hd.img" --elks "$media/fd1232-pc98.img"
Scripts/test-rs-freebsd --fetch --cache out/RS-tests/freebsd \
  --cpus 1 --cpus 2 --cpus 4 --cpus 8 --mode auto --mode portable --mode hvf --mode tso
```

FDXMS286、HimemX、EMM386をそれぞれ1,800フレーム、XMSとDPMIプログラムの実行からDOSへの復帰まで確認しました。ディスクはコピーに対して実行します。HDIはIDEとSCSIの両方で、ゲストによる書き込みが生じ、結果のディスクも一致することを確認します。FreeBSDはハードディスクを接続せず、7回のFD交換後にインストーラに到達することを確認しました。

[Linux/98・xv6の作成と試験方法](smp.md)には、起動したCPU数と、ユーザープログラムまで実行したCPUの違いを記載しています。古いDOSゲームの比較には[表示ページと割り込みの追跡方法](timing.md)を使えます。ゲームディスクや市販ソフトのデータは同梱していません。

時間を再計測するときは[比較の手順](compare.md)も参照してください。

## Mac版とライブラリ

```sh
swift test -c release --scratch-path .build/rs-swift
NP2A_RS=0 swift test -c release --scratch-path .build/rs-legacy
Scripts/build-mac --test
products=.build/NP2A-RS-mac/Build/Products/Release
Scripts/check-licenses "$products"
Scripts/check-core-isolation "$products"
Scripts/check-upstream-sources
Scripts/gen-core-api --check
Scripts/patch-upstream --check
Scripts/port-contract --check
Scripts/check-menu-map
Scripts/check-settings-map
Scripts/test-rs-app --app out/NP2A-RS.app --cpus 8
```

`Scripts/check-licenses` に対象ディレクトリを渡すと、古いビルドの成果物と区別して現在の2つのコアを検査できます。`--test` は一時設定で起動します。`test-rs-app` は完成したローカル署名済みのアプリでCPU Labの文字、各CPUの計算結果と報告値を確認します。自分で作ったLinux/98とxv6のディスクを追加できます。

```sh
Scripts/test-rs-app --app out/NP2A-RS.app --cpus 8 --mode auto \
  --linux98 out/RS-tests/Linux98.hdm --xv6 out/RS-tests/xv6.hdm
```

`--cpus` に1・2・4・8、`--mode` に `auto`、`portable`、`tso`、`hvf`、`turbo` を指定できます。タイミング目標が変わるブーストは、通常実行と同じフレームでの照合からは外します。

[アプリの画面試験](timing.md#署名済みのmacアプリと照合する)では、一時設定で自作の2HDか手持ちのHDIを起動し、画面をコアの記録と照合します。条件間で最後のMetalの出力も比較できます。

### 音源と保存状態

`Scripts/benchmark-sound --rs --rate 96000` は同じ音源を組み込んだ一時ビルドで、CPUの違いによる出力の差を検出します。PC-9821・80286・V30それぞれでymfm-fixとfmgenの8場面を再生します。PCMの照合と、片方のビルドで保存した状態からもう片方で続行する試験を含みます。`--rate` には44100と48000も指定できます。引数なしの `Scripts/benchmark-sound` は従来どおり音源の最適化を検証します。

本流のツリーに一部を取り込めることは[移植試験](port.md)で別に検証します。
