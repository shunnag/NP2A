# Windows 2000のDirect3D 7からVoodoo2を使う実験

**PC-9821版Windows 2000の試験用複製で、標準のDirect3D 7から仮想Voodoo2の描画を確認しました。** 自作の表示ドライバRS2DにDirectDrawとDirect3Dの処理を追加し、PCI側はRS3Dが担当します。通常のRSアプリで試すには、NPDISP用の自作ドライバを入れた専用の仮想HDDを作ります。[Xe10画面のまま専用デモを試す方法](rs3d.md)もあります。ドライバの組み合わせが違うため、別々の複製を使ってください。

[![通常のNP2A-RSで動くDirect3D 7のデモ「Tiles」](../images/rs3d-tiles.png)](../images/rs3d-tiles.png)

[「Tiles」のソース](../../Guest/Windows2000/Voodoo2/d3d7/demo.c)はDirectDrawとDirect3D 7の公開APIで描画します。1枚と2枚SLIでそれぞれ、署名済みのMacアプリから2 CPUで起動し、最初の静止画の内側307,200画素が基準画像と一致しました。RSの計測用コアは使っていません。

### ゲスト内での比較用画面

[![Windows 2000のデスクトップで動くDirect3D 7。HAL、640×480、Z16、486個の三角形。](../images/rs3d-hal.png)](../images/rs3d-hal.png)

[![テクスチャを張った立体をDirectDrawのBltでウィンドウへ転送した画面](../images/rs3d-hal-texture.png)](../images/rs3d-hal-texture.png)

画像は2 CPUのWindows 2000 Professional 日本語版 SP4＋KB891861 v2、SLI 2枚、Metalで取得しました。ウィンドウの内側はWindowsが読み出した640×480の描画結果です。画像の見出しと下端の表示はゲストのテストプログラムが描きます。デスクトップ全体は1024×768、32ビットです。

## Windowsから見えるもの

ここでのHALはDirect3Dの描画デバイスです。Windowsの起動時に選ぶシングルCPU用・マルチプロセッサ用HALとは別のものです。

