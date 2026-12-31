# Windows 2000でDirect3D 8を試す

[カードの設定](rs3d.md) · [PCIで起動できるHDDを作る](windows2000-pci.md) · [Direct3D 7](windows2000-xpdm.md) · [DOSのGlide](glide-at.md)

**シェーダーを試したい場合は[RS-GPUの手順](rs-gpu.md)へ。** Voodoo2を「なし」にして、専用ドライバを入れます。DirectX 8.1bの導入手順とビルド環境はこのページと共通です。

このページでは、NPDISPがデスクトップを、仮想Voodoo2が3D描画を担当する構成を扱います。自作の表示ドライバRS2DとPCIドライバRS3Dを対で使います。**DirectX 8.1bは別途必要です**。3dfxのドライバは使いません。

| 試したいこと | セットアップ用FD | 実行するプログラム |
| --- | --- | --- |
| Windows側で座標変換、RS側で描画 | `NP2A-RS-D3D8-Setup.hdm` | `A:\RSDX8.EXE` |
| RS側で座標変換と照明も処理する | `NP2A-RS-D3D8-TL-Setup.hdm` | `A:\RSDX8.EXE /tl` |
| DirectX 7のまま試す | `NP2A-RS-D3D7-Setup.hdm` | [Tiles](windows2000-xpdm.md) |

TLはTransform & Lightingの略です。ゲストからはハードウェア処理として見えます。仮想カードとMacの間に専用の命令を追加して実現しました。実物のVoodoo2にはない機能です。

## 準備

1. **Windowsをシャットダウンし、仮想HDDを複製します**。以降は複製だけで作業します。PCIなしでインストールした環境は[PCIの導入手順](windows2000-pci.md)を先に済ませてください。
2. PC-9821、RS、2 CPUを選び、「設定 → マシン → PCI」でPCIバスをオンにします。1024×768の試験には「Voodoo2（3D）」を2枚・SLIにします。初めてドライバを入れる場合は画面をXe10にして、PCIで起動できることを確認します。以前の自作ドライバを使っている場合はNPDISPのまま下記の更新手順を使います。
3. PC-9800用 Windows 2000 Professional 日本語版 SP4＋KB891861 v2で確認しました。テスト中はオフラインで使います。誤って以前の状態を復元しないよう、ドライバやカード構成を変えたら毎回コールドブートします。

## DirectX 8.1bの導入

