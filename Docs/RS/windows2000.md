# PC-9800版 Windows 2000 とRSのCPU数

[操作](README.md) · [複数CPU](smp.md) · [x87](x87.md) · [性能比較](compare.md)

Windows 2000 Professional 日本語版のPC-9800用CD（1999年12月版）で調べました。必要なのはPC-9800用の起動ディスクとCDです。PC/AT互換機用のHALや起動ディスクとは区別してください。Windows、アップグレード対象の製品、プロダクトキーは同梱しません。

## CPU数はセットアップの前に選ぶ

Windows 2000のセットアップは機種と割り込みコントローラ、プロセッサ構成を検出し、HAL（ハードウェア抽象化層）とカーネルを選びます。RSで2 CPUを使う場合は最初の起動前に **2** を選びます。インストール後に設定の数値を変えても、インストール済みのHALが自動で切り替わるとは限りません。[Microsoft KB 234558のアーカイブ](https://www.betaarchive.com/wiki/index.php/Microsoft_KB_Archive/234558)にはCPU増設時の注意があります。検証は空のディスクで行い、既存の環境へのHALの手動コピーは行っていません。

### エディションとCPU数

[1998年の製品発表](https://pc.watch.impress.co.jp/docs/article/981028/ms.htm)にはServerが2 CPUとありますが、発売前に増えました。[Microsoftの1999年8月の最終発表](https://news.microsoft.com/source/1999/08/17/microsoft-announces-final-packaging-for-windows-2000/)と[日本語版の製品比較](https://atmarkit.itmedia.co.jp/fwin2k/special/whatiswin2k/introduction.html)では、Professionalは最大 **2**、Serverは **4**、Advanced Serverは **8** です。

これはWindows 2000製品全体の仕様です。PC-9800版の媒体の有無、手元のライセンス条件、機種固有のHALが起動できるCPU数は個別に確認します。[実際のPC-9821Rv20/N20](https://support.nec-lavie.jp/support/product/data/spec/cpu/96100048-1.html)は最大2 CPUです。検証ではRSの設定値、タスクマネージャで見える数、実際に計算したCPUの数を区別します。

### 同じCDでも起動時とインストール先でHALが変わる

CDの `NEC98/TXTSETUP.SIF` の `[Hal.Load]` と `[Hal]` にある対応です。F5で選べる順に並べました。通常は自動検出で進めます。

| コンピュータの種類 | セットアップ中 | インストール先の `hal.dll` | カーネル |
| --- | --- | --- | --- |
| PC-9800 MPS マルチプロセッサ | HAL98APC.DLL | HAL98MP.DLL | NTKRNLMP.EXE |
| PC-9800 MPS ユニプロセッサ | HAL98APC.DLL | HAL98APC.DLL | NTOSKRNL.EXE |
| PC-9800 システムクロック 10MHz (2nd タイマ対応) | HAL98UP.DLL | HAL98TMR.DLL | NTOSKRNL.EXE |
| PC-9800 システムクロック 10MHz | HAL98UP.DLL | HAL98UP.DLL | NTOSKRNL.EXE |

「10MHz」はCD内の機種名です。RSの倍率やPC-98の基準クロックを10 MHzに設定する指示ではありません。MPSはIntelのマルチプロセッサ仕様です。MPSを使う場合も青い画面のセットアップは1 CPUで走ります。この間に見えるCPU数や画面だけでは、インストール先を判別できません。

## 準備

1. PC-9821モード、互換機種PC-9801VX、内蔵のエミュレータBIOS、`RS (IA-32)` を選びます。外部の実機BIOSにはRSのMPテーブルを書き込みません。試験は基準2.4576 MHz、倍率16（39.3216 MHz）、拡張メモリ64 MiBで行いました。
2. 設定の「常に16ビットのI/Oポートアドレスを使用」を有効にします。IDEのプライマリにハードディスクとCD-ROMを1つずつ接続します。残りの2台、PCIと外付けグラフィックボードは無効にしました。
3. 新規ディスクイメージで「起動セクタを空にする」を選びます。試験ではHDIを2,000 MBで作成しました。既定の起動コードが残ったディスクでは、セットアップがファイルをコピーできても、その後のハードディスク起動に失敗しました。[NP21/WのFAQ](https://simk98.github.io/np21w/faq.html)にも同じ注意があります。
4. CDを接続し、`BOOTDISK/NEC98` 内の `CDBOOT1.IMG` から `CDBOOT4.IMG` を順にFDD1で使います。必要に応じてコピーの拡張子を `.hdm` にします。各1,474,560バイトです。手動で機種を指定する実験では、1枚目で画面下にF6の案内が出た時に **F5** を押します。[Microsoft KB 216251のアーカイブ](https://www.betaarchive.com/wiki/index.php/Microsoft_KB_Archive/216251)も参照してください。
5. 使用許諾と、アップグレード版で求められる旧製品の確認を画面に従って進めます。今回の組み合わせでWindows 98 SEのCDは確認を通過しました。手元のWindows 95のCDは通りませんでした。全ての版の可否を示す結果ではありません。
6. 新規ディスクだけが接続されていることを確認します。未初期化ディスクの案内でIキーを押して初期化し、指示に従って1枚目に戻して再起動します。再度セットアップを進め、未使用領域にパーティションを作成してNTFSでフォーマットします。CDを戻す指示に従い、ハードディスクからの再起動前にFDを取り出します。

今回の試験でも、I/Oポートの既定値ではGUIセットアップのデバイス検出中に再起動が繰り返されました。[NP21/Wの更新履歴（rev.37）](https://simk98.github.io/np21w/version.html)を手がかりに、2 CPUで自動選択されたMPS環境のGUI起動前に `SYSIOMSK=ff00` を設定すると、デバイス検出を通過しました。再起動した環境とはHALも異なるため、この2例だけで原因は断定できません。既存のPC-98ソフトにはI/Oポートの別のアドレスでも同じ機器が見えることを使うものがあるため、全体の既定値は変更していません。

## 検出の切り分け

- 最初はRSを2 CPUにしても、1 CPUと同じHAL98TMR.DLLが入りました。F5でMPSを指定すると、`Setup is starting Windows 2000` で割り込みを無効にしたままHLTに入り、追加CPUは起動しませんでした。
- WindowsのローダーとMPS用HALはどちらもローカルAPICのバージョン（物理アドレス `FEE00030h`）を1バイトで読みます。RSは従来、4バイトのアクセスだけをAPICに渡していました。MPテーブル自体は読み取れていました。
- [0102](../../Patches/NP2kai/0102-rs-apic-read.patch)で、1個のレジスタ内に収まる8・16ビットの読み出しを追加しました。タイマーのように値が変わるレジスタも1回の読み出しで処理します。部分書き込みは追加していません。標準の1 CPU、実機BIOS、PC-9801では適用されない経路です。[Linux KVMのローカルAPICの実装](https://github.com/torvalds/linux/blob/master/arch/x86/kvm/lapic.c)もレジスタ内の読み出し幅を区別しています。
- 1 CPUの標準構成でF5からMPSマルチを強制すると、APICとMPテーブルが見つからず同じ位置で停止しました。[0103](../../Patches/NP2kai/0103-rs-single-apic.patch)で、1 CPUのまま **1 CPUでもAPICを有効にする** を選べるようにしました。CPU数の設定と同様、リセットで反映します。既定値はオフです。
- `Scripts/test-rs-smp` はWindowsなしで実行できます。全CPUから個別にAPIC IDとバージョンを読み、ブートCPUではI/O APICも検査します。

## CDだけを使った再試験

XcodeとPython 3、7-Zip（`7zz` または `7z`）を使います。`ISO` は手元のファイルに置き換えてください。

```sh
ISO="/path/to/Windows 2000 Professional PC-9800.iso"
Scripts/test-rs-win2000 --iso "$ISO" --previous
Scripts/test-rs-win2000 --iso "$ISO" --matrix --previous
Scripts/test-rs-win2000 --iso "$ISO" --cpus 1 --apic --previous \
  --hal auto --hal mps-mp --hal mps-up --hal timer --hal 10mhz
Scripts/test-rs-win2000 --iso "$ISO" --cpus 2 \
  --hal mps-mp --hal mps-up --hal timer --hal 10mhz
```

[試験スクリプト](../../Scripts/test-rs-win2000)は毎回一時ディレクトリに空のHDIを作り、4枚のFDをCDから読み出します。先に進む前に画面を照合し、使用許諾画面で入力を終えます。キーも旧製品も不要です。自動選択は既定で1・2 CPU、F5のMPSは2 CPUです。`--apic` は1 CPUのときにもMPテーブルとAPICを追加します。`--previous` は現在のマシン構成を維持してRSのCPUソースだけを `161632b` に戻すため、そのコミットを含むGit履歴が必要です。旧CPUにも同じAPICと時刻カウンターの修正を使います。

`--matrix` は次の15通りをまとめて試します。標準の1 CPUでは自動とF5のクロック2種、APIC付きの1 CPUと2 CPUではそれぞれ自動とF5の4種、4・8 CPUは自動の検出だけです。`--previous` を併用すると各条件を3通りのCPU実装で1回ずつ起動するので、計45回になります。インストールや使用許諾の同意は行いません。

試験した15通りすべてで、RSのJIT、インタープリタ、旧RSのJITの結果が一致しました。1巡あたり45回、621,018フレーム、399画面の照合です。Arm64のx87例外フラグ処理を更新した後にも全条件を再試験し、2巡の集計結果は一致しました。同一の構成で、フレームごとの時刻と音声、ブートCPUのレジスタとx87・XMMの状態、最後のRAM（I/O領域を除く先頭64 MiB）を比較しました。I/Oポートの設定はすべて既定値です。

| CPU数と割り込み方式 | 自動 | F5 → MPS マルチ | F5 → MPS ユニ | F5 → 2nd タイマ | F5 → 10MHz |
| --- | --- | --- | --- | --- | --- |
| 1、標準 | `49a04879` | — | — | `b7744062` | `1f23612e` |
| 1、APICあり | `1b7f1e7c` | `80a1de8e` | `e4edcd24` | `82182714` | `3f8f5876` |
| 2、APICあり | `40eba40f` | `2414dae4` | `3d003ae2` | `11d1bddf` | `ac46c2bd` |
| 4、APICあり | `8825c4b6` | — | — | — | — |
| 8、APICあり | `193e8819` | — | — | — | — |

各セルは最終RAMのCRC32です。横や縦の値の一致は求めません。標準の1 CPUでMPSを強制した場合の停止は上記の切り分けで個別に確認しました。

| 指定 | フレーム | 照合画面数 | APICの送信レジスタへの書き込み回数 |
| --- | ---: | ---: | ---: |
| 自動 | 13,235 | 6 | 標準1 CPUで0、APIC付き1 CPUで3,123、2・4・8 CPUで3,122 |
| MPS マルチプロセッサ | 14,197 | 12 | 3,134 |
| MPS ユニプロセッサ | 14,130 | 11 | 1 CPUで3,138、2 CPUで3,136 |
| 2nd タイマ対応 | 14,063 | 10 | 0 |
| 10MHz | 13,996 | 9 | 0 |

どの組み合わせでも、この段階では追加CPUの起動は0回です。インストール先のファイルと、インストール後に起動したCPU数は次の手順で確認します。

[Microsoftの製品説明](https://news.microsoft.com/source/1999/08/17/microsoft-announces-final-packaging-for-windows-2000/)とCDの使用許諾に従い、インストールしたProfessionalは最大2 CPUで使います。4・8 CPUの結果は、1個のCPUで起動するセットアップの検出試験だけです。実際に4・8 CPUを使う試験は[Linux/98とxv6](smp.md)で行えます。

## インストール先の確認

自動選択後の仮想ディスクを停止中に複製し、NTFS上の `WINNT/System32/hal.dll` と `ntoskrnl.exe` をCD内の対応ファイルと全バイト照合しました。`.EX_` は展開した内容を使います。

| 条件 | `hal.dll` | `ntoskrnl.exe` |
| --- | --- | --- |
| 1 CPU | HAL98TMR.DLL（110,144バイト） | NTOSKRNL.EX_（展開後1,640,976バイト） |
| 2 CPU、0102適用前 | HAL98TMR.DLL | NTOSKRNL.EX_ |
| 2 CPU、0102適用後 | HAL98MP.DLL（107,872バイト） | NTKRNLMP.EX_（展開後1,611,712バイト） |

同じ版で確かめるには、停止済みのテスト用HDIと元のCDを用意します。次の[照合ツール](../../Tests/RS/Win2000/hal.py)は先頭パーティションがNTFSで、`WINNT`にインストールした場合に使えます。一時領域にパーティションの容量と同じだけの空きが必要です。`--expect` は省略可能です。更新を適用してファイルの内容が変わった環境は識別できません。

```sh
python3 Tests/RS/Win2000/hal.py --iso "$ISO" --hdi /path/to/test.hdi --expect mps-mp
```

起動セクタの `EB 52 00`を認識しない[7-ZipのNTFS判定](https://github.com/ip7z/7zip/blob/main/CPP/7zip/Archive/NtfsHandler.cpp#L105-L111)には、検査用に切り出したボリュームの先頭ジャンプ直後の1バイトを `90` にした一時入力を使いました。起動するディスク、OSファイル、CDはこの操作の対象外です。

2 CPUで自動選択したディスクからWindowsを起動すると、追加CPUへの起動は1回、起動済みマスクは `0x03`（CPU 0と1）でした。セットアップ中の送信レジスタへの書き込み回数には自分自身への割り込みも含まれます。追加CPUの起動回数とは別に数えます。

## Windows上でCPUと浮動小数点を確認する

[Win32の試験プログラム](compare.md#windows-ntで比較するには)でWindows自身が認識したCPU数を調べられます。ビルドにはXcode、Python 3と `lld-link` または互換のリンカーが必要です。起動用のFDとは別のデータディスクを作ります。

```sh
Scripts/benchmark-rs-win32 --output /path/to/new-directory
```

Windowsの起動後に `RSWIN32.HDM` をFDD1に入れ、コマンドプロンプトで `RSX87.EXE` を実行します。最初の行にCPU数とプロセスの実行を許されたCPUのビットマスクが表示されます。2 CPUでどちらも使えるときは `processors=2 active_mask=3 process_mask=3` です。

1. 精度3通りと丸め4方向の12組を検査します。期待値は整数から求め、試験対象のFPUでは計算しません。
2. 2スレッドを使い、一方は64ビット仮数の最近接丸め、もう一方は24ビット仮数の上向き丸めで計算します。2 CPUを使える場合は各スレッドを別々のCPUに割り当てます。1 CPUでのスレッド切り替えも試せます。
3. 単一スレッドの処理時間を計ります。レジスタ内で計算を続ける場合と毎回倍精度のメモリを経由する場合で、結果の末尾が1ビット異なることを検査します。最後に `OK 52539821` が表示されれば成功です。

### 使えるCPUを1つずつ調べる

同じFDからRS専用の [`RSSMP.EXE`](../../Tests/RS/Work/win32-smp.c) を実行します。Windowsで許可された各CPUにスレッドを1つずつ固定し、共通のイベントで待ち合わせてから演算を始めます。各スレッドは次の検査を行います。

- `CPUID` のリーフ1で実行中のAPIC IDを取得します。精度・丸めを切り替えるたびに同じIDであることを確認し、スレッド間での重複も検出します。
- 12通りすべてで、積和をレジスタに保つ場合と毎回メモリに書き戻す場合の結果、制御語、例外とスタック位置を検査します。CPUごとに異なる順で開始します。
- 全スレッドが成功すると `Distinct RS CPUs tested` と、実際に通ったAPIC IDをビットにした `OK APIC mask` を表示します。先頭から順にすべて使えたとき、1・2・4・8 CPUならそれぞれ16進数で `01`・`03`・`0F`・`FF` です。プロセスの実行先を制限したときはWindowsのCPU数より少なくなることがあります。

ここで数えているのはゲストCPUです。2個見えたという結果から、Macの物理コアを2個使って同時に演算したとは判断できません。

## ゲスト内の計算だけをMacで計時する

[計測用スクリプト](../../Scripts/benchmark-rs-win2000)には、停止済みの検証専用HDIを使ってください。ネットワークを使わず、起動するとユーザーの操作なしでExplorerのデスクトップに入り、前面にダイアログが出ない環境が対象です。常用環境のパスワードやログオン方法を変更する必要はありません。

```sh
HDI="/path/to/shut-down-test.hdi"
Scripts/benchmark-rs-win2000 --hdi "$HDI" --cpus 2 --balanced
Scripts/benchmark-rs-win2000 --hdi "$HDI" --cpus 1 --apic --balanced
```

- 起動ごとにHDIを非公開の一時フォルダへ複製します。入力はゲストのキーボードだけに送り、Ctrl＋Esc、Rで「ファイル名を指定して実行」を開き、読み取り専用のFDD1から `A:\RSSMP.EXE` と `A:\RSX87.EXE` を実行します。日本語のPC-98キーボードとWindows 2000の標準のスタートメニューを前提とします。起動待ちは `--boot-frames` で調整できます。
- 既定では1回起動し、すべてのCPUで `RSSMP` が成功した後に `RSX87` を3回実行します。`--balanced` では新RS、旧RS、旧RS、新RSの順で4回起動します。旧RSはCDのみの検査と同じ `161632b` のCPUを使います。`--portable` で両方をインタープリタにできます。
- 計測専用の一時ビルドで、[RSSMP](../../Tests/RS/Work/win32-smp.c)と[RSX87](../../Tests/RS/Work/win32-x87.c)が実行する `CPUID` の入力の一部を[ホスト側](../../Tests/RS/Win32/inspect.c)で検出します。葉0の戻り値と仮想クロックの消費は変えません。この仕組みはアプリにも通常の `RSWIN32.HDM` にも入っていません。
- WindowsのCPU数、アクティブなCPUとプロセスのマスクを調べます。各スレッドのマーカーを通った仮想CPU番号をMac側でも取得して、ゲスト内で読んだAPIC IDと照合します。その対応を使って、`RSX87` の2スレッドの実行先も確認します。各値の不一致や検算の失敗があれば、計測を打ち切ります。
- `host_ns` は512組 × 16回の計算と検算を挟む2個のマーカー間を、Macの `CLOCK_MONOTONIC_RAW` で計ったナノ秒です。区間内のOSの割り込みやスケジューリングを含みます。起動、ディスク読み込みによるプログラムの起動待ち、先行する2スレッドの検査、コンソールへの表示は区間外です。`clocks32` は同じ区間の仮想クロック差の下位32ビットです。Windowsの `GetTickCount` で計るゲスト時間とも区別します。
