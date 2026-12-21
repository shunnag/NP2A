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

試験した15通りすべてで、RSのJIT、インタープリタ、旧RSのJITの結果が一致しました。1巡あたり45回、621,018フレーム、399画面の照合です。Arm64のx87例外フラグ処理を更新した後と、同じレジスタの中間結果を保持する変更の後に全条件を再試験しました。3巡（計135回）の集計結果は一致しました。同一の構成で、フレームごとの時刻と音声、ブートCPUのレジスタとx87・XMMの状態、最後のRAM（I/O領域を除く先頭64 MiB）を比較しました。I/Oポートの設定はすべて既定値です。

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

同じ版で確かめるには、停止済みのテスト用HDIと元のCDを用意します。次の[照合ツール](../../Tests/RS/Win2000/hal.py)は先頭パーティションがNTFSで、`WINNT`にインストールした場合に使えます。一時領域にパーティションの容量と同じだけの空きが必要です。`--expect` は省略可能です。`--iso` は初期版の照合用です。更新後は[対応するパッケージ](#service-pack-4と更新プログラム-ロールアップ-1)と照合してください。

```sh
python3 Tests/RS/Win2000/hal.py --iso "$ISO" --hdi /path/to/test.hdi --expect mps-mp
```

起動セクタの `EB 52 00`を認識しない[7-ZipのNTFS判定](https://github.com/ip7z/7zip/blob/main/CPP/7zip/Archive/NtfsHandler.cpp#L105-L111)には、検査用に切り出したボリュームの先頭ジャンプ直後の1バイトを `90` にした一時入力を使いました。起動するディスク、OSファイル、CDはこの操作の対象外です。

2 CPUで自動選択したディスクからWindowsを起動すると、追加CPUへの起動は1回、起動済みマスクは `0x03`（CPU 0と1）でした。セットアップ中の送信レジスタへの書き込み回数には自分自身への割り込みも含まれます。追加CPUの起動回数とは別に数えます。

## Service Pack 4と更新プログラム ロールアップ 1

日本語のPC-9800版Professionalで、初期版からService Pack 4（SP4）、[SP4用の更新プログラム ロールアップ 1](https://learn.microsoft.com/ja-jp/security-updates/securityadvisories/2005/891861)（KB891861、[2005年9月のv2](https://internet.watch.impress.co.jp/cda/news/2005/09/14/9132.html)のNEC98版）の順に適用します。アプリとリポジトリには更新ファイルを含めていません。

### 更新後の2 CPUとカーネル

初期版の自動セットアップで入ったマルチプロセッサ環境を複製し、SP4、次にKB891861 v2を適用しました。各段階で再起動し、ゲスト内の検査とシャットダウン後のファイル照合を行いました。ファイル名はシステムディレクトリでの名前に対応する配布ファイルを示します。

| インストール状態 | HAL98MP.DLL | NTKRNLMP.EXE | WindowsのCPU数 |
| --- | --- | --- | ---: |
| 初期版 | 5.0.2168.1（107,872バイト） | 5.0.2195.1（1,611,712バイト） | 2 |
| SP4 | 5.0.2195.6655（107,904バイト） | 5.0.2195.6717（1,694,976バイト） | 2 |
| SP4＋KB891861 v2 | 5.0.2195.6655（107,904バイト） | 5.0.2195.7045（1,714,240バイト） | 2 |

KB891861 v2の適用後もWindowsは `5.0 build 2195 Service Pack 4` と表示します。「アプリケーションの追加と削除」のロールアップを選ぶと、サポート情報に `kbid=891861`、バージョン `20050809.32623` が表示されました。これは実行した配布ファイル内の `update.inf` の `BUILDTIMESTAMP` と一致します。SP4だけのディスクを誤って `--rollup` 付きで検査すると、HALは一致し、カーネルの不一致で停止しました。

| 更新の一覧 | 更新後に実行した3つの試験 |
| --- | --- |
| [![SP4と更新プログラム ロールアップ1が両方表示された画面](../images/rs-win2000-updates.png)](../images/rs-win2000-updates.png) | [![CPU 0と1のAPIC ID、x87の12モード、各スレッド8回の復帰を検算した画面](../images/rs-win2000-context.png)](../images/rs-win2000-context.png) |

<sub>Microsoft Windows 2000 Professional · Used with permission from Microsoft.</sub>

SP4でもロールアップ適用後でも、両CPUのAPIC IDは0と1、`OK APIC mask` は `00000003` でした。各CPUで12モードの検算、別々のCPUで異なる制御語を使う2スレッド、同じCPUに固定した2スレッドのx87・XMM・MXCSRの復元に合格しました。追加で `--groups 8 --rounds 1` の整数・メモリ・分岐を実行し、それぞれ `797D0DC9`、`E9020563`、`27DC0A89` が一致しました。これらは特定の計算と切り替えの検証で、OSの全機能やすべてのドライバの動作は確認していません。

### 使ったファイルの確認

手元のファイルをMicrosoftの配信データと照合し、全バイトの一致を確認しました。SHA-256は同じファイルかを調べるための値です。ファイルの入手元や現在の署名の信頼性は別途確認してください。

| 日本語版 | バイト数 | SHA-256 |
| --- | ---: | --- |
| SP4（`NEC98` を含むネットワークインストール用） | 136,766,896 | `ca03755cd266b885cfc964f7de5370a65c2726f3ff6165b3b11b25fd1f44b3b1` |
| KB891861 v2（`nec98-jpn`） | 32,394,744 | `09cea1fa3d33932eecfb50d3a4ae3fa19d1031d810fa881df87814bc7308ad8a` |

### 再試験するには

停止済みの検証用HDIを複製します。新しい作業フォルダで、お手持ちの更新ファイルをデータCDにします。以下は `xorriso` を使う例です。

```sh
SP4="/path/to/w2ksp4_ja.exe"
KB="/path/to/windows2000-kb891861-v2-nec98-jpn.exe"
shasum -a 256 "$SP4" "$KB"
xorriso -as mkisofs -quiet -V RS2KFIX -J -o fixes.iso -graft-points \
  "SP4.EXE=$SP4" "KB891861.EXE=$KB"
```

Windows 2000は[サポートが終了](https://www.support.nec.co.jp/View.aspx?id=3010100061)しています。検証機はネットワークから切り離し、作成したCDを接続します。CDがDドライブの例です。

1. `D:\SP4.EXE` を実行します。追加使用許諾を確認し、セットアップの案内に従って再起動します。
2. CPUとx87の検査を実行し、Windowsをシャットダウンします。このディスクを `sp4.hdi` として保管します。
3. その複製で `D:\KB891861.EXE` を実行します。追加使用許諾を確認し、再起動後にもう一度検査します。シャットダウンしたディスクを `rollup.hdi` とします。
4. 次のコマンドで、更新プログラムから展開したファイルと、それぞれのディスクに実際に入ったファイルを照合します。

```sh
python3 Tests/RS/Win2000/hal.py --hdi sp4.hdi --sp4 "$SP4" --expect mps-mp
python3 Tests/RS/Win2000/hal.py --hdi rollup.hdi --sp4 "$SP4" --rollup "$KB" --expect mps-mp
```

HALとカーネルはファイル名やバージョン番号だけで判定せず、内容が同じ組を特定します。KB891861 v2にはPC-9800用カーネルの更新があり、HALはSP4のファイルを参照します。Windowsが返すサービスパック番号だけでは両者を区別できません。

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

同じFDからRS専用の [`RSSMP.EXE`](../../Tests/RS/Work/win32-smp.c) を実行します。[GetVersionExA](https://learn.microsoft.com/en-us/windows/win32/api/sysinfoapi/nf-sysinfoapi-getversionexa) でWindowsのバージョン、ビルドとサービスパック番号を表示します。Windowsで許可された各CPUにスレッドを1つずつ固定し、共通のイベントで待ち合わせてから演算を始めます。各スレッドは次の検査を行います。

- `CPUID` のリーフ1で実行中のAPIC IDを取得します。精度・丸めを切り替えるたびに同じIDであることを確認し、スレッド間での重複も検出します。
- 12通りすべてで、積和をレジスタに保つ場合と毎回メモリに書き戻す場合の結果、制御語、例外とスタック位置を検査します。CPUごとに異なる順で開始します。
- 全スレッドが成功すると `Distinct RS CPUs tested` と、実際に通ったAPIC IDをビットにした `OK APIC mask` を表示します。先頭から順にすべて使えたとき、1・2・4・8 CPUならそれぞれ16進数で `01`・`03`・`0F`・`FF` です。プロセスの実行先を制限したときはWindowsのCPU数より少なくなることがあります。

ここで数えているのはゲストCPUです。2個見えたという結果から、Macの物理コアを2個使って同時に演算したとは判断できません。

### 同じCPU上で2つのスレッドを切り替える

[RSCTX.EXE](../../Tests/RS/Work/win32-ctx.c) は、対象のCPUを1つずつ選び、[2本のスレッドの実行先](https://learn.microsoft.com/en-us/windows/desktop/api/winbase/nf-winbase-setthreadaffinitymask)を同じCPUに固定します。2本には異なる精度、丸め方向、スタックの深さ、倍精度に収まらない80ビット値を用意します。[WindowsがSSEの利用を認める場合](https://learn.microsoft.com/en-us/windows/win32/api/processthreadsapi/nf-processthreadsapi-isprocessorfeaturepresent)はMXCSR、XMM0・7も検査します。

[検査区間](../../Tests/RS/Work/win32-ctx.S)はWindowsのAPIを呼ばず、共有変数を交互に進めます。片方のスレッドが進むには、もう片方をWindowsが[スケジュール](https://learn.microsoft.com/en-us/windows/win32/procthread/scheduling-priorities)する必要があります。初回と、相手に実行を譲って戻った後の8回で、値が変わっていないことを調べます。相手を待つ時間を含むため速度の指標には使いません。

- 成功時の `OK CPU mask` は、`process_mask` を16進数にした値です。2 CPUすべてで成功すれば `00000003` になります。
- `FAIL 0001ccba` の `cc` は対象のWindows CPU番号、`a` と `b` は各スレッドの結果です。0は成功、1は待機切れ、2はx87制御語または状態語、3は80ビット値、4はMXCSR、5はXMM、6は相手が検査を中断、7・8はスレッド準備の失敗です。
- 検査自体の確認では、試験プログラムにだけスタック位置の変更、80ビット値の最下位ビットの反転、MXCSRの変更、XMM7の消去を個別に加えました。Mac上のCrossOverで順に2、3、4、5のエラーを検出しました。

## ゲスト内の計算だけをMacで計時する

[計測用スクリプト](../../Scripts/benchmark-rs-win2000)には、停止済みの検証専用HDIを使ってください。ネットワークを使わず、起動するとユーザーの操作なしでExplorerのデスクトップに入り、前面にダイアログが出ない環境が対象です。常用環境のパスワードやログオン方法を変更する必要はありません。

```sh
HDI="/path/to/shut-down-test.hdi"
Scripts/benchmark-rs-win2000 --hdi "$HDI" --cpus 2 --balanced
Scripts/benchmark-rs-win2000 --hdi "$HDI" --cpus 1 --apic --balanced
```

- 起動ごとにHDIを非公開の一時フォルダへ複製します。入力はゲストのキーボードだけに送り、Ctrl＋Esc、Rで「ファイル名を指定して実行」を開き、読み取り専用のFDD1から `A:\RSSMP.EXE`、`A:\RSX87.EXE`、`A:\RSCTX.EXE` を実行します。日本語のPC-98キーボードとWindows 2000の標準のスタートメニューを前提とします。起動待ちは `--boot-frames` で調整できます。Windows 2000のビルド番号が2195であることを確認します。`--expect-sp 0` で初期版、`--expect-sp 4` でSP4を要求できます。
- 既定では1回起動し、`RSSMP` と `RSX87` の組を3回実行します。その後に `RSCTX` の検査を1回だけ実行し、両方のスレッドの仮想CPU番号と `RSSMP` のAPIC IDを照合します。`--balanced` では新RS、旧RS、旧RS、新RSの順で4回起動します。旧RSはCDのみの検査と同じ `161632b` のCPUを使います。`--portable` で両方をインタープリタにできます。
- 計測専用の一時ビルドで、[RSSMP](../../Tests/RS/Work/win32-smp.c)・[RSX87](../../Tests/RS/Work/win32-x87.c)・[RSCTX](../../Tests/RS/Work/win32-ctx.c)が実行する `CPUID` の入力の一部を[ホスト側](../../Tests/RS/Win32/inspect.c)で検出します。葉0の戻り値と仮想クロックの消費は変えません。この仕組みはアプリにも通常の `RSWIN32.HDM` にも入っていません。
- WindowsのCPU数、アクティブなCPUとプロセスのマスクを調べます。各スレッドのマーカーを通った仮想CPU番号をMac側でも取得して、ゲスト内で読んだAPIC IDと照合します。その対応を使って、`RSX87` の2スレッドの実行先も確認します。各値の不一致や検算の失敗があれば、計測を打ち切ります。
- `host_ns` は2個のマーカー間をMacの `CLOCK_MONOTONIC_RAW` で計ったナノ秒です。区間内のOSの割り込みやスケジューリングを含みます。起動とコンソール表示は区間外です。Windowsの `GetTickCount` で計るゲスト時間とも区別します。
- `RSSMP` は共通イベントを通知する直前から、全スレッドの完了と検算後までを計ります。1 CPUあたり512組 × 12モードが対象です。2 CPUでは1 CPUの2倍の計算が走ります。
- `RSX87` は2スレッドの検査が終わってから、1スレッドで512組 × 16回の計算と検算を行う区間です。`clocks32` は同じ区間の仮想クロック差の下位32ビットです。
- どちらも1組は、レジスタで400回、毎回メモリを経由して400回の積和です。`RSSMP` は各CPUのマスクと演算の検査、`RSX87` は一定量の仕事にかかる時間の比較に使います。