当時の[PC-98での導入例](https://www.iuec.co.jp/pc/pc98/Page4/)にある、Feldlotos氏の [DirectX8 For NEC98](https://www.vector.co.jp/soft/win95/hardware/se172696.html) を使いました。手元のWindows 2000用日本語版再配布パッケージ `DX81NTjpn.exe` と、Vector版2.54の `DX8NEC98.EXE`、同梱の説明書を用意します。Windows 98用のファイル名は `DX81JPN.EXE` です。取り違えに注意してください。

1. Windows 2000に管理者でログオンします。例ではCDドライブをD、新しい作業フォルダを `C:\DX81` とします。実際のドライブ名とファイル名に合わせてください。
2. コマンドプロンプトで次を実行します。自己解凍版の中身を作業フォルダに展開します。

   ```bat
   md C:\DX81
   D:\DX81NTjpn.exe /T:C:\DX81 /C
   ```

3. 展開後、Vectorの説明書に従い `DX8NEC98.EXE` を同じ作業フォルダへコピーし、そこで実行します。処理の成功を確認してから `C:\DX81\DXSETUP.EXE` を開き、使用許諾とセットアップの案内に従って再起動します。原盤やWindowsのシステムフォルダを直接編集する必要はありません。
4. `dxdiag` でDirectXの版を確認します。3D描画の確認は次のドライバ導入後に行います。

試験で使ったファイルのSHA-256です。元のアーカイブと展開後のファイルは別の値になります。

| ファイル | SHA-256 |
| --- | --- |
| Windows 2000用 `DX81NTjpn.exe` | `9c0f64af6234aedbabaa2ab7e25dbc62721de9a0788eb6c90143dfe0b67bde7e` |
| Vector `DX8NEC98.LZH` | `e2121e75abca76a6c6ca8dba1aa65bc7088d60cf540f9d150152ef7265e7f0f8` |
| [ULの旧製品配布ページ](https://benchmarks.ul.com/legacy-benchmarks) の `3dmark2001.exe` | `e34dfd32ef8fe8018a6f41f33fc3ab6dba45f2e90881688ac75a18b97dcd8813` |

## ドライバをビルドする

リポジトリ直下で実行します。Xcode、Python 3と [LLVM-MinGW](https://github.com/mstorsjo/llvm-mingw/releases/tag/20261215) のmacOS用を用意します。ドライバはWindows 2000用の32ビットx86です。使用する[Microsoftのヘッダ](https://github.com/microsoft/win32metadata/tree/d6d7983138d82991cdaf76f855dc0ab3b70bb8a5/generation/WinSDK/RecompiledIdlHeaders/um)はビルド時に検査します。

```sh
llvm="/path/to/llvm-mingw"
headers="$(mktemp -d)"
rev=d6d7983138d82991cdaf76f855dc0ab3b70bb8a5
base="https://raw.githubusercontent.com/microsoft/win32metadata/$rev/generation/WinSDK/RecompiledIdlHeaders/um"
for header in d3dnthal.h ddrawint.h dvp.h; do
    curl --fail --location "$base/$header" --output "$headers/$header" || break
done
mkdir -p out
Scripts/build-rs-voodoo2 --d3d8-setup --transform-and-lighting \
    --llvm-mingw "$llvm" --ddi-headers "$headers" \
    --output out/NP2A-RS-D3D8-TL-Setup.hdm
```

基本版を作る場合は `--transform-and-lighting` を外し、出力先を `out/NP2A-RS-D3D8-Setup.hdm` にします。既存のファイルには上書きしません。どちらのFDにもMicrosoft製ランタイム、Vectorのツール、3dfx製ファイル、ベンチマークや仮想HDDは入りません。

## 新規にドライバを入れる

1. Xe10で起動し、「新しいハードウェア」のウィザードを閉じます。設定済みの別のNPDISPや3dfxのドライバがあれば、導入前の複製に戻します。
2. フロッピーの1番に選んだFDを入れ、Windowsで `A:\RSSETUP.EXE` を開きます。カード枚数を確認して進みます。未署名の開発版です。自分でビルドしたディスクと確認したうえで、ボードごとの「NP2A-RS Voodoo2」と1台の「NP2A-RS NPDISP」の表示を確認します。
3. FDを取り出してWindowsをシャットダウンします。カードの枚数はそのまま、「設定 → ディスプレイ → ウインドウアクセラレータ」でNPDISPに切り替えます。
4. 再び起動し、同じFDで `A:\RSSETUP.EXE` をもう一度実行します。デスクトップを設定したら、表のプログラムを実行します。1枚の場合は基本版が `/800`、TL版が `/tl800` です。

元に戻すときは、Windowsを終了してから元のHDDとマシン設定に戻します。ディスクを2つ同時に接続する必要はありません。

## 以前の自作ドライバから更新する

更新先はTL版です。初めて導入する場合は上の手順を使います。

1. Windowsを終了し、起動できるHDDを複製します。NPDISPとPCI、Voodoo2の枚数を維持し、以降は複製を使います。DirectX 8.1bが入っていなければ先に導入し、Windowsを再起動します。
2. 自作のNPDISPだけが有効なデスクトップで、TL版のFDから `A:\RSSETUP.EXE` を実行します。自作ドライバの旧版とカード枚数が表示されるので、更新先を確認し、更新する場合は「はい」を選択します。既定の「いいえ」で中止できます。
3. 各カードとNPDISPの確認を済ませ、完了後にFDを取り出し、スタートメニューから再起動します。画面はNPDISPのままです。更新が途中で止まった場合は、複製を作り直してから再試行してください。
4. 再起動後に同じFDから `A:\RSSETUP.EXE` を実行して表示設定を確認します。続いて下記のテストを実行します。

[更新処理](../../Guest/Windows2000/Voodoo2/d3d8/update.h)は表示アダプタ、PCIサブシステムID、使用中のサービスと3ファイルの版を照合します。対象は自作のDirect3D 7（0.4.0）、Direct3D 8（0.5.0）、TL（0.5.1〜0.5.10）です。ドライバ署名のポリシーは変更しません。

## 設定済みのHDDで起動する

PCI、NPDISP、2枚のVoodoo2を導入した後は、Macのターミナルから次のように起動できます。アプリを開いている場合は先に終了します。この起動限りの指定です。[ほかのオプション](windows2000-desktop.md)も使えます。

```sh
out/NP2A-RS.app/Contents/MacOS/NP2A-RS \
  --windows-2000 "/path/to/Windows 2000 DX8.hdi" \
  --pci --voodoo2 2 --display npdisp --memory-mb 256
```

初期倍率は32倍です。負荷を比較するときは例えば `--cpu-multiplier 256` と指定します。`--cpu-multiplier 768` は仮想クロック約1.89 GHzです。仮想CPUの設定を上げても、Macで実行できる命令数には上限があります。画面と音が遅れる場合は倍率を下げてください。

## どこまで動くか

`A:\RSDX8.EXE /info` で、今のデスクトップに対してDirect3D 8のHALが報告する機能を確認できます。`OK` は利用可、`-` は非対応です。テクスチャの形式、深度バッファ、T&L、シェーダーの対応は[標準APIで照会](../../Guest/Windows2000/Voodoo2/d3d8/info.h)します。全画面には切り替わりません。実際の色は以下の描画試験で確認します。

[確認用プログラム](../../Guest/Windows2000/Voodoo2/d3d8/demo.c)はDirect3D 8のHALを要求し、色の異なる6領域を描きます。テクスチャはRGB565、X1R5G5B5、A1R5G5B5、A4R4G4B4、X8R8G8B8、A8R8G8B8。3段階のミップマップを切り替え、16ビットの奥行きを使います。各領域の内側64×64画素を、表示前にゲストが読み戻して確認します。

TL版0.5.11では次の8つを別々に検査できます。カード枚数は起動前に選んだものを使います。

| 2枚・SLI | 1枚 | 検査内容 |
| --- | --- | --- |
| `/tl` | `/tl800` | 座標変換、1灯と8灯の方向光、1組のテクスチャ |
| `/buffer` | `/buffer800` | 頂点バッファとインデックスバッファの途中から描画。インデックスの有無を切り替える |
| `/dual` | `/dual800` | 2組のUVとミップレベルを独立に選び、加算と乗算で合成 |
| `/bump` | `/bump800` | DOT3、バンプマッピング、輝度つきバンプマッピング |
| `/dxt` | `/dxt800` | DXT1〜5の圧縮テクスチャ、ミップマップ、アルファテスト |
| `/dxttail` | `/dxttail800` | 横長・縦長のDXT1〜5で4画素未満の辺がある縮小画像を描き分ける |
| `/triple` | `/triple800` | 3組のUVを使い、下地に凹凸によってずれた反射像を合成 |
| `/color` | `/color800` | 指定色だけの描画、画像への加算、中央の段だけに画像を割り当てた合成 |
| `/wide` | `/wide800` | 1024×1024の画像と512×512の凹凸を使い、原寸・2×2・1×1を描き分け |

例えばSLIでバンプマッピングを試すには `A:\RSDX8.EXE /bump` と入力します。最初の画面は2通りのDOT3を試します。上段は2枚のテクスチャ、下段はテクスチャと頂点の反射色を使います。続く2画面ではバンプマッピングを確かめます。各コマンドで下表の画素数を照合します。

`/buffer` は同じ頂点バッファを繰り返し使い、下地と手前の図形を別々の位置から読みます。先頭に空きを入れ、頂点の基準位置、最小インデックス、インデックスの読み始めを変えます。ほかの試験は描画のたびに頂点を直接渡します。

`/dxttail` はDDI 9版のFDまたは自動試験用の `RSDX8.EXE` で使えます。DDI 8版の配布用FDは従来どおりです。試験では1024×256と256×1024の画像を用意し、11段の縮小画像を `LockRect` で取得した行間隔に従って書き込みます。原寸を0段目とし、7段目の8×2と2×8では隣り合う圧縮ブロックを別の色にして、横方向と縦方向の取り違えを調べます。8段目の4×1と1×4、10段目の1×1でも色とアルファテストの結果を確認します。

32 ビット表示では、DXT1 の 8×2 と DXT2 の 2×8 に 4 階調の模様を入れます。
短い辺の座標は負の値にし、繰り返し境界をまたいで線形補間します。
ミップの選択は点サンプリングで、バイアスは −0.25 です。
例えば 8×2 の左のブロックで上から 1 行目、左から 2 列目の画素では、
赤の値 170 と 0 を 5 対 3 で混ぜて 106 になるかを調べます。
800×600 では、圧縮ブロックの使われない 2 行または 2 列だけを変更します。
どの解像度でも有効な 2 行または 2 列から同じ色が得られることを、
Windows 側で各 4,096 画素ずつ照合します。

試験では[圧縮済みデータ](https://learn.microsoft.com/en-us/windows/win32/direct3d9/compressed-texture-resources)を直接書き込むので、
DDS ファイルの読み込みや再圧縮は検査範囲に含みません。

`/triple` では茶色の下地に、2枚の色の加算、凹凸でずらした反射、さらに明るさを変えた反射の順に描きます。古いRS本体では3段目を検出できないので、先にアプリを更新します。SLIの枚数を増やす必要はありません。

`/wide` は11段階の縮小画像のうち、原寸と最後の2段階に異なる色を使います。初めに各表示モードで実際に作ったデバイスの機能、テクスチャの形式、1回で合成できるかを確認します。

頂点をWindows側で変換する場合は `/swbuffer`、`/swbump`、`/swtriple`、`/swwide`、`/swdxttail`、`/swcolor` を使います。1枚の場合は末尾に `800` を付けます。変換後の描画はどちらもRSのDirect3D HALを経由します。

| カード | 解像度 | 色深度 | 確認する画素 |
| --- | --- | --- | ---: |
| 1枚 | 640×480、800×600 | 各16・32ビット | 12画面、294,912画素 |
| 2枚・SLI | 上記に1024×768を追加 | 各16・32ビット | 18画面、442,368画素 |

32ビットの表示先を使う場合も描画内部の色精度はRGB565です。照合はその精度に合わせます。全画面の全ピクセルや市販ソフトの正しさを保証する試験ではありません。

### Macに表示された色も照合する

起動済みのWindowsをシャットダウンします。管理者が自動ログオンする設定済みHDDであれば、通常のRSアプリで次の試験を実行できます。試験中は一時的な複製で起動します。画像の出力先には新しいファイル名を指定します。

```sh
Scripts/build-mac --test
Scripts/test-rs-app-win2000 --app out/NP2A-RS.app \
    --disk "/path/to/Windows 2000 DX8.hdi" --display npdisp --pci --voodoo2 2 \
    --llvm-mingw "$llvm" --rsdx8-fd 18500 --fast-until 18500 --frames 24000 \
    --rsdx8-bump --rsdx8-png out/rsdx8-bump.png --trace-pacing
```

`--rsdx8-bump` を `--rsdx8-buffer`、`--rsdx8-color`、`--rsdx8-wide`、`--rsdx8-triple`、`--rsdx8-dxt`、`--rsdx8-dual`、`--rsdx8-tl` に置き換えると、それぞれ別の項目を試せます。ゲストが描画モードごとに行う6領域の読み戻し検査に加え、最後の表示画像の6領域、計24,576画素をMac側でも検査します。詳しくは[CPUとMetalの比較](direct3d8-performance.md)を参照してください。

`--rsdx8-dxttail` はRS-GPUのドライバを導入したHDDで試します。上の例の `--display npdisp --pci --voodoo2 2` を `--display rs-gpu --pci` に、`--rsdx8-bump` を `--rsdx8-dxttail` に置き換え、画像の出力先も変更します。

バッファの途中からの描画、画像を使わない色合成、バンプマッピング、3段合成、横長・縦長の圧縮テクスチャ、大きなテクスチャでは `--rsdx8-sw` を併用するとWindows側で頂点を変換します。

`--rsdx8-renderer metal` を付けると、三角形をすべてMetalで処理した場合だけ合格します。`--rsdx8-renderer cpu` では仮想カードのMetal処理を切り、同じ試験をCPUで行います。2枚の場合は6,912個、1枚の場合は4,608個です。`--rsdx8-png` には実行ごとに別の出力名を指定してください。

RS-GPU のピクセルシェーダー 1.1 では `--rsdx8-ps --rsdx-unused-c7` で
[未使用の定数に非有限値があっても同じ色になること](windows2000-dx9.md#未使用のピクセルシェーダー定数)
を確認できます。`--rsdx8-sw` を加えると Windows が頂点を処理します。

### アルファテストとマルチサンプル

RS-GPU の `A:\RSDX8 /aatex` と `/swaatex` は、2 倍と 4 倍の描画で透明部分の切り抜きを確認します。
同じ試験で、512 枚の三角形を一度に描いたときと、128 枚ずつ描いたときの深度が一致することも調べます。
固定機能とピクセルシェーダー 1 の[試験内容と Direct3D 9 での結果](windows2000-dx9.md#固定機能とピクセルシェーダー-1-のマルチサンプル)も参照してください。

### 市販ベンチマークでの確認

[3DMark2001 SE](https://benchmarks.ul.com/legacy-benchmarks) Build 330 をTL版で起動し、全項目を選択したまま結果画面まで進めました。Car Chase、Dragothic、Lobbyは低負荷と高負荷の両方を描画しました。シェーダーを必要とするNatureなど、非対応の項目はスキップされます。1024×768・32ビット、32ビットテクスチャ、Z16、D3D Hardware T&L、ダブルバッファ、FSAAなしを選んだ実行は、結果画面では標準設定外と判定されます。

仮想カードにかかるMac側の描画時間は、ゲストのクロックに比例していません。テスト結果のfpsやフィルレートは、そのまま実機と比較できません。アプリやゲストの採点処理は変更していません。
