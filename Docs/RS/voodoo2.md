# PC-9821にVoodoo2を2枚挿せるか

**PCIに2枚を接続し、Windows 2000 SP4・2 CPUで両方のドライバを起動して、交互の走査線から1枚の画像を作れました。** これは実験用コアと自作ドライバによる試験です。通常のNP2A-RSに選択項目はありません。純正Glide、OpenGLや市販ゲームの動作は未確認です。

[![Windows 2000ゲスト上のRSV2試験。2 CPU、PCI 00:0C.0と00:0D.0、800×600、RGB565。格子の上に水色と橙のリング。下端はテクスチャと走査線のテストパターン](../images/rs-win2000-voodoo2.png)](../images/rs-win2000-voodoo2.png)

上はゲスト内の診断プログラムがWindowsのGDIに描いた画面です。先に見出しのない画像をXe10へ表示し、エミュレータが取得した画面をRGB565に戻して**480,000画素、差分0**を確認しました。その後でWindowsが返したOS、CPU数、スロット、CRC32を上部に重ねています。見出し以外の部分が変わらないことも検査します。リングの色は物体の違いです。下中央の細い縞だけが、担当する走査線の偶奇を色分けしています。

## 実機で組める構成

[I-O DATAのGA-VD IIシリーズ](https://www.iodata.jp/products/graphics/gavd2.htm)にはPC-9821Rv20が対応機種に含まれています。メモリ容量の等しいカード2枚、PCIスロット2個、SLIケーブルを使います。1024×768はSLI時のモードです。カード長は220 mmで、シャーシ内の空きと配線も確認が必要です。Windowsのデスクトップ用に別途2D画面を残し、3D表示へ切り替えます。メーカーの対応OSは95・98・NT 4.0で、NTはGlideに限られます。ここからWindows 2000のマルチプロセッサ対応までは判断できません。

試験対象は12 MB版の2枚構成です。各カードにフレームバッファ4 MiBとテクスチャメモリ4 MiB×2を独立に用意します。両方が同じ三角形とテクスチャを受け取り、主側は偶数行、従側は奇数行だけを書きます。テクスチャは複製されるため、1枚から24 MiBを連続して使う構成ではありません。ゲストCPUの数とカードの数は独立です。

## 2つのWindows用ドライバを識別する

| 入手元とファイル | Windows 2000のINF | 読み取れたこと |
|---|---|---|
| [The Retro Webの3dfx 12MB Voodoo2](https://theretroweb.com/expansioncards/s/3dfx-12mb-voodoo2) の `v2-w2k-1-02-00-beta.exe` | `Voodoo2.inf`、`121A:0002`、MEDIA | キット1.02.00。INFのDriverVerは2000-03-02、1.00.01。Glide 2.56.00.0459、Glide 3.03.00.0670、OpenGL ICD 1.0.0.0508 |
| 提供の `vdb1403.exe`、[I-O DATA GA-VDB16/PCI](https://www.iodata.jp/products/graphics/gavdb16.htm) | `GAVDBW2K.INF`、`121A:0003`、Display | 2000-05-17。Bansheeの2D・3D一体型。0004と0005はコメント行。添付READMEにPC-9821で内蔵画面と併用する手順あり |

Voodoo2用は `fxgpio.sys`、`fxptl.sys`、`ntremap.sys` を列挙します。キットの説明にWindows 2000はありますが、PC-98・SLI・2 CPUの組み合わせの保証やDirect3Dの記載は確認できませんでした。[3dfx Archiveの一覧](https://3dfxarchive.com/voodoo2.htm)とも版と日付を照合しました。Banshee用をこの2枚に割り当てることはできません。Bansheeを別途試す場合はVGA互換レジスタ、2D転送、画面制御、WindowsのDisplayドライバの実装が別に必要です。

2つの配布ファイルはローカルで展開して資料を確認しました。提供元の実行ファイルを起動せず、ドライバやファームウェアをリポジトリに含めていません。[識別スクリプト](../../Scripts/inspect-3dfx-drivers)は対象版のSHA-256を照合し、圧縮ファイルからINFと説明書だけを取り出します。I-O DATAの二重LHaを読む場合は7-Zipの `7zz` か `7z` が必要です。

```sh
Scripts/inspect-3dfx-drivers /path/to/v2-w2k-1-02-00-beta.exe /path/to/vdb1403.exe
```

## 何を実際に通したか

1. [PCIとメモリの接続](../../Tests/RS/Voodoo2/bus.inc)を一時ビルドにだけ追加。PCI BIOSの `B102h`、RSの保護モードのIN・OUTとMOVを通し、同じIDの0番・1番を検索、2番で終了します。PCI構成空間のベンダとデバイスIDは読み取り専用です。BAR0のサイズ検出は2枚とも16 MiBです。`00:0C.0` と `00:0D.0` に `D0000000h`、`D1000000h` を割り当て、IRQピンは使いません。BAR0の下位ビットは8です。
2. [PCI起動を準備した複製](windows2000-pci.md)で、Windows自身のSetupAPIがPCI機器3台、4台、5台と、追加カード0枚、1枚、2枚をそれぞれ報告しました。両カードとも未設定の [Code 1](https://learn.microsoft.com/en-us/windows-hardware/drivers/install/cm-prob-not-configured) から、試験ドライバ開始後に問題コード0、`DN_STARTED` へ移りました。
3. [RSV2.SYS](../../Tests/RS/Voodoo2/rsv2.c)が[下位ドライバの開始](https://learn.microsoft.com/en-us/windows-hardware/drivers/kernel/starting-a-device-in-a-function-driver)を待ち、[BUS_INTERFACE_STANDARD](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/ns-wdm-_bus_interface_standard)でID・コマンド・BARを確認。各カードに割り当てられた範囲をマップし、構成オフセット40hとMMIOレジスタで初期化、描画、垂直帰線の同期、読み戻しを行います。CPUIDは試験環境の判定と結果の報告に限り、描画データを渡しません。
4. 800×600で1,462個の三角形を各カードが受信し、塗りつぶしを含めて偶数行に357,296画素、奇数行に346,075画素を書きました。重ね描き込みの件数です。各カードのTMUには2,048テクセルを転送。ゲストから両カードの各300行を別々に読み出し、[Win32側](../../Tests/RS/Voodoo2/draw.h)で交互に合成。ゲストで算出したCRC32、カードの出力、単体参照、Xe10表示を比較しました。

| RGB565 | 画素数 | 対象レジスタなどへの書き込み回数 | CRC32 | 試験経路 |
|---|---:|---:|---|---|
| 640×480 | 307,200 | 14,931 | `0750397A` | 単体参照、2枚、RSのMOV |
| 800×600 | 480,000 | 15,443 | `F53DF97E` | 上記とWindows 2000のWDM、GDI、Xe10 |
| [1024×768](../images/rs-voodoo2-1024.png) | 786,432 | 16,171 | `59E1E12D` | 単体参照、2枚、RSのMOV |

1024×768の単体参照は計算用の比較画像です。実機の単体動作やWindowsのデスクトップを1024×768に切り替えた結果ではありません。試験コマンドは[独自シーン](../../Tests/RS/Voodoo2/scene.h)から生成し、描画順は手前・奥をソフトウェアで並べています。

## 同じ描画命令を使った速度比較

変更前（`b19601e`）は、三角形を囲む長方形の画素ごとに3辺の内外を調べていました。今は各走査線で、3辺を満たす整数区間の両端だけを求めます。画素中心と左辺・上辺が一致する場合はその画素を含め、右辺・下辺は除きます。符号付き12.4固定小数点の頂点から64ビット整数で境界を求めるので、浮動小数点の丸めが隣り合う三角形の境界を変えることはありません。単色、補間、テクスチャごとに連続した区間を処理します。

変更前の1画素ごとの判定を[試験の参照用](../../Tests/RS/Voodoo2/check.c)に残しました。画素中心前後の25頂点から3つずつ選んだ46,875行、負の座標やクリップを含む擬似乱数100,000行です。範囲内の全画素が一致し、3解像度の画像CRC32は上表のままです。

| 解像度 | 1枚の経過時間 | 2枚直列の経過時間 | 2枚並列の経過時間 | 2枚並列の合計CPU時間 |
|---|---:|---:|---:|---:|
| 640×480 | 1.777 → 0.544 | 1.849 → 0.633 | 0.960 → 0.346 | 1.868 → 0.657 |
| 800×600 | 2.665 → 0.764 | 2.738 → 0.844 | 1.413 → 0.462 | 2.769 → 0.875 |
| 1024×768 | 4.207 → 1.121 | 4.271 → 1.218 | 2.183 → 0.673 | 4.293 → 1.258 |

単位はミリ秒／画面。M4 Max、Apple Clang `-O2` で同一条件の前後をABBA・BAAB順に各4回実行しました。各回は12画面ずつ9標本の中央値で、表はその4回の中央値です。[計測範囲](../../Tests/RS/Voodoo2/perf.inc)は作成済み命令列の実行、テクスチャ転送、描画、同期、RGB565の合成まで。並列版は2枚の処理を `dispatch_apply_f` で分けます。実際のPCI経由の実行、Windows、GDI表示はこの数値に含みません。ゲストからの書き込みは順序どおり処理します。

## 再現する

```sh
# アルゴリズムと境界の検査。Windowsは不要
Scripts/test-rs-voodoo2 --software-only --asan
Scripts/test-rs-voodoo2 --software-only --benchmark

# RSのPCI BIOSとメモリアクセスを含む。出力名は未使用のものを指定
Scripts/test-rs-voodoo2 --png /tmp/rs-v2-1024.png

# PCIなしでセットアップした日本語版SP4のHDIを毎回複製して検査
src="$HOME/Windows 2000.hdi"
llvm="/path/to/llvm-mingw"
Scripts/test-rs-voodoo2 --hdi "$src" --llvm-mingw "$llvm" \
  --prepare-pci --cards 2 --draw --wdm-png /tmp/rs-v2-windows.png
```

前提は[PCI移行の手順](windows2000-pci.md)と同じです。PCI対応済みのディスクでは `--prepare-pci` を外します。列挙だけを調べる場合は `--draw` と `--wdm-png` を外し、`--cards 0`、`1`、`2` を切り替えます。

`--draw` ではこの試験のためにコンパイルした署名なしドライバを、破棄する検証用ゲストに限ってインストールします。日本語版の確認画面で、対象機器名・タイトル・選択ボタンの3領域が一致した場合だけ2回を上限に「はい」を選びます。画面が異なる場合は時間切れになります。Windowsの署名ポリシーは変更しません。RSV2は実機用ではありません。試験用CPUIDが有効なときだけ動作し、任意のメモリアクセスや任意の命令列を受け取る機能はありません。

## 仕様との対応と残る課題

- [Voodoo2仕様書1.16](https://people.freedesktop.org/~anholt/specs/3dfx/voodoo2.pdf)の三角形、色補間、LFB、テクスチャ、PCIの各節を参照しました。同書のDevice ID欄には1とありますが、Windows用INFの実際の機器IDは2です。ここでは後者を使います。PCIクラスはマルチメディアビデオの設定を選んでいます。
- [GlideのSLI初期化](https://github.com/sezero/glide/blob/a07014523a3a927996ef3393e921175fdeb16592/glide2x/cvg/init/sli.c#L121-L147)から、横64画素のタイル数、縦半分と余分な1行、32行境界に切り上げる計算を照合しました。800×600では横13タイル、バッファ間隔は130ページです。[書き込み監視の開始](https://github.com/sezero/glide/blob/a07014523a3a927996ef3393e921175fdeb16592/glide2x/cvg/init/sli.c#L541-L546)や読み出し側の選択に合わせ、2枚が同じ読み出しに同時応答する状態を拒否します。
- [描画モデル](../../Tests/RS/Voodoo2/raster.h)は12.4固定小数点の頂点、矩形クリップ、平面補間、RGB565、2つのTMUのレベル0の一部を扱います。内部バンク配置は線形化し、同期点はRSのフレーム境界を使います。メモリやクロックのサイクル精度、実機の発色・丸めの一致は未検証です。
- 次に必要なのはFIFOとbusy、RAMDAC・PLL、リセットとメモリ容量検出、深度・透視補正・フィルタ、2D画面との出力切替です。現状のWindows試験では読み戻してGDIに表示するため、実機のパススルー出力や3Dゲームのフレームレートを再現しません。
- [NP21/Wへの提案](../../Patches/NP21W/README.md)は、PCI BIOS検索と構成ヘッダー修正だけでも検証できます。本流への `Scripts/export-rs --component pci` には試験カードとゲストドライバを入れません。
