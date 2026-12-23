# Windows 2000のDirect3D 7からVoodoo2を使う実験

[Direct3D 8を使う場合の手順](windows2000-dx8.md) · [Xe10を使う場合の手順](rs3d.md)

**PC-9821版Windows 2000の試験用複製で、標準のDirect3D 7から仮想Voodoo2の描画を確認しました。** 自作の表示ドライバRS2DにDirectDrawとDirect3Dの処理を追加し、PCI側はRS3Dが担当します。通常のRSアプリで試すには、NPDISP用の自作ドライバを入れた専用の仮想HDDを作ります。[Xe10画面のまま専用デモを試す方法](rs3d.md)もあります。ドライバの組み合わせが違うため、別々の複製を使ってください。

[![通常のNP2A-RSで動くDirect3D 7のデモ「Tiles」](../images/rs3d-tiles.png)](../images/rs3d-tiles.png)

[「Tiles」のソース](../../Guest/Windows2000/Voodoo2/d3d7/demo.c)はDirectDrawとDirect3D 7の公開APIで描画します。1枚と2枚SLIでそれぞれ、署名済みのMacアプリから2 CPUで起動し、最初の静止画の内側307,200画素が基準画像と一致しました。**Fで全画面、Mで陰影のオン・オフを切り替えられます。** [セットアップ用フロッピーでの導入](#セットアップ用フロッピーでの導入)または[Mac側からの自動導入](#通常のrsアプリで試す)を選べます。

### デバイスマネージャーで2枚を確認する

[![Windows 2000で動作中のNPDISPとPCIのVoodoo2 2枚、2枚目のプロパティ](../images/rs3d-pci.png)](../images/rs3d-pci.png)

「サウンド、ビデオ、およびゲーム コントローラ」に同名のカードが2枚並びます。プロパティの場所はPCIバス0のデバイス12と13（`00:0c.0` と `00:0d.0`）です。「ディスプレイ アダプタ」にあるNPDISPがデスクトップを表示します。2枚を使うときも、Direct3Dの描画デバイスは1つです。

### WindowsのDirectX診断ツール

[![Windows 2000のDirectX診断ツールでDirectDrawとDirect3Dの試験を完了](../images/rs3d-dxdiag.png)](../images/rs3d-dxdiag.png)

[![Direct3Dのハードウェアテストで回転する立方体](../images/rs3d-dxdiag-cube.png)](../images/rs3d-dxdiag-cube.png)

Windows 2000で「ファイル名を指定して実行」から `dxdiag` を開き、「ディスプレイ」タブを選びます。DirectDrawのテストでは白黒の模様、ウィンドウ内と全画面で動く四角を確認します。Direct3Dのテストではソフトウェア、次にハードウェアで立方体の回転を確認します。各確認画面には実際に見えた結果を答えてください。上の画面は2枚SLIでの結果です。診断の合格が個々のゲームの動作を保証するわけではありません。

DirectX 7の診断中に、[仮想ボード](../../Sources/NP2Core/rs/voodoo2/raster.h)の累積値も確認しました。ソフトウェアのテストでは三角形と画面の読み戻しがともに0のままです。ハードウェアのテストでは200回の読み戻しがあり、各ボードが913個の三角形を受け取りました。2枚は偶数行で35,204,119、奇数行で35,204,332フラグメントを描き、合計は1枚で描いた70,408,451と一致しました。これはゲストのHALとSLIの動作確認です。Mac側では小さな描画をCPUでも処理するため、[Metalの利用状況](voodoo2.md#metalの処理範囲)は別に測定しています。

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
3. [ミニポート](../../Tests/RS/RS2D/XPDM/bridge.c)は起動済みの[試験用WDMドライバ](../../Tests/RS/RS2D/XPDM/card.c)を介してボードに送ります。通常のPCIと同じコマンドFIFO、RGB565と16ビットの奥行き面を使います。表示中の面には描き込みません。
4. 完成した裏面を読み戻し、Windowsの色面へ変換します。奥行き面があれば同時に返します。頂点色の試験ではWindowsでロックしたサーフェスをGDIで表示します。テクスチャの試験では[DirectDrawのBlt](https://learn.microsoft.com/en-us/windows/win32/api/ddraw/nf-ddraw-idirectdrawsurface7-blt)を使い、ウィンドウに関連づけたクリッパーを経由してプライマリサーフェスへ転送します。最終フレームはMacから取り出したデスクトップ上でも内側の307,200画素を照合します。

[ミニポート](../../Tests/RS/RS2D/XPDM/video.inc)は最初の描画でボードを開き、同じ描画コンテキストの間はハンドルを保持します。以前は毎回PnPの機器一覧を読み、PCI機器を開いてモードを設定していました。現在は試し描き1回、通常描画12回、Z付き描画12回と追加のZ試験10回で計3組です。描画の終了時、エラー時、モード変更時は従側から[閉じます](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/nf-wdm-zwclose)。利用側のプロセスのハンドルやデータへのポインタは持ち越しません。

### 転送だけを変える

通常の転送では、ゲストがPCIのリニアフレームバッファから2画素ずつ読みます。[一括転送](../../Sources/NP2Core/rs/voodoo2/transfer.h)では、描画完了を待ち、ボードの枚数とSLIの組、裏面、ピッチ、転送先が画面外の割当領域に収まることを検査します。両ボードの検査を終えてから偶数行と奇数行をつなぎます。RSの[表示アダプタ](../../Sources/NP2Core/rs/display.c)からのみ拡張命令を有効にします。32ビットデスクトップでは1024×768の表示領域の後ろに転送します。16ビットではプライマリと裏面が入れ替わるので、[現在表示中の範囲](../../Sources/NP2Core/rs/voodoo2/xpdm.h)との重なりを毎回検査します。画面外への書き込みも状態保存に含め、次にウィンドウを転送するときまでデスクトップは更新しません。未対応のときは同じ描画結果をPCI経由で読みます。

M4 Maxで12フレームを描き、最初の表示完了から最後の表示完了までに進んだ**ゲストの画面更新回数**を測りました。小さい値ほど早く表示できました。起動時間・実時間のFPS・Metal単体の性能はこの表からは算出できません。

| カードと描画 | 頂点の送り方 | PCI読み戻し | 一括転送 |
|---|---|---:|---:|
| 1枚、CPU | 奥から手前へ | 429 | 47 |
| 1枚、CPU | 逆順、インデックス＋Z16 | 602 | 49 |
| 2枚SLI、Metal | 奥から手前へ | 430 | 47 |
| 2枚SLI、Metal | 逆順、インデックス＋Z16 | 599 | 49 |

- 最初に128×96のサーフェスを緑に塗り、青でクリアした後に赤い三角形を描きます。中心、隅に加え、HALで描いた12,288画素を辺の式から独立に計算して照合します。
- 81個の立体は計486個の三角形です。先に `DrawPrimitive` で全体をまとめて送るフレームと面ごとに送るフレームを交互に実行します。次に `DrawIndexedPrimitive` で順番を反転し、手前の三角形が残るようZ16で比較します。1フレームごとに2経路の色を全画素照合し、奥行きもボードの補助面とWindowsの奥行き面で突き合わせます。
- 各転送方法で12組の画像が一致し、転送方法を切り替えても12枚とも同じでした。SLIでは次の追加試験を含む34回の描画をCPUでも再実行し、両カードのレジスタ・メモリ・カウンタが全バイト一致しました。

### 奥行き判定

- 16ビットのZを使います。Direct3Dの比較関数は `NEVER` から `ALWAYS` まで8種類です。関数番号から1を引くと、Voodoo2で「小さい・等しい・大きい」のどれを通すかを表す3ビットと一致します。描画ごとにFIFOから `fbzMode` と `zaColor` を変更し、前の描画の命令と混ぜません。
- [追加の10場面](../../Tests/RS/RS2D/XPDM/guest.c)では、奥行きを0.5に[クリア](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/d3dhal/ns-d3dhal-_d3dhal_dp2clear)し、0.25・0.5・0.75の3列に赤と緑の三角形を同じ深度で重ねます。8条件のほか、0と1でのクリアも検査します。Windowsがロックした色面と奥行き面を偶数行・奇数行で読み、ゲスト側で別に計算した値と照合します。

### テクスチャとDirectDraw

同じ12組で、Metalを使い、テクスチャの送信を含めて測った結果です。ウィンドウへの表示方法も上の表から変わっています。各実行でDirectDrawの転送24回、両方向の全画素、MetalとCPUの全バイトを照合しました。

| カード | 頂点の送り方 | PCI読み戻し | 一括転送＋Windows側で矩形コピー | 一括転送＋RS側で矩形コピー |
|---|---|---:|---:|---:|
| 1枚 | 奥から手前へ | 477 | 110 | 95 |
| 1枚 | 逆順、インデックス＋Z16 | 652 | 115 | 99 |
| 2枚SLI | 奥から手前へ | 477 | 110 | 95 |
| 2枚SLI | 逆順、インデックス＋Z16 | 649 | 115 | 99 |

左は `--compare-transfer` でVoodoo2からの一括読み出しだけを止めた場合です。中央は `--compare-blit` で最後の[矩形コピー](../../Sources/NP2Core/rs/nd2_rect.h)だけをWindowsに任せた場合、右は両方の処理をRSに任せた場合です。同じ条件でフレームを描く間に進んだゲストの画面更新回数を示しています。

- `--texture` を付けると、[Windowsが割り当てるハンドル](https://learn.microsoft.com/en-us/windows/win32/api/ddrawint/nc-ddrawint-pdd_createsurfaceex)とRGB565の画像領域を対応させ、[ステージ0の設定](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/d3dhal/ns-d3dhal-_d3dhal_dp2texturestagestate)に従って画像を使います。破棄時に対応を解除します。テクスチャと色・奥行き面の重なりは拒否します。
- `--modulate` では `--texture` の条件に加え、[D3DTOP_MODULATE](https://learn.microsoft.com/en-us/windows/win32/direct3d9/d3dtextureop) でテクスチャに頂点色を掛けます。ステージ0の [D3DTA_CURRENT と D3DTA_DIFFUSE](https://learn.microsoft.com/en-us/windows/win32/direct3d9/d3dta) は同じ入力を指します。引数の順序はどちらでも構いません。Windows 2000のDirect3D 7で1枚とSLIを比較し、通常とZ16付きの12組で全画素が一致しました。8種類の奥行き比較を含む各34画面で、MetalとCPUのカード内データも一致しました。
- 各フレームの途中で画像を切り替えることはできません。試験では連続した描画の半分を終えたところで、同じサーフェスに画像を上書きします。両カードのTMUの128 KiBと画像を毎回比較し、古い色が残っていないかを確認します。
- カーネル内では浮動小数点演算を避け、透視補正用の座標を整数で作ります。[単体試験](../../Tests/RS/RS2D/XPDM/check.c)で131,072組を比較し、非数や範囲外の値を拒否することも確認します。
- 当初は三角形を正しく描いても、最後の表示が `0x80004001` で止まりました。実ゲストで[DD_BLTDATA](https://learn.microsoft.com/en-us/windows/win32/api/ddrawint/ns-ddrawint-dd_bltdata)を見ると、`DDBLT_ROP` で渡されたコピーの値は `0x00cc0000` でした。これと `SRCCOPY`（`0x00cc0020`）を受け付け、同じ大きさの矩形だけを転送します。

### PCI転送をまとめたときの差

[RSのPCI書き込み](voodoo2.md#pciへの連続書き込み)の効果を `--compare-upload` で比較できます。パケット3を5個分の三角形にまとめる前に、SLIでテクスチャ付きの24画面を各2回描き、通常の書き込みに固定した別の起動と照合しました。FIFOの1,585,076バイトとテクスチャの6,266,512バイトをまとめて転送し、すべての画像が一致しました。最初と最後の表示の間隔は両方で通常156回、インデックスとZ16あり162回の垂直帰線でした。

| 描画 | 4バイトずつ | 一括転送 |
|---|---:|---:|
| 通常 | 22.53 ms | 22.00 ms |
| インデックス＋Z16 | 25.37 ms | 24.25 ms |

表はM4 Maxで連続する表示間のコアスレッドのCPU時間の中央値です。ゲスト実行と全画素の比較を含み、GPUの実行時間は含みません。測定ごとの揺れもあり、転送単体の短縮率を描画速度には適用できません。Metalの二重実行による照合は別の試験で有効にしています。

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
    --cards 1 --texture --verify-metal --compare-transfer --compare-blit
Scripts/test-rs-xpdm --llvm-mingw "$llvm" --ddi-headers "$headers" --hdi "$hdi" \
    --cards 2 --texture --verify-metal --compare-transfer --compare-blit --png "$headers/texture.png"
Scripts/test-rs-xpdm --llvm-mingw "$llvm" --ddi-headers "$headers" --hdi "$hdi" \
    --cards 2 --texture --frames 24 --compare-upload
Scripts/test-rs-xpdm --llvm-mingw "$llvm" --ddi-headers "$headers" --hdi "$hdi" \
    --cards 2 --modulate --verify-metal --compare-transfer --compare-blit
```

[スクリプト](../../Scripts/test-rs-xpdm)はヘッダのSHA-256と生成物のインポート先を検査します。HDI指定がなければ、ホスト単体試験とゲスト用ファイルのビルドまでです。`--frames` で各経路のフレーム数を2〜240に変更できます。`--png` は新規ファイルに限ります。デスクトップ全体が写るため、私用のアイコンなどに注意してください。HDIは毎回新しく複製して試験後に破棄し、入力のSHA-256も再確認します。

## セットアップ用フロッピーでの導入

**`NP2A-RS-D3D7-Setup.hdm` を持っている場合、フロッピーのビルドは不要です。** このディスクは未署名の自作ドライバ0.4、対話式セットアップ、デモを収録しています。PC-9821版Windows 2000の複製だけに使ってください。実機用の3dfxドライバ、Windows本体、試験の自動操作プログラムは含みません。

| ディスク | できること |
|---|---|
| `NP2A-RS-D3D7-Setup.hdm` | `RSSETUP.EXE` で導入と画面の設定、`RSHAL.EXE` でデモ |
| `NP2A-RS-D3D7.hdm` | 導入済みの環境で `RSHAL.EXE` を実行 |
| `NP2A-RS-RS3D.hdm` | [Xe10用の別構成](rs3d.md)。上の2枚とは別の仮想HDDで使用 |

1. Windowsを終了し、Xe10のまま**PCIで起動できるディスクを複製**します。Voodoo2やNPDISPのドライバが入っていないものを使います。PCIなしで導入した場合は、先に[ゲスト内のPCIドライバを有効にしたコピーを作ります](windows2000-pci.md)。PCIをオンにするだけでは `STOP 0x0000007B` で起動できなくなることがあります。
2. 「設定 → マシン → PCI」で「PCIバス」をオンにし、「Voodoo2（3D）」を「1枚・12 MB」か「2枚・SLI」にします。画面はCirrusのXe10のままにします。リセットして複製から起動し、Windowsに管理者でログオンします。
3. 「新しいハードウェアの検索ウィザード」が開いたら、各カードで「キャンセル」を選びます。ここでWindowsが再起動を求めた場合は「いいえ」にします。セットアップ用フロッピーを1番に入れ、`A:\RSSETUP.EXE` を実行します。
4. 枚数を確認して「はい」を選びます。署名の確認では「NP2A-RS Voodoo2 (Direct3D 7)」がカードごとに1回、「NP2A-RS NPDISP + Direct3D 7」が1回表示されます。自分で信頼できるビルドの場合だけ続行します。
5. 完了画面でフロッピーを取り出し、Windowsをシャットダウンします。「設定 → ディスプレイ → ウインドウアクセラレータ」で「NPDISP」を選び、再び起動します。カードの枚数は変えません。
6. 同じディスクで再び `A:\RSSETUP.EXE` を実行し、1024×768・32ビットへの変更を確認します。`A:\RSHAL.EXE` を開くとデモが始まります。

[セットアップのソース](../../Guest/Windows2000/Voodoo2/d3d7/setup.c)はWindows 2000で、RS専用のハードウェアID（`SUBSYS_5253121A` を含む）を持つPCIカードだけを扱います。[Windowsのドライバ選択機能](https://learn.microsoft.com/en-us/windows/win32/api/newdev/nf-newdev-updatedriverforplugandplaydevicesa)を使用し、強制更新や署名ポリシーの変更は行いません。以前のNPDISPの登録が残っていれば追加を止めます。元に戻すにはWindowsを終了し、導入前のマシン設定とディスクに戻します。

### フロッピーを自分でビルドする

[再現方法](#再現方法)の `llvm` と `headers` を用意して実行します。出力先には未使用の名前を指定します。フロッピーを作るだけならHDIは不要です。

```sh
Scripts/build-rs-voodoo2 --llvm-mingw "$llvm" --ddi-headers "$headers" \
    --d3d7-setup --output out/NP2A-RS-D3D7-Setup.hdm
```

### Tilesの操作

[![Mキーで陰影を付けたTilesの表示](../images/rs3d-tiles-light.png)](../images/rs3d-tiles-light.png)

| キー | 操作 |
|---|---|
| スペース、またはクリック | 一時停止と再開 |
| C | 4種類の配色を順に切り替える |
| M | テクスチャに頂点色を掛けて陰影を付ける。もう一度押すと元に戻る |
| F | 全画面とウィンドウの切り替え |
| 1 / 2 / 3 | 640×480 / 800×600 / 1024×768 の全画面。3はSLI専用で、1枚の場合はウィンドウに戻る |
| 0 | 陰影と配色を初期状態に戻し、最初のフレームで停止 |
| Esc | デモを終了 |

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
2. `--save-d3d7-hdi` では、複製に通常のRS用ドライバを導入します。表示は「NP2A-RS NPDISP + Direct3D 7」、PCIは「NP2A-RS Voodoo2 (Direct3D 7)」です。どちらも[バージョン0.4.0.0](../../Tests/RS/RS2D/XPDM/version.rc)の未署名の試作です。スクリプトは対象機器の署名確認に自動応答します。再起動後の複製をさらにコピーし、通常のRSアプリで描画を照合してから、検査前のディスクを保存します。
3. Windows起動後にフロッピーの1番に `NP2A-RS-D3D7.hdm` を入れ、`A:\RSHAL.EXE` を実行します。デモのディスクにはドライバやインストーラーはありません。[操作方法](#tilesの操作)はセットアップ用ディスクと共通です。

### 切り替え前のXe10を一覧から外す場合

Xe10からNPDISPに切り替えた複製では、Windowsに古いCirrusの登録が残り、[コード10](https://learn.microsoft.com/en-us/windows-hardware/drivers/install/cm-prob-failed-start)と表示されることがあります。上の作成コマンドに `--retire-xe10` を追加すると、[導入時の処理](../../Tests/RS/RS2D/XPDM/retire.inc)が複製内でだけ、Windowsの [DIF_REMOVE](https://learn.microsoft.com/en-us/windows-hardware/drivers/install/dif-remove) を呼びます。NPDISPが稼働中で、以前のXe10と合わせて表示アダプタが2件だけあり、各インスタンスID、サービス名、エラーの状態が検証環境と一致する場合に限ります。ドライバファイルは削除しません。指定しない場合や条件に合わない場合は登録を残します。

### 全画面での検証

[ゲストが列挙するモード](../../Tests/RS/RS2D/video.c)は1024×768・32ビットと、640×480／800×600／1024×768・16ビットです。1枚での3D描画の上限は800×600です。1024×768の3D描画には2枚必要です。Windowsの画面サイズと3D描画のサイズは別に選べます。

全画面では16ビット色を使います。Windowsから[モードの変更](https://learn.microsoft.com/en-us/windows/win32/api/winddi/nf-winddi-drvassertmode)と[表裏の入れ替え](https://learn.microsoft.com/en-us/windows/win32/api/ddrawint/nc-ddrawint-pdd_surfcb_flip)を受け、次に描く面のアドレスも更新します。フォーカスを失ったときや終了時はデスクトップに戻ります。

`--save-d3d7-hdi` の最終確認では、[通常のアプリの試験](../../Scripts/test-rs-app-win2000)に `--rshal-light` を指定します。診断ツールでの目視に加え、Mac側から撮った画像でウィンドウの内側と全画面の全画素を比較します。

```sh
Scripts/test-rs-app-win2000 --hdi "$disk" --display npdisp --pci --voodoo2 2 \
    --llvm-mingw "$llvm" --frames 32000 --rshal-fd 18500 --fast-until 18500 --rshal-light
```

- `--rshal-flip` はウィンドウと640×480全画面で2種類の配色を比較します。
- `--rshal-modes` は上の確認に加え、800×600と、SLIの1024×768を検査します。1枚で1024×768を選んだときはウィンドウに戻ることを確認します。
- `--rshal-light` はさらに、陰影を付けた状態で全画面に入り、ウィンドウに戻ってから陰影を消します。各段階でCPUの基準画像と比較します。

## 実装で分かったこと

- [デバイス記述](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/d3dhal/ns-d3dhal-_d3ddevicedesc_v1)だけを返す初期版ではRGBデバイスしか見えませんでした。DirectX 7用のコールバック群、`GetDriverState`、拡張能力、`DrawPrimitives2Ex` などをそろえて初めてHALで動作しました。個々の必須条件は切り分けていません。
- この環境では `GUID_ZPixelFormats` に16ビット形式を1件返した試作でHALが消えました。メモリ残量や長さだけの問い合わせへの応答を変えても同様でした。拡張問い合わせは未対応として `DDBD_16` を告知すると、Windows側で `EnumZBufferFormats`、奥行き面の作成・添付・読み出しまで成功しました。作成時には実際のフォーマットも検査します。
- [プロセスへのマッピング](https://learn.microsoft.com/en-us/windows/win32/api/ddrawint/nc-ddrawint-pdd_mapmemory)の解除では、同じプロセスでも別のハンドルを受け取りました。PIDとアドレスを照合し、解除時のハンドルを使います。大きな描画ではユーザーメモリの頂点、小さい描画ではシステムメモリ面内の頂点を受け取る場合があります。両経路のバイト範囲と寿命を検査します。
- 表面を読んでいた初期版では黒い矩形になりました。FIFOを有効にする前に裏面を指定し、Zの読み戻しへ切り替えるときはFIFO経由で選択し直します。影の色がRGB565で背景と同じ値になる画素もあるので、塗られたかどうかの判定には奥行きを使います。

## 適用範囲

描画先は1つの画面外サーフェスです。変換済み頂点、最大512個の不透明な三角形、フラットまたはグーローシェーディング、全面クリア、任意の16ビット奥行き面と8種類の比較を対象にします。奥行きを使う場合は書き込みも有効にして、1回の描画中は比較条件を固定します。テクスチャはローカルビデオメモリの256×256・RGB565を1枚、繰り返しと線形補間、ミップマップなしで使用できます。ステージ0でテクスチャをそのまま使う方法と、頂点色を掛ける方法に対応し、1回の描画中は切り替えません。アルファ合成、フォグ、ステンシル、複数コンテキスト、実際のゲームの動作はこの試験の対象外です。

通常のRSアプリには計測用CPUIDやゲストドライバを同梱しません。保存用のドライバはRSのCPU名、NPDISPの識別子とPCIのサブシステムIDを確かめます。計測用ドライバは専用コアを要求します。NP21/Wやmainへは、PCIの機能番号の修正と独立した試験方法から評価できます。[移植単位](port.md)を参照してください。
