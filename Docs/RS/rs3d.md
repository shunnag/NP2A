# Windows 2000でVoodoo2を使う

NP2A-RSのPC-9821には、**12 MBの仮想Voodoo2を1枚または2枚**追加できます。WindowsのデスクトップはXe10などの2Dアダプタが担当します。対応プログラムを開くとVoodoo2に映像が切り替わり、終了するとデスクトップに戻ります。

| 目的 | Windowsの表示 | 導入手順 |
|---|---|---|
| 下の3本のRS3D専用デモ | Xe10 | [このページの手順](#起動前に) |
| Windows 2000標準のDirectXで「Tiles」を動かす | NPDISP | [Direct3D 7 HAL](windows2000-xpdm.md#セットアップ用フロッピーでの導入) |
| DirectX 8.1bを導入し、テクスチャと照明を試す | NPDISP | [Direct3D 8 HAL](windows2000-dx8.md) |

試す構成ごとに仮想HDDを複製してください。

| RSDEMO | RSDX7 | RSTEX |
|:---:|:---:|:---:|
| [![青紫のトーラスと橙色の立体](../images/rs3d-torus.png)](../images/rs3d-torus.png) | [![オレンジ色の惑星と立体の環](../images/rs3d-direct3d7.png)](../images/rs3d-direct3d7.png) | [![回転する立方体のパズル](../images/rs3d-texture.png)](../images/rs3d-texture.png) |
| 頂点色の補間と奥行き判定 | Direct3D 7による座標変換と照明、RS3Dによる描画 | 透視補正・バイリニア補間を使うテクスチャ描画 |

3本ともWindows 2000 Professional 日本語版 SP4＋KB891861 v2で動かした画像です。RSの2 CPUと2枚のSLIで、1024×768の偶数行と奇数行を合成しました。1枚では800×600になります。

## 起動前に

1. Windowsをシャットダウンします。既存のHDDを保護するため、**PCIを有効にして起動できる複製**を用意します。PCIなしでセットアップしたWindowsでは、先に[PCI対応の複製を作る手順](windows2000-pci.md)を実行します。先にPCIだけを有効にすると、起動中に `STOP 0x0000007B` が発生する場合があります。
2. NP2A-RSでPC-9821を選び、**設定 → マシン → PCI** を開きます。「PCIバス」をオンにすると「Voodoo2（3D）」の選択が有効になります。「1枚・12 MB」または「2枚・SLI」を選びます。2D側のXe10は接続したままにします。
3. 変更を適用し、複製したディスクでリセットから起動します。別の枚数で保存したステートは使えません。初期設定は「なし」です。Voodoo2の枚数とエミュレートするCPU数は独立しています。

普段の設定を変更せずに試すときは、リポジトリ直下から[専用の起動オプション](windows2000-launch.html)も使えます。書き込み可能な複製を指定し、同じディスクを複数のアプリで開かないようにします。

```sh
out/NP2A-RS.app/Contents/MacOS/NP2A-RS \
  --windows-2000 "/path/to/Windows 2000 PCI.hdi" --pci --voodoo2 2
```

`--voodoo2 1` で1枚、`0` で取り外します。1枚以上の指定には `--pci` が必要です。PCI対応のWindowsに戻す場合は `--pci` を残します。

### 設定済みの複製を自動で作る

PCIなしでセットアップしたWindows 2000 Professional 日本語版 SP4＋KB891861 v2のHDIから、PCIとRS3Dを導入した別のHDIを作れます。検証した環境は2 CPU、Xe10、800×600・16ビット、86音源、管理者の自動ログオンです。Windowsを終了し、他のVoodoo2ドライバを入れていないディスクを指定します。保存先は自分だけが使うフォルダの未使用のファイル名にします。

```sh
src="/path/to/Windows 2000.hdi"
dst="/path/to/Windows 2000 RS3D.hdi"
llvm="/path/to/llvm-mingw"
Scripts/test-rs-voodoo2 --hdi "$src" --llvm-mingw "$llvm" \
  --prepare-pci --cards 2 --rs3d --save-rs3d-hdi "$dst"
out/NP2A-RS.app/Contents/MacOS/NP2A-RS --windows-2000 "$dst" --pci --voodoo2 2
```

既にPCIで起動できる場合は `--prepare-pci` を外します。1枚なら両方の枚数を `1` にします。処理中に複製内のRS3Dの署名確認に自動で応答します。再起動したディスクをさらに複製し、インストーラーのない状態で指定したカードの起動とデモを検査します。元のHDIのハッシュが変わらず、検査が成功した場合だけ、検査前の再起動済みHDIを保存します。`--save-rs3d-hdi` を省くと一時領域で検査して終了します。

この方法を使った場合は、下記のHDMを作ってデモを開くだけで試せます。保存されるHDIに3dfxのドライバや試験用ディスプレイドライバは追加されません。

## 自作ドライバを入れる

[RS3D](../../Guest/Windows2000/Voodoo2/)はNP2A-RS専用の試作WDMドライバです。3dfxのバイナリ、ROM、SDKは不要です。[LLVM-MinGW](https://github.com/mstorsjo/llvm-mingw/releases/tag/20261215) のmacOS版を展開したら、リポジトリ直下で次を実行します。出力先には新しいファイル名を使います。

```sh
Scripts/build-rs-voodoo2 --llvm-mingw /path/to/llvm-mingw \
  --output out/NP2A-RS-RS3D.hdm
```

1. Windowsが起動してからフロッピー1に作成したHDMを入れます。デスクトップは16ビットカラーにします。
2. 「新しいハードウェアの検出ウィザード」でドライバの場所にフロッピーを指定し、`RS3D.INF` を選びます。既にウィザードを閉じた場合は、デバイス マネージャーの未設定のマルチメディア ビデオ コントローラからドライバを更新します。
3. このドライバは未署名です。作成したディスクと表示名 **NP2A-RS Voodoo2 (RS3D)** を確認してください。SLIでは両方の機器に入れます。実機には使用しないでください。
4. フロッピーの `RSDEMO.EXE`、`RSDX7.EXE`、`RSTEX.EXE` のいずれかを開きます。デモは自動で終了します。途中で終了するには Esc を押します。

元に戻すには、デバイス マネージャーから対象のカードを削除し、シャットダウン後にVoodoo2を「なし」にします。別のドライバの調査には、ドライバ導入前の複製を使います。

## 対応するソフト

- **RS3D** は、対応ソフトから三角形を受け取り、Voodoo2の命令FIFOへ送ります。1回に最大512個の三角形、RGB565の表裏面と16ビットの深度面を使います。仮想ボード固有のサブシステムIDと署名を確認し、ユーザープログラムにレジスタや物理メモリを公開しません。
- **[RSTEX](../../Guest/Windows2000/Voodoo2/texdemo.c)** は、27個の立方体を層ごとに回すデモです。RS3D 0.2で追加したテクスチャ転送と描画を使います。古い試作ディスクを使っていた場合は、デバイス マネージャーで全カードのドライバを更新します。
- **DirectX 7** では [RSDX7](../../Guest/Windows2000/Voodoo2/dxdemo.c) がWindowsのRGBデバイスで `IDirect3DVertexBuffer7::ProcessVertices` を呼び、計算済みの頂点を[専用インターフェース](../../Guest/Windows2000/Voodoo2/dx7.h)に送ります。これを使うにはプログラム側の対応が必要です。WindowsのDLLは変更しません。このディスクにDirect3D HALやGlide・OpenGL互換DLLは含まれていません。標準APIで描画する[Direct3D 7 HALの試作](windows2000-xpdm.md)には、NPDISP用の別の仮想HDDと「Tiles」のデモを使います。
- **Direct3D 8** のTL版では最大3段のテクスチャ、DOT3、バンプマッピング、DXT1〜5に対応します。座標変換と照明はMacのCPU、描画はCPUとMetalで分担します。[実装・測定・制約](direct3d8-performance.md)を参照してください。
- **RS3D専用デモのMetal処理** は対応するAppleシリコンで自動的に使います。条件の合う不透明な三角形の一括描画、SLIの行の合成、RGB565の表示変換を担当します。頂点色のほか、1枚の256×256・RGB565テクスチャを使う描画も対象です。対応しない描画やGPUのエラー時にはCPUで処理します。障害を切り分けるときは上のコマンドの先頭に `NP2A_RS_VOODOO2_METAL=0` を付けると三角形の処理だけをCPUに戻せます。

[PCI・Glide・OpenGL・DirectXの試験結果と再現方法](voodoo2.md) · [Windows 2000の設定](windows2000-desktop.md)