| Windowsの環境 | Direct3D 7のRGBソフトウェア | Direct3D 7のHAL |
|---|---:|---:|
| Xe10＋[3dfxのWindows 2000用キット](voodoo2.md#windows-2000でのドライバと描画apiの試験) | 1 | 0 |
| Xe10＋通常のRS3D | 1 | 0 |
| 試験用RS2D、カードなし | 1 | 0 |
| 試験用RS2D＋試験用RS3D、1枚 | 1 | 1 |
| 試験用RS2D＋試験用RS3D、2枚SLI | 1 | 1 |

3dfxのキットは別の調査結果です。この実験では使いません。カードがなくても `DirectDrawCreateEx(DDCREATE_HARDWAREONLY)` は成功しました。判定には[非表示機器を含む列挙](https://learn.microsoft.com/en-us/windows/win32/api/ddraw/nf-ddraw-directdrawenumerateexa)、デバイスGUID、`GetCaps`、PCI上で処理した命令と画素を使います。確認した`GUID.Data1`はRGBが `a4665c60`、HALが `84e63de0` で、後者だけが `D3DDEVCAPS_HWRASTERIZATION` を返しました。

## どこで描くか

1. [ゲストのプログラム](../../Tests/RS/RS2D/XPDM/guest.c)がWindowsの `DDRAW.DLL` を通してビデオメモリのサーフェスと `IID_IDirect3DHALDevice` を作ります。RS3D専用APIを呼ばず、WindowsのDLLも置き換えません。
2. [表示ドライバ](../../Tests/RS/RS2D/XPDM/d3d.inc)が[描画コンテキスト](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/d3dhal/nc-d3dhal-lpd3dhal_contextcreatecb)に色面と任意の奥行き面を関連付けます。[DrawPrimitives2](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/d3dhal/ns-d3dhal-_d3dhal_drawprimitives2data)の命令列・頂点の長さを検査してから[三角形に変換](../../Tests/RS/RS2D/XPDM/dp2.h)します。
3. [ミニポート](../../Tests/RS/RS2D/XPDM/bridge.c)は起動済みの[試験用WDMドライバ](../../Tests/RS/RS2D/XPDM/card.c)を介してボードに送ります。通常のPCIと同じコマンドFIFO、RGB565と16ビットの奥行き面を使います。デスクトップに表示中の画面は切り替えません。
4. 完成した裏面を読み戻し、Windowsの色面へ変換します。奥行き面があれば同時に返します。頂点色の試験ではWindowsでロックしたサーフェスをGDIで表示します。テクスチャの試験では[DirectDrawのBlt](https://learn.microsoft.com/en-us/windows/win32/api/ddraw/nf-ddraw-idirectdrawsurface7-blt)を使い、ウィンドウに関連づけたクリッパーを経由してプライマリサーフェスへ転送します。最終フレームはMacから取り出したデスクトップ上でも内側の307,200画素を照合します。

### 転送だけを変える

通常の転送では、ゲストがPCIのリニアフレームバッファから2画素ずつ読みます。[一括転送](../../Sources/NP2Core/rs/voodoo2/transfer.h)では、描画完了を待ち、ボードの枚数とSLIの組、裏面、ピッチ、転送先が画面外の割当領域に収まることを検査します。両ボードの検査を終えてから偶数行と奇数行をつなぎます。RSの[表示アダプタ](../../Sources/NP2Core/rs/display.c)からのみ拡張命令を有効にします。対象はNPDISPの1024×768表示とVoodoo2を同時に使う場合です。画面外への書き込みも状態保存に含め、次にウィンドウを転送するときまでデスクトップは更新しません。未対応のときは同じ描画結果をPCI経由で読みます。

M4 Maxで12フレームを描き、最初の表示完了から最後の表示完了までに進んだ**ゲストの画面更新回数**を測りました。小さい値ほど早く表示できました。起動時間・実時間のFPS・Metal単体の性能はこの表からは算出できません。

| カードと描画 | 頂点の送り方 | PCI読み戻し | 一括転送 |
|---|---|---:|---:|
| 1枚、CPU | 奥から手前へ | 446 | 55 |
| 1枚、CPU | 逆順、インデックス＋Z16 | 614 | 55 |
| 2枚SLI、Metal | 奥から手前へ | 448 | 57 |
| 2枚SLI、Metal | 逆順、インデックス＋Z16 | 617 | 59 |

- 最初に128×96のサーフェスを緑に塗り、青でクリアした後に赤い三角形を描きます。中心、隅に加え、HALで描いた12,288画素を辺の式から独立に計算して照合します。
- 81個の立体は計486個の三角形です。先に `DrawPrimitive` で全体をまとめて送るフレームと面ごとに送るフレームを交互に実行します。次に `DrawIndexedPrimitive` で順番を反転し、手前の三角形が残るようZ16で比較します。1フレームごとに2経路の色を全画素照合し、奥行きもボードの補助面とWindowsの奥行き面で突き合わせます。
- 各転送方法で12組の画像が一致し、転送方法を切り替えても12枚とも同じでした。SLIでは24回の描画をCPUでも再実行し、両カードのレジスタ・メモリ・カウンタが全バイト一致しました。最後のスクリーンショットは1枚のCPU描画とも一致しました。

### テクスチャとDirectDraw

同じ12組で、Metalを使い、テクスチャの送信を含めて測った結果です。ウィンドウへの表示方法も上の表から変わっています。各実行でDirectDrawの転送24回、両方向の全画素、MetalとCPUの全バイトを照合しました。

| カード | 頂点の送り方 | PCI読み戻し | 一括転送 |
|---|---|---:|---:|
| 1枚 | 奥から手前へ | 536 | 154 |
| 1枚 | 逆順、インデックス＋Z16 | 702 | 155 |
| 2枚SLI | 奥から手前へ | 538 | 155 |
| 2枚SLI | 逆順、インデックス＋Z16 | 703 | 158 |

- `--texture` を付けると、[Windowsが割り当てるハンドル](https://learn.microsoft.com/en-us/windows/win32/api/ddrawint/nc-ddrawint-pdd_createsurfaceex)とRGB565の画像領域を対応させ、[ステージ0の設定](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/d3dhal/ns-d3dhal-_d3dhal_dp2texturestagestate)に従って画像を使います。破棄時に対応を解除します。テクスチャと色・奥行き面の重なりは拒否します。
- 各フレームの途中で画像を切り替えることはできません。試験では連続した描画の半分を終えたところで、同じサーフェスに画像を上書きします。両カードのTMUの128 KiBと画像を毎回比較し、古い色が残っていないかを確認します。
- カーネル内では浮動小数点演算を避け、透視補正用の座標を整数で作ります。[単体試験](../../Tests/RS/RS2D/XPDM/check.c)で131,072組を比較し、非数や範囲外の値を拒否することも確認します。
- 当初は三角形を正しく描いても、最後の表示が `0x80004001` で止まりました。実ゲストで[DD_BLTDATA](https://learn.microsoft.com/en-us/windows/win32/api/ddrawint/ns-ddrawint-dd_bltdata)を見ると、`DDBLT_ROP` で渡されたコピーの値は `0x00cc0000` でした。これと `SRCCOPY`（`0x00cc0020`）を受け付け、同じ大きさの矩形だけを転送します。

## 再現方法

リポジトリ直下で `Scripts/test-rs-xpdm --check` を実行すると、Windowsなしで命令列、頂点の範囲、奥行き変換、転送先、SLIの検査をAddressSanitizerとUndefinedBehaviorSanitizerで実行できます。

実際にゲストを起動するにはXcode、[LLVM-MinGW](https://github.com/mstorsjo/llvm-mingw/releases/tag/20261215)、Microsoftの[DDIヘッダ3点](https://github.com/microsoft/win32metadata/tree/d6d7983138d82991cdaf76f855dc0ab3b70bb8a5/generation/WinSDK/RecompiledIdlHeaders/um)、[PCI対応のHDI](windows2000-pci.md)を用意します。Xe10の800×600・16ビット画面で管理者に自動ログオンし、追加カードのドライバが未導入のものをシャットダウンして指定します。日本語版のドライバ確認ダイアログを識別して、複製に自作ドライバを導入します。

```sh
llvm="/path/to/llvm-mingw"
hdi="/path/to/Windows 2000 PCI.hdi"
headers="$(mktemp -d)"
rev=d6d7983138d82991cdaf76f855dc0ab3b70bb8a5
base="https://raw.githubusercontent.com/microsoft/win32metadata/$rev/generation/WinSDK/RecompiledIdlHeaders/um"
for header in d3dnthal.h ddrawint.h dvp.h; do
    curl --fail --location "$base/$header" --output "$headers/$header" || break
done

Scripts/test-rs-xpdm --llvm-mingw "$llvm" --ddi-headers "$headers"
Scripts/test-rs-xpdm --llvm-mingw "$llvm" --ddi-headers "$headers" --hdi "$hdi" --cards 0
Scripts/test-rs-xpdm --llvm-mingw "$llvm" --ddi-headers "$headers" --hdi "$hdi" \
    --cards 1 --cpu --compare-transfer
Scripts/test-rs-xpdm --llvm-mingw "$llvm" --ddi-headers "$headers" --hdi "$hdi" \
    --cards 2 --verify-metal --compare-transfer --png "$headers/guest.png"
Scripts/test-rs-xpdm --llvm-mingw "$llvm" --ddi-headers "$headers" --hdi "$hdi" \
    --cards 2 --texture --verify-metal --compare-transfer --png "$headers/texture.png"
```

[スクリプト](../../Scripts/test-rs-xpdm)はヘッダのSHA-256と生成物のインポート先を検査します。HDI指定がなければ、ホスト単体試験とゲスト用ファイルのビルドまでです。`--frames` で各経路のフレーム数を2〜240に変更できます。`--png` は新規ファイルに限ります。デスクトップ全体が写るため、私用のアイコンなどに注意してください。HDIは毎回新しく複製して試験後に破棄し、入力のSHA-256も再確認します。

## 通常のRSアプリで試す

上で用意した `llvm` と `headers` を使い、次のコマンドをリポジトリ直下で実行します。入力例はPCIを使わずに導入したXe10の仮想HDDです。**既にPCIで起動できる場合は `--prepare-pci` を外します。** PCIを切り替えるだけでは、起動時にSTOP 0x7Bになることがあります。追加のVoodoo2ドライバが入っていない、終了済みのディスクから始めます。

```sh
src="/path/to/Windows 2000 Xe10.hdi"
disk="/path/to/Windows 2000 Direct3D 7.hdi"
Scripts/build-mac --test
Scripts/test-rs-xpdm --llvm-mingw "$llvm" --ddi-headers "$headers" \
    --hdi "$src" --prepare-pci --cards 2 --save-d3d7-hdi "$disk"
Scripts/build-rs-voodoo2 --llvm-mingw "$llvm" --d3d7 --output out/NP2A-RS-D3D7.hdm
open -n -a "$PWD/out/NP2A-RS.app" "$disk" --args \
    --windows-2000 "$disk" --display npdisp --pci --voodoo2 2
```

1. 保存先は自分だけが使えるフォルダの未使用のファイル名にします。HDIにはWindowsの登録情報が残ります。1枚で試す場合は `--cards` と `--voodoo2` の両方を `1` にします。
2. `--save-d3d7-hdi` を指定したときだけ、RS専用のRS2D表示ドライバとカーネルからのみVoodoo2を操作するRS3Dドライバを複製に導入します。どちらも未署名の試作で、スクリプトは対象の署名確認に自動応答します。再起動後の複製をさらにコピーし、通常のRSアプリで描画を照合してから、検査前のディスクを保存します。
3. Windows起動後にフロッピーの1番に `NP2A-RS-D3D7.hdm` を入れ、`A:\RSHAL.EXE` を実行します。デモのディスクにはドライバやインストーラーはありません。スペースまたはクリックで停止と再開、Cで配色変更、0で最初の画面に戻って停止、Escで終了します。

## 実装で分かったこと

- [デバイス記述](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/d3dhal/ns-d3dhal-_d3ddevicedesc_v1)だけを返す初期版ではRGBデバイスしか見えませんでした。DirectX 7用のコールバック群、`GetDriverState`、拡張能力、`DrawPrimitives2Ex` などをそろえて初めてHALで動作しました。個々の必須条件は切り分けていません。
- この環境では `GUID_ZPixelFormats` に16ビット形式を1件返した試作でHALが消えました。メモリ残量や長さだけの問い合わせへの応答を変えても同様でした。拡張問い合わせは未対応として `DDBD_16` を告知すると、Windows側で `EnumZBufferFormats`、奥行き面の作成・添付・読み出しまで成功しました。作成時には実際のフォーマットも検査します。
- [プロセスへのマッピング](https://learn.microsoft.com/en-us/windows/win32/api/ddrawint/nc-ddrawint-pdd_mapmemory)の解除では、同じプロセスでも別のハンドルを受け取りました。PIDとアドレスを照合し、解除時のハンドルを使います。大きな描画ではユーザーメモリの頂点、小さい描画ではシステムメモリ面内の頂点を受け取る場合があります。両経路のバイト範囲と寿命を検査します。
- 表面を読んでいた初期版では黒い矩形になりました。FIFOを有効にする前に裏面を指定し、Zの読み戻しへ切り替えるときはFIFO経由で選択し直します。影の色がRGB565で背景と同じ値になる画素もあるので、塗られたかどうかの判定には奥行きを使います。

## 適用範囲

描画先は1つの画面外サーフェスです。変換済み頂点、最大512個の不透明な三角形、フラットまたはグーローシェーディング、全面クリア、任意の16ビット奥行き面と `LESS` 比較を対象にします。テクスチャはローカルビデオメモリの256×256・RGB565を1枚、繰り返しと線形補間、ミップマップなしで使用できます。アルファ合成、フォグ、ステンシル、複数コンテキスト、実際のゲームの動作はこの試験の対象外です。

通常のRSアプリには計測用CPUIDやゲストドライバを同梱しません。保存用のドライバはRSのCPU名、NPDISPの識別子とPCIのサブシステムIDを確かめます。計測用ドライバは専用コアを要求します。NP21/Wやmainへは、PCIの機能番号の修正と独立した試験方法から評価できます。[移植単位](port.md)を参照してください。
