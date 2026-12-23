# Windows 2000でDirect3D 8を試す

[カードの設定](rs3d.md) · [PCIで起動できるHDDを作る](windows2000-pci.md) · [Direct3D 7](windows2000-xpdm.md) · [DOSのGlide](glide-at.md)

NP2A-RSでは、NPDISPがデスクトップを、仮想Voodoo2が3D描画を担当します。自作の表示ドライバRS2DとPCIドライバRS3Dを対で使います。**DirectX 8.1bは別途必要です**。3dfxのドライバは使いません。

| 試したいこと | セットアップ用FD | 実行するプログラム |
| --- | --- | --- |
| Windows側で座標変換、RS側で描画 | `NP2A-RS-D3D8-Setup.hdm` | `A:\RSDX8.EXE` |
| RS側で座標変換と照明も処理する | `NP2A-RS-D3D8-TL-Setup.hdm` | `A:\RSDX8.EXE /tl` |
| DirectX 7のまま試す | `NP2A-RS-D3D7-Setup.hdm` | [Tiles](windows2000-xpdm.md) |

TLはTransform & Lightingの略です。ゲストからはハードウェア処理として見えます。仮想カードとMacの間に専用の命令を追加して実現しました。実物のVoodoo2にはない機能です。

## 準備

1. **Windowsをシャットダウンし、仮想HDDを複製します**。以降は複製だけで作業します。PCIなしでインストールした環境は[PCIの導入手順](windows2000-pci.md)を先に済ませてください。
2. PC-9821、RS、2 CPUを選び、「設定 → マシン → PCI」でPCIバスをオンにします。1024×768の試験には「Voodoo2（3D）」を2枚・SLIにします。まずは画面をXe10にして、PCIで起動できることを確認します。ここでの手順は未導入の環境用です。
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

## 設定済みのHDDで起動する

PCI、NPDISP、2枚のVoodoo2を導入した後は、Macのターミナルから次のように起動できます。アプリを開いている場合は先に終了します。この起動限りの指定です。[ほかのオプション](windows2000-desktop.md)も使えます。

```sh
out/NP2A-RS.app/Contents/MacOS/NP2A-RS \
  --windows-2000 "/path/to/Windows 2000 DX8.hdi" \
  --pci --voodoo2 2 --display npdisp --memory-mb 256
```

初期倍率は32倍です。負荷を比較するときは例えば `--cpu-multiplier 256` と指定します。仮想CPUの設定を上げても、Macで実行できる命令数には上限があります。画面と音が遅れる場合は倍率を下げてください。

## どこまで動くか

[確認用プログラム](../../Guest/Windows2000/Voodoo2/d3d8/demo.c)はDirect3D 8のHALを要求し、色の異なる6領域を描きます。テクスチャはRGB565、X1R5G5B5、A1R5G5B5、A4R4G4B4、X8R8G8B8、A8R8G8B8。3段階のミップマップを切り替え、16ビットの奥行きを使います。各領域の内側64×64画素を、表示前にゲストが読み戻して確認します。

| カード | 解像度 | 色深度 | 確認する画素 |
| --- | --- | --- | ---: |
| 1枚 | 640×480、800×600 | 各16・32ビット | 12画面、294,912画素 |
| 2枚・SLI | 上記に1024×768を追加 | 各16・32ビット | 18画面、442,368画素 |

32ビットの表示先を使う場合も描画内部の色精度はRGB565です。照合はその精度に合わせます。全画面の全ピクセルや市販ソフトの正しさを保証する試験ではありません。

[3DMark2001 SE](https://benchmarks.ul.com/legacy-benchmarks) Build 330 をTL版で起動し、全項目を選択したまま結果画面まで進めました。Car Chase、Dragothic、Lobbyは低負荷と高負荷の両方を描画しました。シェーダーを必要とするNatureなど、非対応の項目はスキップされます。1024×768・32ビット、32ビットテクスチャ、Z16、D3D Hardware T&L、ダブルバッファ、FSAAなしを選んだ実行は、結果画面では標準設定外と判定されます。

仮想カードにかかるMac側の描画時間は、ゲストのクロックに比例していません。テスト結果のfpsやフィルレートは、そのまま実機と比較できません。アプリやゲストの採点処理は変更していません。
