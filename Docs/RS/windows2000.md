# PC-9800版 Windows 2000 とRSのCPU数

[操作](README.md) · [複数CPU](smp.md) · [x87](x87.md) · [性能比較](compare.md)

Windows 2000 Professional 日本語版のPC-9800用CD（1999年12月版）で調べました。必要なのはPC-9800用の起動ディスクとCDです。PC/AT互換機用のHALや起動ディスクとは区別してください。Windows、アップグレード対象の製品、プロダクトキーは同梱しません。

## CPU数はセットアップの前に選ぶ

Windows 2000のセットアップは機種と割り込みコントローラ、プロセッサ構成を検出し、HAL（ハードウェア抽象化層）とカーネルを選びます。RSで2 CPUを使う場合は最初の起動前に **2** を選びます。インストール後に設定の数値を変えても、インストール済みのHALが自動で切り替わるとは限りません。[Microsoft KB 234558のアーカイブ](https://www.betaarchive.com/wiki/index.php/Microsoft_KB_Archive/234558)にはCPU増設時の注意があります。検証は空のディスクで行い、既存の環境へのHALの手動コピーは行っていません。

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
Scripts/test-rs-win2000 --iso "$ISO" --cpus 1 --apic --previous \
  --hal auto --hal mps-mp --hal mps-up --hal timer --hal 10mhz
Scripts/test-rs-win2000 --iso "$ISO" --cpus 2 \
  --hal mps-mp --hal mps-up --hal timer --hal 10mhz
```

[試験スクリプト](../../Scripts/test-rs-win2000)は毎回一時ディレクトリに空のHDIを作り、4枚のFDをCDから読み出します。先に進む前に画面を照合し、使用許諾画面で入力を終えます。キーも旧製品も不要です。自動選択は既定で1・2 CPU、F5のMPSは2 CPUです。`--apic` は1 CPUのときにもMPテーブルとAPICを追加します。`--previous` は現在のマシン構成を維持してRSのCPUソースだけを `161632b` に戻すため、そのコミットを含むGit履歴が必要です。旧CPUにも同じAPICの修正を使います。

| CPU数 | 指定 | フレーム | 照合画面数 | 最終RAMのCRC32 | APICの送信レジスタへの書き込み回数 |
| ---: | --- | ---: | ---: | --- | ---: |
| 1 | 自動 | 13,235 | 6 | `49a04879` | 0 |
| 2 | 自動 | 13,235 | 6 | `40eba40f` | 3,122 |
| 4 | 自動 | 13,235 | 6 | `8825c4b6` | 3,122 |
| 8 | 自動 | 13,235 | 6 | `193e8819` | 3,122 |
| 2 | F5 → MPS マルチプロセッサ | 14,197 | 12 | `2414dae4` | 3,134 |
| 2 | F5 → MPS ユニプロセッサ | 14,130 | 11 | `3d003ae2` | 3,136 |
| 2 | F5 → 2nd タイマ対応 | 14,063 | 10 | `11d1bddf` | 0 |
| 2 | F5 → 10MHz | 13,996 | 9 | `ac46c2bd` | 0 |

全行でJITとインタープリタを照合し、自動選択の4行では旧CPUとの照合も行いました。各行についてフレームごとの時刻、音声、ブートCPUのレジスタとx87・XMMの状態、最後のRAM（I/O領域を除く先頭64 MiB）が一致しました。表のCRCは記録であり、スクリプトは同一条件の実行間を比較します。装着数が異なる行同士は比較しません。表の計測はI/Oポートの既定値を使い、デバイス検出を伴うGUIセットアップまでは進めていません。

[Microsoftの製品説明](https://news.microsoft.com/source/1999/08/17/microsoft-announces-final-packaging-for-windows-2000/)とCDの使用許諾に従い、インストールしたProfessionalは最大2 CPUで使います。4・8 CPUの上の2行は、1個のCPUで起動するセットアップの検出試験だけです。実際に4・8 CPUを使う試験は[Linux/98とxv6](smp.md)で行えます。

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
