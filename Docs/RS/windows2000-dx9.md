# Windows 2000でDirect3D 9のHALを試す

[RS-GPUの導入](rs-gpu.md) · [Direct3D 8の試験](windows2000-dx8.md) · [Windows版Glide](glide-windows.md)

PC-9821版Windows 2000 SP4上で、Microsoftの `Direct3DCreate9` から `D3DDEVTYPE_HAL` を開きます。[試験プログラム](../../Guest/Windows2000/Voodoo2/d3d9/demo.c)はシステムディレクトリの `d3d9.dll` を明示的に読み込みます。参照ラスタライザは使いません。`/hlsl` と `/hlslsw` に限り、Windows 内で HLSL をコンパイルするために `d3dx9_42.dll` を使います。ランタイムがなければエラーを表示して終了します。

Windowsのランタイムと表示ドライバの間のインターフェイスをDDIと呼びます。RS-GPU 0.7系はDirect3D 9の[以前のDDIを扱う経路](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/d3dhal/ns-d3dhal-_dd_getddiversiondata)を使います。0.8系では[DDI 9](#ddi-9の実験版)を選べます。両方で固定機能、頂点・ピクセルシェーダー1.1、単一のカラーターゲットとD16を検査します。対応するMac版では、0.8.6から頂点・ピクセルシェーダー2.0を、0.8.9から24ビット深度と8ビットのステンシルを、0.8.10からアルファを持つ描画先を、0.8.11から色とアルファの個別の合成を、0.8.12から両面ステンシルを、0.8.13からテクスチャの反転と境界色を試せます。0.8.14では[Glideの画素ごとの奥行き](glide-windows.md#画素ごとの奥行き)を追加しました。0.8.30では最大4枚への同時描画にも対応します。0.8.33と0.7.22から全画面の2倍と4倍を、0.8.34と0.7.23からウインドウ表示の2倍と4倍も試せます。0.8.43では頂点ごとの分岐を、0.8.46ではピクセルシェーダーの共通予算512スロットと一時レジスタ32個を使えます。0.8.47では画素ごとの条件付き書き込み、差分、テクスチャの参照時の勾配指定も使えます。0.8.48では整数と真偽値による静的な分岐と繰り返し、0.8.49では画素ごとの動的な分岐に対応しました。0.8.56 は[シェーダーモデル 3](#0856-のシェーダーモデル-3) を試せます。DirectX 9.0c の機能全体の互換性は検証中です。

## PC-9821版Windows 2000 SP4での導入記録

これは非公式の実験です。原本や常用環境に変更を加えず、いつでも破棄できるオフラインの複製を使いました。ゲストのキーボードの設定を一時的に変更するので、入力できなくなった場合は元のディスクから複製し直してください。手元の構成以外や実機での動作は確認していません。

[2003年のPC-9821とWindows 98 SEでの報告](https://weblabo.griffonworks.net/dorlog/2nddorcom/98maniacs/20715.html)を参考に、今回はWindows 2000で [GetKeyboardType](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-getkeyboardtype) の結果と、セットアップに付属する `DSETUP.DLL` の `DirectXSetupIsJapanNec` の戻り値を比較しました。オリジナルのセットアップ、DLL、CABを変更せずに試しました。

1. DirectX 8.1b、RS-GPU 0.7.12、256 MiB、2 CPUのWindows 2000 Professional SP4を正常終了して複製しました。使用したのは[Windows 2000で実行できるパッケージ](https://walbourn.github.io/not-so-direct-setup/)であるDirectX End-User Runtimes (February 2010) です。手元の `directx_feb2010_redist.exe` のSHA-256は `f6d191e89a963d7cca34f169d30f49eab99c1ed3bb92da73ec43617caaa1e93f` です。Microsoftの署名とタイムスタンプを確認し、使用許諾に同意した上で展開した一式を読み取り専用CDにしました。
2. 初期状態ではセットアップで互換性エラーが出ました。レジストリの `HKEY_LOCAL_MACHINE\SYSTEM\CurrentControlSet\Services\i8042prt\Parameters` で `OverrideKeyboardIdentifier` が `PC98_106KEY`、`LayerDriver JPN` が `kbdnec.dll`、`OverrideKeyboardType` が既存の DWORD 値 7 であることを確認しました。この条件に合わない場合はこの手順を使いません。
3. その複製だけで `OverrideKeyboardType` を 7 から 4 に変更し、Windowsを正常終了して起動し直しました。キーボードのドライバ、識別子、サブタイプ、言語の設定は変更しません。
4. **セットアップを実行する前に**、同じ値を 4 から 7 に戻して読み直しました。この時点で稼働中のキーボードの種類はまだ 4 です。次の起動で元に戻ります。
5. 同じセッションでCDの `DXSETUP.EXE` を実行しました。終了時の指示に従い再起動し、キーボードと機種判定が戻ったことを確認しました。`DirectXSetupGetVersion` は `00040009 00000388` を返しました。後半の値は十進で904です。

| 状態 | GetKeyboardType(0) / (1) | IsJapan | IsJapanNec |
| --- | --- | --- | --- |
| 変更前 | 7 / 0x0D01 | 1 | 1 |
| 一時設定で起動 | 4 / 0x0D01 | 1 | 0 |
| 導入と再起動の完了後 | 7 / 0x0D01 | 1 | 1 |

WindowsやDirectXを自動変更する処理はエミュレータにも表示ドライバにも入っていません。この確認に使った検証用HDDや再頒布パッケージは同梱していません。

`dxdiag` の「システム」には `NEC PC-98 シリーズ`、`PC-9821`、`DirectX 9.0c (4.09.0000.0904)` が同時に表示されました。「DirectX ファイル」では `ddraw.dll`、`d3d8.dll`、`d3d9.dll` がいずれも `5.03.0001.0904` でした。RS-GPU 0.7.13に更新して再起動すると「ディスプレイ」には `rs2d.dll`、DDIバージョン8、64.0 MB、DirectDrawとDirect3Dのアクセラレータが使用可能と出ます。PCIのためAGPテクスチャは使いません。

「DirectDraw のテスト」で白黒の同心長方形、ウインドウと全画面で移動する白い四角形を確認しました。「Direct3D のテスト」では7と8が640×480、9が800×600の16ビット表示でした。3回ともロゴの付いた立方体の角度が時刻ごとに変わることを確認してから、質問に「はい」と答えました。各試験後に1024×768のデスクトップが戻り、「注意」欄にはDirectDraw、Direct3D 7、8、9のすべてで成功と表示されました。これらは目視試験です。画素値は次の試験で別に確認します。

## DDI 9の実験版

上記のDirectX 9.0c環境を終了し、もう一度HDDを複製します。[ビルド環境とNT5用ヘッダー](windows2000-dx8.md#ドライバをビルドする)を準備し、未使用の出力先を指定します。

```sh
Scripts/build-rs-voodoo2 --rs-gpu-ddi9 \
    --llvm-mingw "$llvm" --ddi-headers "$headers" \
    --output "$WORK/rs-ddi9.hdm"
```

このFDには0.8.82の表示ドライバ、対話式セットアップ、Direct3D 8と9の試験プログラムが入ります。Microsoftのランタイムは含みません。[RS-GPUの手順](rs-gpu.md#導入手順)に沿って `A:\RSSETUP.EXE` で更新し、FDを取り出してWindowsを終了します。画面をRS-GPU、Voodoo2を「なし」で起動します。以前のドライバで試す場合は更新前の複製に戻します。従来の `--rs-gpu` で作るFDにはDDI 8版の0.7.46が入ります。両方とも[Glideの細部強調と縮小画像の合成](glide-windows.md#細部の強調と2個のtmuでの合成)、[画素ごとの霧](glide-windows.md#距離に応じた霧)、[Glide 2.1 と 3 の表示時の平滑化](glide-windows.md#glide-21-と-3-の表示時の平滑化)、[RGB565 への変換時のディザ](glide-windows.md#rgb565-への変換時のディザ)、[補助バッファのアルファ値](glide-windows.md#補助バッファのアルファ値)、[Glide 3 の画面切り替え履歴](glide-windows.md#glide-3-で画面の切り替え履歴を読む)、[Glide の画素数の照会](glide-windows.md#glide-の画素数)に対応します。

0.8.0は[Mac側に描画範囲の制限を問い合わせ](../../Tests/RS/RS2D/XPDM/ddraw.inc)、対応時に限り[DDI 9の機能を返します](../../Tests/RS/RS2D/XPDM/caps8.inc)。DirectX診断ツールの「ディスプレイ」で「DDI バージョン 9 またはそれ以上」を確認します。Mac側 `8e53e66` でDirect3D 7、8、9の立方体の回転を確認し、3つともテスト成功の表示に戻りました。同じ0.8.0の試作ディスクを旧版 `1ac6d3f` で起動すると、DDI 8の表示に戻り、後述の24画面の検査を通過しました。

### Direct3D 9の描画とリセット

- [頂点の並び](../../Tests/RS/RS2D/XPDM/declarations9.inc)と[頂点シェーダー](../../Tests/RS/RS2D/XPDM/functions9.inc)を別々に登録し、用途と番号で対応付けます。入力は0.8.3までの1ストリームから、0.8.4で最大8ストリームに増えました。頂点・ピクセルシェーダーの `def` と[アプリが設定した定数](https://learn.microsoft.com/en-us/windows/win32/direct3dhlsl/dx9-graphics-reference-asm-ps-registers-constant-float)を分け、シェーダーを変えた後や描画状態を復元した後の値を検査します。
- [カラーと深度の指定](../../Tests/RS/RS2D/XPDM/targets8.inc)は異なる命令で届きます。両方がそろう前に片側を切り替えると途中でサイズが合わなくなるので、次の描画や消去で組み合わせを検査します。
- 解像度や色深度の変更で描画用のコンテキストが作り直されても、管理テクスチャの元画像は生きています。[システムメモリ上の画像](../../Tests/RS/RS2D/XPDM/blits9.inc)はDirectDrawのローカルオブジェクトごとに区別し、[解放通知](https://learn.microsoft.com/en-us/windows/win32/api/ddrawint/nc-ddrawint-pdd_destroyddlocal)で破棄します。転送時に全ミップレベルの範囲を検査し、必要な行をコピーする間だけゲストOSにメモリの保護を依頼します。Mac側の非同期描画からアプリの仮想アドレスにはアクセスしません。

### 動的な更新を含む30画面の試験

`A:\RSDX9.EXE /ddi9` はハードウェア頂点処理、`A:\RSDX9.EXE /ddi9sw` はソフトウェア頂点処理です。DDI 9の機能を照会し、[6つの追加画面](../../Guest/Windows2000/Voodoo2/d3d9/dynamic.inc)で次の手順を試します。

1. 画面全体を深度0.25で消去します。描画範囲を狭め、その中だけ赤と深度1で消去します。
2. 動的テクスチャの一部を書き換えます。頂点と索引を最初は `DISCARD`、次に `NOOVERWRITE` で更新し、先頭の1頂点分を飛ばします。索引に加える頂点番号は1回目が−5、2回目が4です。
3. 描画範囲をステートブロックから復元して緑を描き、さらに別の範囲で青を描きます。最初の赤い領域の外側では深度検査でどちらも見えないはずです。中央128×128画素を独立した座標判定と照合します。

後述のMac側の試験に `--rsdx9-ddi9` を追加し、終了時刻を `--frames 17400` にします。ゲストで全491,520画素、最終画面で786,432画素を検査します。従来の24画面だけで終了すると、描画枚数と三角形の検査で失敗します。

ローカル署名したNP2A-RS通常版（Mac側 `8e53e66`、Windows側0.8.0）で、上記のディスクを試験ごとに複製して確認しました。

| Windowsの頂点処理 | Macの描画 | ゲストの一致画素 | 最終表示の一致画素 | Metal / CPUの三角形 |
| --- | --- | ---: | ---: | ---: |
| ハードウェア | Metal | 491,520 | 786,432 | 120 / 0 |
| ハードウェア | CPU | 491,520 | 786,432 | 0 / 120 |
| ソフトウェア | Metal | 491,520 | 786,432 | 120 / 0 |
| ソフトウェア | CPU | 491,520 | 786,432 | 0 / 120 |

各条件で30シーン、60回の描画、デバイスの再設定5回を完了しました。画素の不一致、コマンドの拒否、MetalからCPUへの再実行はすべて0件です。この照合は試験プログラムの描画を対象とします。一般のアプリケーションの描画結果については別途確認が必要です。

### 0.8.1の画面外の描画と転送

Mac側 `6301fe2` 以降で、描画範囲の制限と[画像の拡大縮小](../../Sources/NP2Core/rs/nd2.c)の両方に対応する場合にDDI 9を返します。ゲストとMacが共有するのはローカルビデオメモリ内の位置、画像の大きさ、行間隔、転送範囲です。システムメモリからの[部分転送](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/d3dhal/ns-d3dhal-_d3dhal_dp2surfaceblt)はゲスト内で完了します。

`A:\RSDX9.EXE /surface` はハードウェア頂点処理、`A:\RSDX9.EXE /surfacesw` はソフトウェア頂点処理です。30画面の試験に加えて各モードで[次の1画面](../../Guest/Windows2000/Voodoo2/d3d9/surface.inc)を試します。通常版の自動検査では `--rsdx9-fd 13900 --rsdx9-surfaces --frames 18000` を使用します。

1. 64×64の描画先を白で塗り、奥行きバッファを外して青い四角を描きます。元の描画先と奥行きバッファに戻し、画面外の画像の一部を赤にします。
2. システムメモリに作った47×49の画像から41×45の領域を、別の位置に転送します。`GetRenderTargetData` で64×64の全画素を読み戻します。余白に白が残った場合も失敗です。
3. [StretchRect](https://learn.microsoft.com/en-us/windows/win32/api/d3d9/nf-d3d9-idirect3ddevice9-stretchrect) で全体を最近傍で2倍に拡大し、青と赤の2画素だけを線形補間で8×8に拡大して重ねます。色ごとに最後に一度だけ丸めます。全128×128画素を検査して表示します。

画面外の画像を選択したまま表示を切り替えると、次の `SETRENDERTARGET2` で裏画面の番号を見失っていました。[表裏両方の番号](../../Tests/RS/RS2D/XPDM/targets8.inc)を切り替え時に記録します。画面間の転送は同じ形式のRGB565またはXRGB8888が対象です。圧縮画像の拡大縮小、色形式の変換、同じ画像内での拡大縮小は扱いません。

通常版（Mac側 `6301fe2`、Windows側0.8.1）で、各条件36画面、デバイスの再設定5回を確認しました。画面外の6回は表示前に描画先をメモリに書き戻すので、シーン終了命令の数は30回です。アプリケーションからの表示回数と区別して検査します。ソフトウェア頂点処理では、半画素ずらした四角の端をWindowsがクリップし、2枚の三角形をそれぞれ扇状に分割します。

| Windowsの頂点処理 | Macの描画 | ゲストの一致画素 | 最終表示の一致画素 | 描画回数 | Metal / CPUの三角形 |
| --- | --- | ---: | ---: | ---: | ---: |
| ハードウェア | Metal | 614,400 | 786,432 | 66 | 132 / 0 |
| ハードウェア | CPU | 614,400 | 786,432 | 66 | 0 / 132 |
| ソフトウェア | Metal | 614,400 | 786,432 | 72 | 144 / 0 |
| ソフトウェア | CPU | 614,400 | 786,432 | 72 | 0 / 144 |

すべて画素の不一致、拒否、再実行は0件でした。0.8.1と古いMac側 `8e53e66` の組み合わせではDDI 8を選び、従来の24画面で393,216画素が一致しました。

### 0.8.2のピクセルシェーダー1.2と1.3

起動時にMac側が対応を返すと、DDI 9版でピクセルシェーダー1.3を利用できます。頂点シェーダーは1.1です。[命令表](https://learn.microsoft.com/en-us/windows/win32/direct3dhlsl/dx9-graphics-reference-asm-ps-instructions-ps-1-x)に沿って `cmp`、`dp4`、`texreg2rgb`、`texdp3`、`texdp3tex`、`texm3x3`、[`texm3x2depth`](https://learn.microsoft.com/en-us/windows/win32/direct3dhlsl/texm3x2depth---ps) を追加しました。この版のテクスチャは4段までです。1.2と1.3の命令列の先頭にはバージョン番号を付け、[WindowsとMacの両方](../../Sources/NP2Core/rs/voodoo2/pixel_program8.h)で命令数、レジスタ、行列の並びを調べます。従来の1.1の命令列は変更しません。

`A:\RSDX9.EXE /ps13` と `A:\RSDX9.EXE /ps13sw` は、上記の36画面に[6画面の検査](../../Guest/Windows2000/Voodoo2/d3d9/ps13.inc)を追加します。通常版の自動検査では `--rsdx9-fd 13900 --rsdx9-ps13 --frames 18600` を使います。

1. 深度0.5に消去した画面に、頂点の深度が0.875の赤い四角を描きます。シェーダーで深度を左から右へ変化させます。頂点の深度で先に隠面消去すると赤は全く見えません。
2. 深度0.375の四角を重ね、行列と4成分の内積を計算して色を選びます。中央128×128画素の左48列が赤、残りの80列は上半分が青、下半分が緑になることを整数座標で検査します。
3. Mac側では別に、[索引付きの32,768枚の三角形](../../Tests/RS/RS2D/XPDM/test-metal-mesh8.inc)で、頂点シェーダーから座標を渡します。描画先の深度を8192で初期化し、左端から65列だけが手前か同じ深度になることを全画素で確認します。16ビットと32ビットのMetal描画、32ビットのCPU再実行で色とD16が一致しました。

通常版でハードウェア／ソフトウェア頂点処理とMetal／CPU描画を組み合わせた4通りを確認しました。各回でデバイスの再設定5回、42画面、ゲスト側712,704画素、Mac側の最終画面786,432画素の検査に合格しました。描画要求の拒否とCPU再実行はともに0件です。同じドライバでDirect3D 8の18画面とGlide 3の6画面も一致しました。1.3の照会に未対応の旧Mac版でも `/surface` は1.1で36画面、614,400画素が一致し、`/ps13` は未対応を返しました。

### 0.8.3のピクセルシェーダー1.4と固定機能の6段

Mac側 `41c5bea` 以降では、ピクセルシェーダーの[2段階の演算](https://learn.microsoft.com/en-us/windows/win32/direct3dhlsl/phase---ps)と6段のテクスチャを試せます。頂点シェーダーは1.1です。[命令の読み取り](../../Sources/NP2Core/rs/voodoo2/pixel_program14.h)はWindowsとMacで共通です。1.3以前の命令列と区別し、各段階でテクスチャ命令6個、算術命令8スロットまでを検査します。

- [`texld`](https://learn.microsoft.com/en-us/windows/win32/direct3dhlsl/texld---ps-1-4)は書き込み先の番号でテクスチャを選びます。座標は別の番号の入力や、前段で計算した値も使えます。後段の読み取りを始める前に、6個の一時レジスタのRGBを保存します。同じレジスタに上書きする命令が先にあっても、座標は変わりません。
- [`texcrd`](https://learn.microsoft.com/en-us/windows/win32/direct3dhlsl/texcrd---ps)、[`bem`](https://learn.microsoft.com/en-us/windows/win32/direct3dhlsl/bem---ps)、[`texdepth`](https://learn.microsoft.com/en-us/windows/win32/direct3dhlsl/texdepth---ps)を実装しました。フィルターやミップマップの選択に画素間の差が必要なときは、前段の演算や射影除算を隣の画素にも適用します。
- 1.4と固定機能の5・6段では、6組のテクスチャ座標を受け取ります。Mac側 `41c5bea` ではCPUで頂点を投影してからMetalに渡します。後に[頂点シェーダーを使う索引付きの描画](rs-gpu.md#頂点シェーダーの同じ面にピクセルシェーダー11と14を重ねる)にも対応しました。Metalの送信が失敗した場合は、保存した入力を使ってCPUで描き直します。

[Direct3D 9の仕様](https://learn.microsoft.com/en-us/windows/win32/api/d3d9caps/ns-d3d9caps-d3dcaps9)では、プログラムで使えるサンプラー数はシェーダーの版で決まります。手元のWindows 2000では、固定機能の上限を4段にしたまま1.4を申告すると、6段に割り当てたテクスチャのうち、ドライバに届く設定が先頭4段だけでした。固定機能でも6段を実装し、両方で6段を使えるようにすると、後の2段も届きました。

`A:\RSDX9.EXE /ps14` と `A:\RSDX9.EXE /ps14sw` は、上記の42画面に[12画面の検査](../../Guest/Windows2000/Voodoo2/d3d9/ps14.inc)を追加します。通常版では `--rsdx9-fd 13900 --rsdx9-ps14 --frames 19000` を使います。`--gpu-log` に未使用のファイル名を指定すると、シェーダー描画36回、そのうち2段階の計算12回、深度の書き換え12回、6枚の同時参照6回を照合します。これらは重複して数えます。

1. 固定機能で6段を掛け合わせ、上半分は5段目、下半分は6段目の座標だけを変えます。下半分は左右を反転させます。
2. 初めに描く黄色い四角の深度を `r5.r / r5.g` で置き換えます。上から重ねる四角は最初の5段の色を計算し、6段目の座標を前段で作り、`texld r5, r5_dz` で参照します。黄色が残る左48列、残りの4色の位置を検査します。

Mac側 `41c5bea` のローカル署名済み通常版で、Windowsのハードウェアとソフトウェアの頂点処理をそれぞれMetalとCPUで試しました。4通りとも5回の再設定を経て、54画面でゲストの909,312画素とMacの最終表示786,432画素がすべて一致しました。シーン終了は48回で、ハードウェア頂点処理では102回の描画で204枚、ソフトウェア頂点処理では108回の描画で216枚の三角形を処理しました。同じ構成でDirect3D 8の18画面（479,232画素と26,624画素）とGlide 3の6画面（196,608画素と32,768画素）も一致しました。6試験とも描画命令の拒否と再実行は0件でした。

別に、3DMark2001 SE ProでAdvanced Pixel Shaderだけを選び、同じMac側のコアで比較しました。0.8.0では1画面45回の描画のうち44回、0.8.3では44回のうち43回がピクセルシェーダーです。0.8.3の水面では1画面に1回、8,554枚の三角形に対して `bem` と2段階の計算を使う1.4のシェーダーが届きました。水面の描画中に記録した7,460画面すべてでこの2段階の計算を実行し、命令の拒否と再実行は0件でした。舟や桟橋の反射と水中の魚を目視しました。全画素を実機と比較した結果ではありません。

**Macの旧版で試すときは、Windowsを正常終了してからHDDの複製を起動してください。** 新版で保存した実行中のWindowsを旧版に読み込むと、ゲストに新版の機能情報が残り、描画に失敗することがあります。0.8.3を入れたHDDを1.3までのMac版で起動すると `/ps13` で42画面、1.1までのMac版で起動すると `/surface` で36画面が一致しました。旧版の計測には、新しい機能を照会したときの拒否も含まれます。

### 0.8.4の頂点シェーダー2.0

`A:\RSDX9.EXE /vs20` と `A:\RSDX9.EXE /vs20sw` で、上記の検査に[2種類の画面](../../Guest/Windows2000/Voodoo2/d3d9/vs20.inc)を加えます。前者はハードウェア頂点処理でRSに変換を依頼し、後者はMicrosoftのソフトウェア頂点処理を使います。どちらもピクセル処理はHALです。

- 8本の頂点バッファを別々のオフセットと間隔で読み、最後の6本の値から `oFog` を作ります。反射色のアルファは128、霧の係数は−0.5から1.5です。霧を頂点で0～1に丸めたり、反射色と同じ場所に格納したりすると、中央の濃淡が変わります。
- `c252` から `c255` の行列で位置を求めます。`i15` によるループ中の相対参照と、`b15` による分岐で `mova` を使った相対参照を組み合わせて色を決めます。各画面で近い面の後ろにもう1枚重ねて、深度も検査します。

今回のWindows 2000 SP4とDirectX 9.0cでは、[機能の照会](../../Tests/RS/RS2D/XPDM/caps8.inc)で `MaxStreams` を8以上にし、かつ `_NT_D3DPMISCCAPS_FOGINFVF` を返す必要がありました。片方だけを外した試験でも `GetDeviceCaps` が失敗しました。ソフトウェア頂点処理では、実際に `0x21c4` の頂点形式で反射色の直後に32ビットの浮動小数点の霧が届きました。RSではクリッピングと補間の間もこの値を保持し、画素で適用するときに範囲を制限します。別の試験で、画面の外に出る三角形の平坦着色と補間着色を両方試し、Metalと送信失敗時のCPU再描画で計131,072画素を照合しました。

[命令列](../../Sources/NP2Core/rs/voodoo2/program20.h)はゲストとMacの両方で検査します。`vs_2_0` の[命令](https://learn.microsoft.com/en-us/windows/win32/direct3dhlsl/dx9-graphics-reference-asm-vs-instructions-vs-2-0)に対し、浮動小数点定数256組、整数定数16組、真偽値16個、一時レジスタ12組を用意します。[静的な分岐と繰り返し](https://learn.microsoft.com/en-us/windows/win32/direct3dhlsl/dx9-graphics-reference-asm-vs-instructions-flow-control)については、描画の前に定数から実行経路をたどります。格納は256命令スロット、実行は65,535スロットに制限します。[複数のバッファ](../../Sources/NP2Core/rs/voodoo2/gather9.h)から宣言に必要な範囲だけを読み、[頂点の変換](../../Sources/NP2Core/rs/voodoo2/vertex_program20.h)はMacのCPUで実行します。ピクセル処理には引き続きMetalを使えます。動的な分岐や頂点テクスチャの読み出しには対応していません。

**画面モードを変えた後の黒画面**も修正しました。ソフトウェア頂点処理で16ビットから32ビットに切り替えた後、描画先の変更命令がドライバに届く前に、古い描画先と同じ番号の頂点バッファが作られて解放されました。旧処理はこの時点で描画用の状態をすべて破棄していました。[Microsoftの解放通知の仕様](https://learn.microsoft.com/en-us/windows/win32/api/ddrawint/nc-ddrawint-pdd_createsurfaceex)に合わせ、`CreateSurfaceEx` によるシステムメモリの解放と `DdDestroySurface` によるビデオメモリの解放を区別します。

修正後の非公開の検証用ディスクで、両方の頂点処理を順に試しました。各回とも再設定5回、66画面、ゲスト側1,105,920画素が一致しました。両方を合わせた描画は258回、三角形516枚で、拒否と再描画は0件でした。頂点シェーダー1.1までのMac版で同じドライバ入りのHDDを電源投入から起動し、`/ps14` の54画面、909,312画素も確認しました。旧版は新機能への問い合わせを14回拒否します。

### 0.8.5の管理テクスチャと縮小画像

対応するMac版と組み合わせると、DDI 9の2Dテクスチャは縦横それぞれ1～2,048画素を使えます。2のべき乗以外の寸法でも、端での繰り返し、負の座標、線形補間、圧縮形式、縮小画像の選択に対応します。キューブマップの面は引き続き1辺が2のべき乗の正方形です。旧版のMacでは[機能の照会](../../Tests/RS/RS2D/XPDM/ddraw.inc)によって従来の寸法制限に戻ります。

Windows 2000 SP4のDirect3D 9.0cでは、[管理テクスチャ](https://learn.microsoft.com/en-us/windows/win32/direct3d9/managing-resources)のすべての段を作ると、システムメモリ上には1×1まで揃うのに、ビデオメモリ側には先頭だけが要求される場合がありました。11×7の例では、アプリで段数を0か4にするとビデオメモリ側は1段、2か3にすると指定通りの段数でした。128×128でも、8段を指定すると1段だけになりました。これでは、[共通する段の転送](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/d3dhal/ns-d3dhal-_d3dhal_dp2texblt)だけでは縮小時にも先頭の絵を使い続けてしまいます。

[表示ドライバ](../../Tests/RS/RS2D/XPDM/d3d.inc)は、同じDirectDrawオブジェクトに対応する縮小画像が登録されている場合、ロックできないローカルテクスチャの作成時に[DirectDrawに必要な行数を指定](https://learn.microsoft.com/en-us/windows/win32/api/ddrawint/ns-ddrawint-dd_surface_global)します。追加の行は元画像と同じ領域に属し、一緒に解放されます。[転送](../../Tests/RS/RS2D/XPDM/blits9.inc)では全段の寸法、形式、領域の大きさと行間隔を検査し、全段をコピーできてから描画に使います。1段だけの画像に対する部分更新や転送失敗では、未転送の段を有効にしません。

`A:\RSDX9.EXE /npot` と `A:\RSDX9.EXE /npotsw` の[追加の試験](../../Guest/Windows2000/Voodoo2/d3d9/npot.inc)で、11×7の端の繰り返しと固定、5×3への切替、四隅が接する位置での色を調べます。また、[SetLOD(1)](https://learn.microsoft.com/en-us/windows/win32/api/d3d9/nf-d3d9-idirect3dbasetexture9-setlod) で最大寸法を5×3に変え、1×1まで縮小します。比較用の8×4でも同じ4段を作り、4×2と1×1の色を読み取ります。

PC-9821版Windows 2000で、RS側とWindows側の頂点処理をそれぞれ通し、各90画面、1,499,136画素で一致しました。別の試験で、772×380のDXT1と1,023×641のRGBAを含む縮小画像をMetalに渡した後、元のメモリを上書きしました。画素と深度は、Metal描画と強制的なCPU再描画のどちらも転送前の参照値と一致しました。

### 0.8.6のピクセルシェーダー2.0

Windows 2000から [`ps_2_0` の命令](https://learn.microsoft.com/en-us/windows/win32/direct3dhlsl/dx9-graphics-reference-asm-ps-instructions-ps-2-0)を受け取ります。[Windows側](../../Tests/RS/RS2D/XPDM/pixels20.inc)と[Mac側](../../Sources/NP2Core/rs/voodoo2/pixel_program20.h)で、演算64枠、テクスチャ32枠、一時レジスタ12本、定数32本などの範囲を検査します。テクスチャ座標8組とサンプラー16個は独立です。当初は2Dとキューブマップ、カラー出力1枚、深度出力に対応しました。後に複数のカラー出力と立体テクスチャを追加しました。2.x の分岐は[0.8.48](#0848-のピクセルシェーダーの静的な分岐)と[0.8.49](#0849-の画素ごとの分岐)で追加しました。

[演算と画像の参照](../../Sources/NP2Core/rs/voodoo2/pixel_math20.h)はCPUとMetalで共通です。ある命令の結果を次のテクスチャの座標に使うとき、縮小段の選択やフィルタの切り替えに必要な場合は、隣の画素での演算も追跡します。座標を読み込んだレジスタに色を書き戻しても、現在の画素と隣の画素の座標が混ざらないようにします。[描画試験](../../Tests/RS/RS2D/XPDM/test-metal-ps20.inc)では、手元の座標、画像、プログラムをすべて上書きした後にMetal側で失敗を起こし、CPUで描き直した結果もRGB565とXRGBの両方で照合します。

`A:\RSDX9.EXE /ps20` と `/ps20sw` の[試験](../../Guest/Windows2000/Voodoo2/d3d9/ps20.inc)は、`/npot` の90画面に各モード3画面ずつ追加します。

1. 深度0.5で消去した後、深度0.75の面に、`t7`、`s15`、`r11`、`c31` を使って投影した画像を描きます。`oDepth` によって左半分だけを表示し、さらに `texkill` の第4成分で上の4分の1を切り取ります。
2. 座標を32倍にして8×4の画像を参照します。画素間の距離から選んだ縮小段を `texldb` のバイアスでさらに1段進め、2×1の色を調べます。
3. [頂点・ピクセル両方に2.0を指定](../../Guest/Windows2000/Voodoo2/d3d9/vs20.inc)し、8本のストリームから霧の係数と反射色を独立に受け取ります。直前にアプリが設定した `c31` は、このプログラムの実行中だけ `def` で置き換えます。試験したランタイムでは、この命令列に直接 `D3DSIO_SUB` を書くと作成時に `8876086C` が返るので、減算は第2引数を負にした `ADD` で表します。

手元のPC-9821版Windows 2000で、ハードウェアとソフトウェアの頂点処理をそれぞれ試し、各108画面で1,794,048画素が一致しました。5回の再設定を含み、ピクセルシェーダー2.0の描画は各24回でした。描画命令の拒否、再実行はありません。直前のMac版でも同じドライバを入れたWindowsを電源投入から起動し、`/npot` の90画面を検査しました。旧版が拒否したのは2.0対応の問い合わせ14回です。

通常版での試験には下記のMac側のコマンドに `--rsdx9-ps20` を追加し、`--frames 23000` に延ばします。`--gpu-log` にログの保存先を指定すると、従来のシェーダーと深度出力に加え、`vs20_draws`、`ps20_draws` も照合します。

### 0.8.7の色の書き込み制限と合成

例えば、先に車の奥行きだけを書き込んでから背景を描くときは、色を変更せずに手前の画素の深度を残す必要があります。RS-GPUでは `D3DRS_COLORWRITEENABLE` でRGBの各成分を個別に保護できます。XRGBとRGB565にはアルファを保存する場所がないため、アルファだけを選んでも画面の色は変わりません。クリアにはこの制限を適用しません。

[Mac側が対応すると回答したとき](../../Tests/RS/RS2D/XPDM/ddraw.inc)だけ、ドライバが色の書き込み制限と `D3DRS_BLENDOP` を有効にします。`D3DPMISCCAPS_COLORWRITEENABLE` の値には[SDK側の定義](https://github.com/microsoft/win32metadata/blob/main/generation/WinSDK/RecompiledIdlHeaders/shared/d3d9caps.h#L290)の `0x80` を使います。[Learnの表](https://learn.microsoft.com/en-us/windows/win32/direct3d9/d3dpmisccaps)では `0x100` ですが、SDKではこちらは `D3DPMISCCAPS_CLIPPLANESCALEDPOINTS` です。

[CPUとMetalで共通の計算](../../Sources/NP2Core/rs/voodoo2/blend8.h)では、加算、減算、逆減算、最小値、最大値を扱います。最小値と最大値は係数を掛ける前の色を比べます。書き込み先のアルファは1とし、RGB565ではディザ処理と量子化を終えてから、保護した成分を元のビットで置き換えます。

`A:\RSDX9.EXE /output` と `/outputsw` の[試験](../../Guest/Windows2000/Voodoo2/d3d9/output.inc)では、書き込み禁止中のクリア、奥行きだけの描画、赤・緑・青それぞれの更新、5種類の合成を検査します。両方の頂点処理で各120画面、1,990,656画素が一致しました。通常版の自動試験は `--rsdx9-output --frames 24100` を使います。Mac側を1世代前の `089475b` に戻し、0.8.7を入れたWindowsを電源投入から起動した場合も、従来の `/ps20` の108画面を描けました。

[CPUでの照合](../../Tests/RS/RS2D/XPDM/test-output8.inc)は16通りのマスクとディザの有無を組み合わせ、2種類の画面で4,096画素と深度を検査します。[Metalの重ね描き試験](../../Tests/RS/RS2D/XPDM/test-metal-mesh8.inc)では、白に緑を重ねるときに赤だけを保護し、最小値を選ぶと黄色が残ることを確認します。Metalへの送信後に失敗したときのCPUでの再描画も対象です。

### 同じ面を異なるシェーダーで描く試験

ドライバは0.8.7のままで、Mac側の[重ね描き](rs-gpu.md#ピクセルシェーダー11と20を重ねる)を修正しました。`A:\RSDX9.EXE /mesh` と `/meshsw` の[試験](../../Guest/Windows2000/Voodoo2/d3d9/multipass.inc)では、傾いた128枚の三角形で白い面を描いてから、異なるピクセルシェーダーで同じ位置に緑を重ねます。最初は深度が同じか手前なら緑に、次は同じ深度で赤だけを保護して黄色にします。

Mac側 `df18afb` では640×480、RGB565で座標(273,176)が緑の `07e0` にならず、白の `ffff` が残りました。修正後はハードウェア、ソフトウェア両方の頂点処理で、`/output` の試験を含めて各132画面、2,187,264画素が一致しました。Metalで処理した三角形はそれぞれ3,588枚、3,600枚でした。

通常版では `--rsdx9-mesh --frames 25400` を使います。`--gpu-log` を指定した場合、ピクセルシェーダー2.0の描画36回に加えて、ハードウェア頂点処理とMetalを併用した場合に限り、索引付きのモデル描画が24回記録されることを確認します。

### 0.8.8の深度バイアスと定数による合成

平面に影を重ねるときなどに、[深度バイアス](https://learn.microsoft.com/en-us/windows/win32/direct3d9/depth-bias)を指定できます。Direct3D 9の三角形では、画面のX方向とY方向の深度変化のうち、絶対値が大きい方に `D3DRS_SLOPESCALEDEPTHBIAS` を掛け、`D3DRS_DEPTHBIAS` を足します。この値を補間した深度に加え、D16に丸めてから比較します。点は内部で三角形に展開するときも補正しません。ピクセルシェーダーが深度を書いた場合は出力値を使います。従来の整数のZバイアスはこれまでと同じ扱いです。

[描画命令](../../Sources/NP2Core/rs/voodoo2/stream.h)の長さは変えず、[Mac側の対応を確認](../../Tests/RS/RS2D/XPDM/ddraw.inc)してから追加の設定を渡します。[定数を使う合成](https://learn.microsoft.com/en-us/windows/win32/direct3d9/d3dblend)にも同じ設定を使います。色の合成係数には指定した色、または各成分を1から引いた値を選べます。深度の2つの補正値、合成色、書き込みを許可する色は描画ごとにコピーしておき、Metalへの送信後に失敗した場合も、その時点の値で描き直します。

`A:\RSDX9.EXE /bias` と `/biassw` の[試験](../../Guest/Windows2000/Voodoo2/d3d9/output.inc)は、一定量だけ手前・奥に移す場合と、縦・横に傾いた面に両方の補正を掛ける場合を調べます。別の画面では合成係数と反転した係数を入れ替え、赤だけを保護した場合の色も調べます。通常版の試験は `--rsdx9-bias --frames 26700` を指定します。

PC-9821版Windows 2000では両方の頂点処理で、各144画面、2,383,872画素が一致しました。描画拒否と再実行はありません。旧Mac版 `d4c0404` を使って0.8.8を入れたWindowsを起動し直すと、従来の `/mesh` の132画面が一致しました。

[Mac側の試験](../../Tests/RS/RS2D/XPDM/test-metal-mesh8.inc)では、奥行きが1画素につき約0.032変わる面を描き、合成色と深度を同時に調べます。固定機能、シェーダー1.1と1.4の組み合わせ、1.1と2.0の組み合わせをそれぞれRGB565とXRGBで試し、MetalとCPU復旧の計12条件で各98,304画素が一致しました。

### 0.8.9の24ビット深度とステンシル

Windowsから `D3DFMT_D24S8` を選べます。1画素32ビットのうち上位24ビットが深度、下位8ビットが[ステンシル](https://learn.microsoft.com/en-us/windows/win32/direct3d9/stencil-buffer-techniques)です。同じ場所に何度も描くとき、深度だけ、あるいはステンシルだけを消すこともできます。従来のD16も選べます。

- ドライバは[RS-GPUの読み取り専用レジスタ](../../Sources/NP2Core/rs/nd2.h) `0x58` の上位16ビットが `0x5253` で、下位のビット0が立つときだけこの機能を公開します。旧Mac版 `e99c4b4` で0.8.9を組み込んだWindowsを起動し直した場合、D16の `/bias` は144画面、2,383,872画素が一致し、描画要求の拒否は0件でした。
- [CPUとMetalで共通の判定](../../Sources/NP2Core/rs/voodoo2/depth9.h)で、アルファテストやシェーダーで破棄した画素は両方の値を保持します。ステンシル不一致、深度不一致、両方合格の各場合に、[8種類の演算](https://learn.microsoft.com/en-us/windows/win32/direct3d9/d3dstencilop)と書き込みマスクを適用します。前面と背面で別の演算を選べるのは0.8.12からです。
- [描画先の切り替え](../../Tests/RS/RS2D/XPDM/targets8.inc)ではD24S8を1画素4バイトとして転送します。色と深度を全面クリアしても、ステンシルが残る場合は古い値を読み込みます。両方の深度形式で同じ保存領域を使うため、Mac側の保存状態の大きさは変わりません。

`A:\RSDX9.EXE /stencil` と `/stencilsw` はそれまでの試験も含めてD24S8で描きます。[追加した3画面](../../Guest/Windows2000/Voodoo2/d3d9/stencil.inc)では、飽和と折り返しを含む全演算、D16で同じ値になる深度差1/1,048,576、D16へ切り替えて戻した後の矩形クリアを調べます。読み出し専用の比較を通過した画素の色を検査するので、D24S8自体をロックする必要はありません。通常版の試験では `--rsdx9-stencil --frames 28100` を指定します。

PC-9821版Windows 2000の通常版試験では、ハードウェア／ソフトウェア頂点処理とMetal／CPU描画の全4通りで、各162画面、ゲスト側2,678,784画素、Mac側の最終画面786,432画素が一致しました。デバイスの再設定は各5回で、描画拒否もCPUでの再実行もありませんでした。

### 0.8.10の透明度を持つ描画先

32ビット画面のとき、画面外で `D3DFMT_A8R8G8B8` のテクスチャに描画し、その結果を次の描画で参照できます。16ビット画面では `R5G6B5` を使います。表示ページは従来どおりです。

- [表示ドライバ](../../Tests/RS/RS2D/XPDM/caps8.inc)が新しい形式を公開するのは、DDI 9でレジスタ `0x58` の識別子が一致し、ビット1が立つ場合です。旧Mac版 `24e8c75` で同じドライバを動かすと、32ビット画面での `CheckDeviceFormat` は `D3DERR_NOTAVAILABLE` を返します。従来の `/stencil` は162画面、2,678,784画素が一致しました。
- [クリアと合成](../../Sources/NP2Core/rs/voodoo2/draw8.h)では描画先ごとにアルファを切り替えます。ARGBでは保存した値を合成に使い、XRGBで読み取る合成先のアルファは常に1です。
- [試験プログラム](../../Guest/Windows2000/Voodoo2/d3d9/render.inc)は1回のシーン内で同じテクスチャに2度描いて左右に並べます。途中でロックや読み戻しは行いません。32ビットではアルファだけを192に変更した後、アルファを保護して青に合成先のアルファを掛けます。さらに画面に重ねるときにその透明度がもう一度掛かり、青は145になります。シーンの後で[同じ形式と大きさのシステムメモリに転送](https://learn.microsoft.com/en-us/windows/win32/api/d3d9/nf-d3d9-idirect3ddevice9-getrendertargetdata)し、画面に残らない上位8ビットも検査します。

`A:\RSDX9.EXE /rtt` と `/rttsw` はステンシルまでの試験に各モードで1画面を追加します。通常版では下記の例に `--rsdx9-rtt` を加え、`--frames 19600` を使います。

PC-9821版Windows 2000で、頂点処理2種とMetal／CPU描画の組み合わせ4通りで、各168画面、2,789,376画素が一致しました。内訳は各画面の128×128画素、転送試験6回とARGBの3回の各64×64画素です。ハードウェア頂点処理で4,110面、ソフトウェア頂点処理で4,152面を描き、拒否と再実行はありませんでした。

### 0.8.11の色とアルファの個別合成

半透明の画像を別のテクスチャに重ねてから画面に描く場合、最初の合成で保存したアルファが次の合成に影響します。DDI 9で `A8R8G8B8` の描画先を使うときに、[色とアルファで別の合成式](https://learn.microsoft.com/en-us/windows/win32/direct3d9/render-target-alpha)を指定できるようになりました。

- [表示ドライバ](../../Tests/RS/RS2D/XPDM/ddraw.inc)は、レジスタ `0x58` の識別子が一致し、ビット1と2が両方立つ場合だけ `D3DPMISCCAPS_SEPARATEALPHABLEND` を公開します。旧Mac版 `7016b53` で0.8.11を起動するとこの機能は無効で、従来の `/rtt` は168画面、2,789,376画素が一致しました。
- [合成処理](../../Sources/NP2Core/rs/voodoo2/blend8.h)は、どちらの式でも上書きする前の色とアルファを使います。アルファの初期値は加算、入力係数1、描画先係数0です。色との共通設定に戻したときや、書き込みを禁止した成分も検査します。
- [試験プログラム](../../Guest/Windows2000/Voodoo2/d3d9/render.inc)は64×64の画像を8列に分け、RGBの計算を固定し、アルファの演算と係数を切り替えます。書き込んだアルファが左から128、192、64、48、64、128、72、32になり、さらに画面に重ねた色も合うか調べます。

`A:\RSDX9.EXE /alpha` と `/alphasw` は `/rtt` に32ビットの3画面を追加します。通常版では `--rsdx9-alpha --frames 19600` を使います。PC-9821版Windows 2000で頂点処理2種とMetal／CPU描画の4通りを試し、各171画面、2,850,816画素が一致しました。ハードウェア頂点処理で4,164面、ソフトウェア頂点処理で4,233面を描き、拒否と再実行はありませんでした。

### 0.8.12の両面ステンシル

影を作るために立体の手前と奥で値を増減するとき、[両面ステンシル](https://learn.microsoft.com/en-us/windows/win32/direct3d9/two-sided-stencil)を使うと両方を一度に描けます。DDI 9で `D3DRS_TWOSIDEDSTENCILMODE` を有効にすると、時計回りの面には従来の設定、反時計回りの面には `D3DRS_CCW_STENCIL*` の設定を使います。基準値と読み書きのマスクは共通です。点の描画では裏面用の設定を無視します。

- [ドライバ](../../Tests/RS/RS2D/XPDM/commands8.inc)はレジスタ `0x58` の識別子とビット0、3を確認し、[従来と同じ48バイトの命令](../../Sources/NP2Core/rs/voodoo2/stream.h)に両面の設定を収めます。旧Mac版 `f9f7e7f` では両面の機能を公開せず、`/alpha` の171画面、2,850,816画素が一致しました。
- [画面上で展開する三角形](../../Sources/NP2Core/rs/voodoo2/tiles8.h)は、頂点を並べ替える前の向きを辺の情報と一緒に保持します。頂点を共有する場合はMetalから面の向きを受け取ります。[重ね描きの試験](../../Tests/RS/RS2D/XPDM/test-metal-mesh8.inc)では、表裏を16画素ごとに交互に並べ、固定機能とシェーダー、16・32ビット、MetalとCPU復旧の計12通りで各98,304画素の色とステンシルを検査します。
- [Windowsの試験](../../Guest/Windows2000/Voodoo2/d3d9/stencil.inc)では、表の合格、裏の合格、裏のステンシル不一致、裏の深度不一致を横に並べます。ソフトウェア頂点処理で変換済み頂点の深度をすべて1にすると、その三角形が描画命令に残らない場合がありました。両面の試験では深度を0.75でクリアして0.5と0.875で描き、比較に失敗した画素の深度が0.75のままかも調べます。

`A:\RSDX9.EXE /twoside` と `/twosidesw` は `/alpha` に6画面を追加します。通常版の試験では `--rsdx9-twoside --frames 20000` を使います。PC-9821版Windows 2000で頂点処理2種とMetal／CPU描画の全4通りで、各177画面、2,949,120画素が一致しました。ハードウェア頂点処理で4,260面、ソフトウェア頂点処理で4,329面を描き、拒否と再実行はありませんでした。

### 0.8.13のテクスチャの反転と境界色

画像の外をどう描くかは、横と縦で別々に[5種類の方法](https://learn.microsoft.com/en-us/windows/win32/direct3d9/d3dtextureaddress)から選べます。例えば `MIRROR` は画像を交互に折り返し、`MIRRORONCE` は負の座標を一度反転した後に両端の色を引き延ばします。

- [CPUとMetalの共通処理](../../Sources/NP2Core/rs/voodoo2/address8.h)は縮小段階を選んでから、補間に使う各画素の位置を決めます。`BORDER` では画像の外に出た画素だけを[設定色](https://learn.microsoft.com/en-us/windows/win32/direct3d9/border-color-texture-address-mode)で置き換え、アルファも一緒に補間します。圧縮テクスチャの外ではブロックを読みません。
- [表示ドライバ](../../Tests/RS/RS2D/XPDM/commands8.inc)は境界色を16個のサンプラーごとに保持します。座標の扱いだけをステートブロックから復元したときも、描画時点の境界色を使います。Mac側が対応を通知したときに限り、Direct3D 8と9に新しい機能を知らせます。
- [Metalの試験](../../Tests/RS/RS2D/XPDM/test-metal-address8.inc)では縦横の組み合わせ25通りで、5×3の画像とDXT5の画像を拡大・反復し、点または線形補間で読み出します。計1,638,400画素をCPUと照合し、描画、計算、失敗時の再描画で全画素が一致しました。

`A:\RSDX9.EXE /address` と `/addresssw` は `/twoside` に[8本の帯を描く試験](../../Guest/Windows2000/Voodoo2/d3d9/address.inc)を6画面追加します。通常版の試験には `--rsdx9-address --frames 21000` を使います。PC-9821版Windows 2000で頂点処理2種とMetal／CPU描画の全4通りで、各183画面、3,047,424画素が一致しました。ハードウェア頂点処理で4,356面、ソフトウェア頂点処理で4,425面を描き、拒否と再実行はありませんでした。

### 0.8.15の輝度とアルファのテクスチャ

対応するMac版と組み合わせると、次の形式をテクスチャとして使えます。
画面表示や描画先に使える形式は従来どおりです。古い本体ではこの10形式を通知しません。

| 形式 | 1画素 | 読み取り方 |
| --- | --- | --- |
| L8、L16 | 1、2バイト | 輝度をRGBの各成分に展開し、アルファを1にします。L16は16ビットから直接単精度に変換します。 |
| A8 | 1バイト | RGBは0で、アルファだけを読み取ります。 |
| A4L4、A8L8 | 1、2バイト | 上位のアルファと下位の輝度を分けて展開します。 |
| R3G3B2、A8R3G3B2、X4R4G4B4 | 1、2、2バイト | 成分ごとに最大値を255に合わせて展開します。 |
| A8B8G8R8、X8B8G8R8 | 4バイト | 最下位バイトから赤、緑、青の順に読みます。 |

[Microsoftの形式定義](https://learn.microsoft.com/en-us/windows/win32/direct3d9/d3dformat)に従い、Xを含む形式ではアルファを1にします。
Windows 2000でA8を作ると、`DDPF_ALPHA`、8ビット、アルファマスク0になる場合があります。
マスク255だけを受け付けると画像が外れ、頂点の白がそのまま表示されていました。

- [Direct3D 8](../../Guest/Windows2000/Voodoo2/d3d8/demo.c)の `A:\RSDX8.EXE /channels` で、L16と末尾の2形式を除いた7形式を調べます。縮小画像の0段目と2段目の色、1段目のアルファを使い、CPUとMetalで各18画面、442,368画素を確認しました。
- [Direct3D 9](../../Guest/Windows2000/Voodoo2/d3d9/channels.inc)の `A:\RSDX9.EXE /channels` と `/channelssw` は、幅3、高さ2の画像を10形式すべてで作ります。行末の余白を飛ばして2行目を読み、左に色、右にアルファを表示します。頂点処理2通りとCPU・Metalの組み合わせで各189画面、3,145,728画素が一致しました。
- [変換試験](../../Tests/RS/RS2D/XPDM/test-channels8.inc)では8・16ビットの全コードと32ビットの一部、計394,240通りを検査します。[Metalの試験](../../Tests/RS/RS2D/XPDM/test-metal-channels8.inc)ではメモリを上書きしながら全形式を同じバッチで描き、点・線形補間と描画失敗時の復旧を検査します。

### 10 ビットと 16 ビットの正規化テクスチャ

RS-GPU 0.8.73（DDI 9）と対応する Mac 版の組み合わせで、次の
[4 形式](https://learn.microsoft.com/en-us/windows/win32/direct3d9/d3dformat)を読み込めます。
整数の各成分を 0～1 に正規化し、フィルタやシェーダーに渡すまで下位ビットを保ちます。
CPU と Metal は[変換式](../../Sources/NP2Core/rs/voodoo2/unorm8.h)を共有します。

| Direct3D 9 の形式 | 1 画素 | 下位からの成分 |
| --- | ---: | --- |
| A2B10G10R10 | 4 バイト | R10、G10、B10、A2 |
| A2R10G10B10 | 4 バイト | B10、G10、R10、A2 |
| G16R16 | 4 バイト | R16、G16。[青とアルファは 1](https://learn.microsoft.com/en-us/windows/win32/direct3dhlsl/texld---ps-2-0) |
| A16B16G16R16 | 8 バイト | R16、G16、B16、A16 |

2D とキューブ、立体画像に対応します。描画先、sRGB 変換、縮小段の自動生成は
この 4 形式では提供しません。Windows に通知する形式は従来の一覧の末尾に追加します。
起動時と形式の照会時に Mac 側の対応を確認します。0.8.72 のドライバと新しい Mac 版、
0.8.73 のドライバと古い Mac 版では、新形式の照会が `D3DERR_NOTAVAILABLE` となり、
試験は描画前に終了します。デスクトップでの復元を試しました。ゲーム途中での版の切り替えは未確認です。

- Windows で `A:\RSDX9.EXE /unorm` または `/unormsw` を実行します。通常版の試験は
  `--rsdx9-fd` と `--rsdx9-unorm` を組み合わせ、ソフトウェア頂点処理には
  `--rsdx9-sw` も付けます。
- 最初に 3×2 の画像を使って成分の順序と行末の余白を確認します。続いて
  `ps_2_0` で 10 ビットの RGB を 256 倍、16 ビットの成分を 16,384 倍して、
  途中で 8 ビットに丸めると失われる値を調べます。点と線形フィルタ、動的な更新、
  キューブ、立体画像、幅 4,096 の末尾、全 13 段のうち第 11 段（先頭は 0）を使います。
- [ホストの試験](../../Tests/RS/RS2D/XPDM/test-channels8.inc)は、境界をずらした
  メモリから 4 形式で計 262,144 画素を読み、倍精度で求めた値と比べます。
  64 ビット形式で幅 4,096 の場合、1 行は 32,768 バイトです。Metal の固定機能でも
  FP16 の 4 成分と同じ行幅の表現を選び、末尾の 1×1 まで照合します。
- Windows 2000 で頂点処理 2 通りと CPU・Metal を組み合わせた 4 回の試験は、
  それぞれ 6 モード、72 画面、1,179,648 画素が一致しました。各 432 回の描画で
  拒否と再実行は 0 件です。従来の `/channels`、`/volfmt`、`/fptex` でも、
  順に 3,145,728、6,586,368、1,277,952 画素が一致しました。

### 10 ビットと 16 ビットの符号付きテクスチャ

RS-GPU 0.8.74（DDI 9）と対応する Mac 版では、負の成分を持つ
[ベクトル形式](https://learn.microsoft.com/en-us/windows/win32/direct3d9/d3dformat)
を補間してシェーダーに渡せます。CPU と Metal で[同じ変換式](../../Sources/NP2Core/rs/voodoo2/snorm8.h)を使います。

| 形式 | 1 画素 | 下位からの成分 | 正規化 |
| --- | ---: | --- | --- |
| A2W10V10U10 | 4 バイト | U10、V10、W10、A2 | U、V、W は −1～1、A は 0～1 |
| Q16W16V16U16 | 8 バイト | U16、V16、W16、Q16 | 4 成分とも −1～1 |

符号付きの値は正の最大値（511 または 32,767）で割ります。最小値とその次の値は
どちらも −1 です。例えば、Q は負になってもアルファの位置で符号を保ちます。
A2 は[符号なしの 2 ビット](https://github.com/microsoft/DirectXTex/blob/main/DirectXTex/DirectXTexDDS.cpp#L1334-L1357)です。

2D、キューブ、立体画像で使えます。描画先、固定機能のバンプマッピング、
sRGB 変換、縮小段の自動生成には使えません。DDI 9 は起動時と照会時の双方で
Mac 側の対応を確かめ、既存の列挙順を保ったまま末尾に 2 形式を追加します。

- Windows で `A:\RSDX9.EXE /snorm` または `/snormsw` を実行します。
  通常版の試験には `--rsdx9-fd` と `--rsdx9-snorm` を指定します。
  ソフトウェア頂点処理の場合は `--rsdx9-sw` も付けます。
- [試験画像](../../Guest/Windows2000/Voodoo2/d3d9/channels.inc)では成分の順序、
  行末の余白、最小値と最大値、ゼロを挟む補間を確認します。下位ビットの試験では
  `ps_2_0` で 10 ビットの符号付き成分を 128 倍、16 ビットを 8,192 倍して
  0.5 を足します。点と線形フィルタ、動的な更新、キューブ、立体画像、
  幅 4,096 の行の末尾と 13 段ある縮小画像も使います。
- [変換試験](../../Tests/RS/RS2D/XPDM/test-channels8.inc)は新たに 131,072 画素を
  倍精度の計算と照合します。立体画像は新旧 33 形式、5 段の計 675,840 画素で
  CPU、Metal と描画失敗時の再実行の結果が一致しました。
- Windows 2000 でハードウェアとソフトウェアの頂点処理を CPU、Metal の各描画と
  組み合わせました。各 6 モード、78 画面、1,277,952 画素で期待値と一致し、
  264 回の描画で拒否と再実行は 0 件でした。
- 0.8.73 のドライバと新しい Mac 版、0.8.74 のドライバと対応前の Mac 版も試しました。
  どちらも最初の `A2W10V10U10` の照会が `D3DERR_NOTAVAILABLE` となり、
  描画を始めずに試験を終了してデスクトップに戻れました。

### CxV8U8 の法線マップ

RS-GPU 0.8.76（DDI 9）と対応する Mac 版で、
[Direct3D 9 の形式 117](https://learn.microsoft.com/en-us/windows/win32/direct3d9/d3dformat)
を使えます。1 画素の下位 8 ビットが U、上位 8 ビットが V です。それぞれ符号付きで
−128 と −127 はともに −1、0 は 0、127 は 1 に変換します。
[CPU と Metal の共通処理](../../Sources/NP2Core/rs/voodoo2/snorm8.h)で
`C = sqrt(max(0, 1 - U² - V²))` を求め、`(U, V, C, 1)` を返します。
同じ幅の `V8U8` は従来どおりの読み方を保ちます。

Microsoft の資料は計算式を示していますが、補間との順序までは示していません。
[当時の GeForce の解説](https://developer.download.nvidia.com/GPU_Programming_Guide/GPU_Programming_Guide.pdf#page=49)
と [NV_texture_shader の符号付き HILO](https://registry.khronos.org/OpenGL/extensions/NV/NV_texture_shader.txt)
を参考に、RS では各軸と縮小段の補間や異方性フィルタで U、V を求めてから
C を復元します。例えば `(-1, 0)` と `(1, 0)` の中点は `(0, 0, 1)` になります。
当時のビデオカードとの画素比較は行っていません。

2D、キューブ、立体テクスチャで読み出せます。描画先、頂点からの読み出し、
sRGB 変換、自動ミップ生成、固定機能のバンプマップとしては公開しません。
[形式を照会するたびに](../../Tests/RS/RS2D/XPDM/images8.inc)
Mac 側の対応も調べます。

- Windows で `A:\RSDX9.EXE /cx` または `/cxsw` を実行します。通常版の試験では
  `--rsdx9-fd 13900 --rsdx9-cx` を使い、ソフトウェア頂点処理では `--rsdx9-sw`
  を追加します。点と線形フィルタ、負の値、アルファ、動的更新、キューブ、
  立体テクスチャ、幅 4,096 の最終列と 13 段のうちの幅 2 の段を確認します。
- CPU では全 65,536 通りを倍精度の計算と照合し、補間前後で C が変わる入力も
  検査しました。Metal の描画、計算シェーダー、失敗時の再実行は CPU と一致しました。
  立体テクスチャは 34 形式、5 段の色とアルファを合計 696,320 画素で確認しました。
- Windows 2000 SP4 のハードウェア、ソフトウェア頂点処理を CPU と Metal で
  試しました。4 通りとも 6 モード、78 画面、1,277,952 画素が一致し、
  156 回の描画、312 三角形で拒否と再実行はありませんでした。
- 0.8.75 と新しい Mac 版、0.8.76 と対応前の Mac 版では、`/cx` は描画前の
  照会で `D3DERR_NOTAVAILABLE` を返しました。そのまま `/snorm` を実行し、
  どちらも 78 画面、1,277,952 画素が一致しました。

### 2 の累乗に限らないキューブテクスチャ

RS-GPU 0.8.82（DDI 9）以降は、Mac 版が対応を通知したときに
`D3DPTEXTURECAPS_CUBEMAP_POW2` の制限を外します。
[CreateCubeTexture](https://learn.microsoft.com/en-us/windows/win32/api/d3d9/nf-d3d9-idirect3ddevice9-createcubetexture)
で作る 6 面は、各段で辺の長さが等しい正方形です。
[表示ドライバ](../../Tests/RS/RS2D/XPDM/cubes8.inc)は面の順番にかかわらず、
同じ面の縮小画像と別の面の先頭を区別します。DDI 8 と、対応前の Mac 版では
従来の寸法制限を維持します。

- [縮小画像の試験](../../Guest/Windows2000/Voodoo2/d3d9/autogen.inc)では
  13×13 から各辺を 6、3、1 と切り捨てながら縮小します。アプリが指定した段と
  [自動生成](https://learn.microsoft.com/en-us/windows/win32/direct3d9/automatic-generation-of-mipmaps)
  をそれぞれ検査します。自動生成では点と線形のフィルタ、先頭の一部の更新、
  管理テクスチャ、描画先の塗りつぶしを含めています。
- [ブロック圧縮の試験](../../Guest/Windows2000/Voodoo2/d3d9/blocks.inc)では
  DXT1〜5 の 12×12 から 6×6、3×3、1×1 に縮小します。
  元の面の右下 4×4 だけを更新し、境界の両側で色と透明度を調べます。
- Mac 側の[生成処理の試験](../../Tests/RS/RS2D/XPDM/check-autogen9.inc)では、
  6 面と各段の行末の余白を検査し、最後の段に重なりがあるときは書き込みを拒否します。

Windows 2000 では `A:\RSDX9.EXE /cubenpot` と `/cubenpotsw`、
通常版の自動試験では `--rsdx9-cubenpot` を使います。
Windows 2000 の複製を起動する試験では、頂点処理 2 種類と描画先の CPU と Metal を
組み合わせた 4 通りとも、各 78 画面、1,277,952 画素が一致しました。
うち 54 画面、884,736 画素が追加分です。各回のデバイス再設定は 5 回で、
描画の拒否や再実行はありませんでした。

0.8.81 と対応する Mac 版、0.8.82 と対応前の Mac 版では、新しい試験が
`NPOT cube caps` の確認で描画前に止まりました。そのまま従来の
`/blockssw` または `/blocks` を実行すると、どちらも 429 画面、
7,176,192 画素が一致しました。

署名済みの通常版（`94d79f18`）でも、同じ 4 通りでそれぞれゲストの全 78 画面と
Mac の最終画面 786,432 画素が一致しました。各回とも描画命令は 4,584 回、
Metal または CPU で処理した三角形は 9,168 枚で、拒否や再実行はありませんでした。

#### 面をまたぐときの縮小画像の選択

[キューブテクスチャ](https://learn.microsoft.com/en-us/windows/win32/direct3d9/cubic-environment-mapping)
では、隣り合う画素が別の面を指すことがあります。修正前の ps_1_4 と ps_2_0 では、
各画素をそれぞれの面に投影した後で座標の差を取っていました。たとえば、+X と +Z の
境界を 1/8 テクセルだけまたぐ入力で、8×8 の元画像から 1×1 まで縮小していました。
また、ps_1_1 で直接テクスチャを読み出す `tex` では、方向が同じでも
ベクトルの長さが変わると異なる段を選んでいました。

[Mac 側の共通処理](../../Sources/NP2Core/rs/voodoo2/pixel_math8.h)では、
方向の変化を、描いている画素の面に投影してから縮小率を求めます。
後年の [Direct3D の仕様書 7.18.11 節](https://microsoft.github.io/DirectX-Specs/d3d/archive/D3D11_3_FunctionalSpec.htm)
にある計算方法を参考にしました。面の選択規則と、アプリが明示した縮小段は変えていません。

[CPU の試験](../../Tests/RS/RS2D/XPDM/test-pixel8.inc)では、段ごとに色を変えた
[画像](../../Tests/RS/RS2D/XPDM/test-cube-lod.inc)を 6 面に貼り、横と縦の変化を
合計 216 通り調べます。固定機能、射影付きの固定機能、ps_1_1、ps_1_4、
ps_1_4 の 2 段階の読み出し、ps_2_0 が対象です。
[Metal の試験](../../Tests/RS/RS2D/XPDM/test-metal-ps20.inc)は描画を予約した後で
元のテクスチャを上書きし、通常の描画と送信失敗後の CPU 再描画の計 4,608 画素を
照合しました。どちらも期待値と一致しました。

3DMark2001 SE の画質試験でも修正の前後を比較しました。Car Chase、Dragothic、
Lobby、Nature の 4 場面、各 1024×768 で、Hardware T&L と Software T&L の
両方とも、同じ頂点処理の修正前後で RGB が変わった画素はありませんでした。
この確認では RS-GPU 0.8.0 と D16 の以前の試験用複製を使いました。

一方、修正後の CPU と Metal を比較すると、Software T&L は 3,145,728 画素が
完全に一致し、Hardware T&L は Car Chase の 27 画素と Dragothic の 11 画素で
差がありました。うち 37 画素では RGB 各成分の差が最大 1 でした。
Car Chase の (896, 320) で CPU が `#5c5a54`、Metal が `#bfbdb7` を返した
原因は、この比較だけでは特定できません。

### ps_1_1 から ps_1_3 の座標変換後の縮小画像

バンプ、行列、反射ベクトルなどを使った読み出しでは、座標の計算結果から
テクスチャの縮小率を求めます。例えば
[texm3x3tex](https://learn.microsoft.com/en-us/windows/win32/direct3dhlsl/texm3x3tex---ps)
の最後の行が一定でも、入力の法線が変われば参照方向は変化します。
当時の実装例は [NVIDIA Texture Shaders の 30 ページ](https://developer.download.nvidia.com/assets/gamedev/docs/TextureShaders.pdf#page=30)
にあります。

- 拡大と縮小でフィルタが異なる場合や、縮小画像の選択が必要な場合は、
  2×2 画素の組に沿って横と縦の隣の結果も求めます。先の命令で読んだ色が
  次の座標になる場合は隣でも読み出します。立体の奥行きや反射計算の視線も対象です。
- [CPU と Metal の比較試験](../../Tests/RS/RS2D/XPDM/test-metal-lod8.inc)
  では 12 通りを投影後の頂点とインデックス付きメッシュで描き、描画のやり直しも調べます。
  変更は Mac 側で、RS-GPU 0.8.82 を再導入する必要はありません。
- Windows 2000 では `RSDX9 /psmip` または `RSDX9 /psmipsw` で確認できます。
  `TEXM3x2TEX`、`TEXM3x3TEX`、`TEXREG2RGB` の座標を変化させ、
  左半分が原寸の赤、右半分が一段小さい緑になるかを調べます。
  `Scripts/test-rs-app-win2000` では `--rsdx9-fd` と `--rsdx9-psmip` を使います。
  640×480、800×600、1024×768 の 16 / 32 ビット、D16 で計 42 画面、
  基本試験を含む 688,128 画素のうち 294,912 画素がこの 3 通りです。

### 2 の累乗に限らない立体テクスチャ

RS-GPU 0.8.81（DDI 9）と対応する Mac 版では、
[CreateVolumeTexture](https://learn.microsoft.com/en-us/windows/win32/api/d3d9/nf-d3d9-idirect3ddevice9-createvolumetexture)
で指定する幅、高さ、奥行きをそれぞれ 1〜128 の範囲で選べます。
Mac 版が対応を通知した場合だけ、表示ドライバが `D3DPTEXTURECAPS_VOLUMEMAP_POW2`
の制限を外します。DXT では先頭の幅と高さを 4 の倍数にしてください。
縮小画像はアプリが用意します。

- 11×7×19 の下位レベルは 5×3×9、2×1×4、1×1×2、1×1×1 です。
  [更新範囲](https://learn.microsoft.com/en-us/windows/win32/direct3d9/texture-dirty-regions)
  を下位へ移すときは各軸で外側に丸め、最後の 1 列、1 行、1 枚の書き換えも
  対応する端に反映します。[転送の試験](../../Tests/RS/RS2D/XPDM/test-volumes9.inc)
  では範囲外への転送を拒否し、転送先を変更しないことも確認します。
- 12×20×9 の DXT では 1 枚に 3×5 ブロックを使います。次の 6×10×4 は
  1 枚に 2×3 ブロックです。[表示ドライバ](../../Tests/RS/RS2D/XPDM/volumes9.inc)
  は縮小後の画素数から必要なブロック数を求め、Windows が先頭の幅を
  バイト数で知らせた場合も各段の行数とピッチを調べます。
- [Mac での試験](../../Tests/RS/RS2D/XPDM/test-metal-volume8.inc)では
  奥行き 19 の画像に対して W の 5 種類のアドレス指定を試しました。
  点と線形フィルタで、Metal と送信失敗後の CPU 再描画の計 81,920 画素が
  期待値に一致しました。

Windows 2000 では `A:\RSDX9.EXE /volnpot` と `/volnpotsw` を使います。
通常版の自動試験は `--rsdx9-volnpot` です。
[動的・管理テクスチャとシステムメモリからの転送](../../Guest/Windows2000/Voodoo2/d3d9/volume.inc)
に加え、[21 形式の色と透明度](../../Guest/Windows2000/Voodoo2/d3d9/volume-formats.inc)
を検査します。

署名済み通常版 `4eaf85c4` を使い、ハードウェア／ソフトウェア頂点処理と
CPU／Metal 描画を組み合わせた 4 通りを試しました。各回でデバイスを 5 回再設定し、
114 画面、1,867,776 画素と、Mac 側の最終画面 786,432 画素が一致しました。
このうち 90 画面、1,474,560 画素が新しい立体テクスチャの検査です。
描画の拒否と再実行は 0 件でした。

0.8.81 と対応前の Mac 版、0.8.80 と対応する Mac 版の双方で、
新しい試験は `NPOT volume caps` の確認で描画前に止まりました。
同じ Windows で続けて従来の `/volume` または `/volumesw` を実行すると、
どちらも 273 画面、4,620,288 画素が一致しました。

### YUY2 と UYVY の色変換

RS-GPU 0.8.80（DDI 9）と対応する Mac 版で、`D3DPOOL_DEFAULT` の
[画面外サーフェス](https://learn.microsoft.com/en-us/windows/win32/api/d3d9/nf-d3d9-idirect3ddevice9-createoffscreenplainsurface)
から [StretchRect](https://learn.microsoft.com/en-us/windows/win32/api/d3d9/nf-d3d9-idirect3ddevice9-stretchrect)
で RGB に変換できます。`CheckDeviceFormat` でサーフェスの利用可否、
[`CheckDeviceFormatConversion`](https://learn.microsoft.com/en-us/windows/win32/api/d3d9/nf-d3d9-idirect3d9-checkdeviceformatconversion)
で変換先を確認してください。16 ビット表示で RGB565、32 ビット表示で X8R8G8B8 と
A8R8G8B8 を検査します。変換した画素のアルファは 255 です。

- 入力は幅が偶数で最大 1024×768 の [4:2:2 形式](https://learn.microsoft.com/en-us/windows/win32/direct3d9/d3dformat)
  です。横 2 画素の 4 バイトが YUY2 では Y0、U、Y1、V、UYVY では U、Y0、V、Y1 の
  順に並びます。先頭を切り抜いた場合も、元の画像の偶数列にある色差成分を参照します。
- [Mac 側の変換](../../Sources/NP2Core/rs/nd2.c)には
  [BT.601 の映像用の値域](https://learn.microsoft.com/en-us/windows/win32/medfound/recommended-8-bit-yuv-formats-for-video-rendering#converting-8-bit-yuv-to-rgb888)
  を使います。輝度 16 が黒、235 が白です。各色を 8 ビットに収めてから
  RGB で補間し、最後に描画先のビット数に合わせます。等倍、点と線形フィルターを使えます。
- 入力専用です。YUV のテクスチャ、描画先、オーバーレイ、マルチサンプル、
  BT.709 や値域の切り替えは提供しません。Mac 版が変換を提供しないときは
  [ドライバー](../../Tests/RS/RS2D/XPDM/caps8.inc)もこの 2 形式を列挙しません。

Windows で `A:\RSDX9.EXE /yuv` または `/yuvsw` を実行します。
通常版の試験では `--rsdx9-fd 13900 --rsdx9-yuv` を指定し、
ソフトウェア頂点処理では `--rsdx9-sw` を追加します。
[試験プログラム](../../Guest/Windows2000/Voodoo2/d3d9/yuv.inc)は
14×11 の画像を作り、原点から離れた 1 組の白黒を部分ロックで書き直してから、
8×8 の切り抜き、拡大、縮小とアルファを調べます。


CPU 描画と Metal、ハードウェアとソフトウェア頂点処理の 4 通りで試しました。
各回ともデバイスを 5 回再設定し、36 画面で 614,400 画素が一致しました。
YUY2、UYVY が各 27 回で、このうち計 24 回が線形フィルターです。
色変換は 2D 転送なので、3D の描画回数には含みません。
描画の拒否と再実行は 0 件でした。

単体試験では端数のある拡大縮小や奇数列から始まる転送を、2 形式と 2 色深度の
組み合わせごとに 2,592 通り検査しました。
[Wine の色変換試験](https://github.com/wine-mirror/wine/blob/master/dlls/d3d9/tests/visual.c)
の `yuv_color_test` と同じ入力を Mac 側の変換関数に与えると、36 組 72 画素で
各色の最大差は 17、許容差 18 を超えたものは 0 でした。
この比較は色変換に限り、Wine の試験全体を実行した結果ではありません。

0.8.79 と新しい Mac 版、0.8.80 と対応前の Mac 版を組み合わせると、
`/yuv` または `/yuvsw` は最初の形式照会で `D3DERR_NOTAVAILABLE` を受けて
描画前に終了しました。続けて同じ Windows で色表の 30 画面、491,520 画素と、
画面外転送の 36 画面、614,400 画素が一致しました。

### P8 と A8P8 の色表

RS-GPU 0.8.78（DDI 9）と対応する Mac 版で、
[Direct3D 9 のパレット](https://learn.microsoft.com/en-us/windows/win32/direct3d9/texture-palettes)を
2D テクスチャに使えます。P8 の各画素は 8 ビットの番号で、色とアルファを
256 項目の色表から引きます。A8P8 は下位バイトの番号から色を引き、
上位バイトをアルファとして使います。同じ色表がすべての縮小段に適用されます。
番号を色に変換してから補間します。描画先、キューブ、立体テクスチャ、
頂点からの読み出し、sRGB 変換、自動ミップ生成には使えません。

- [表示ドライバ](../../Tests/RS/RS2D/XPDM/palette9.inc)は
  [色表と画像の関連付け](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/d3dhal/ns-d3dhal-_d3dhal_dp2setpalette)と
  [部分更新](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/d3dhal/ns-d3dhal-_d3dhal_dp2updatepalette)
  を別々に扱います。Windows 2000 SP4 と Direct3D 9.0c では、
  [PALETTEENTRY](https://learn.microsoft.com/en-us/windows/win32/api/wingdi/ns-wingdi-paletteentry)
  の赤、緑、青、フラグがこの順で届くことを確認しました。P8 の
  `DDRAWIPAL_ALPHA` が有効ならフラグの 8 ビットがアルファになります。
- 未設定の項目は白です。色表を使った時だけ領域を確保し、ドライバが同時に
  保持できる色表のハンドルは 1 コンテキスト当たり 4,096 個までです。
  アプリが選ぶ論理パレット番号と、ドライバに届くハンドルは別です。
- 画像の 0 段目の末尾に色表を置き、システムメモリからの転送は画素だけに限ります。
  [固定機能](../../Sources/NP2Core/rs/voodoo2/queue8.h)と
  [ピクセルシェーダー](../../Sources/NP2Core/rs/voodoo2/pixel_draw8.h)の
  どちらも、Metal に送る描画ごとに色表を含めて画像の一致を確認します。
  転送前に色表だけを更新しても、先に指示した描画には元の色表が残ります。

Windows では `A:\RSDX9.EXE /p8` または `/p8sw` を実行します。
通常版の試験では `--rsdx9-fd 13900 --rsdx9-p8` を指定し、
ソフトウェア頂点処理では `--rsdx9-sw` を追加します。
[試験プログラム](../../Guest/Windows2000/Voodoo2/d3d9/p8.inc)は
管理テクスチャと動的テクスチャで、色表の切り替え、選んだ色表の更新、
アルファの出所、点と線形フィルタ、縮小段の選択を確認します。

- Windows 2000 SP4 の CPU 描画、Metal 描画と 2 種類の頂点処理を組み合わせた
  4 通りで、3 解像度の 16 ビットと 32 ビットを切り替えました。それぞれ 5 回の
  デバイス再設定を含む 30 画面、491,520 画素が一致しました。うち 98,304 画素が
  P8 と A8P8 の確認です。描画 240 回、三角形 480 枚で、拒否と再実行は 0 件でした。
- Mac では 65,792 通りの番号とアルファを検査しました。同じ画像の色表だけを
  更新する試験では、固定機能とピクセルシェーダー 2.0 の両方で Metal の描画、
  計算シェーダー、失敗時の再実行が CPU の結果と一致しました。
- 0.8.77 と新しい Mac 版、0.8.78 と対応前の Mac 版では、`/p8` は色表の
  アルファが使えないことを検出して描画を始めません。直後の `/cx` はどちらも
  78 画面、1,277,952 画素が一致しました。

### 0.8.16のsRGB変換

[Direct3D 9のガンマ補正](https://learn.microsoft.com/en-us/windows/win32/direct3d9/gamma)に合わせ、読み込みと書き込みを個別に選べます。初期状態では両方とも無効です。Mac側が未対応の場合はドライバも対応を報告しません。

| 設定 | 対応形式 | 処理 |
| --- | --- | --- |
| `D3DSAMP_SRGBTEXTURE` | X8R8G8B8、A8R8G8B8、DXT1～5 | 各テクセルを線形RGBに戻してから補間します。境界色とアルファは変換しません。 |
| `D3DRS_SRGBWRITEENABLE` | X8R8G8B8、A8R8G8B8 | 描画先を線形RGBに戻して合成し、sRGBに変換した後で書き込み禁止の成分を元に戻します。クリア色にも変換を適用します。 |

ゲストからは `CheckDeviceFormat` の `D3DUSAGE_QUERY_SRGBREAD` と `D3DUSAGE_QUERY_SRGBWRITE` で確認できます。Windows 2000の9.0cでは9Exの `POSTBLENDSRGBCONVERT` を前提にせず、[試験プログラム](../../Guest/Windows2000/Voodoo2/d3d9/srgb.inc)が半透明の帯をクリア色に重ね、計算の順序を画素で検査します。例えば8ビット値128は読み込みだけなら55、書き込みだけなら188、両方を通すと128です。

`A:\RSDX9.EXE /srgb` と `/srgbsw` で、頂点処理2通りとCPU・Metalの組み合わせごとに195画面、3,244,032画素が一致しました。通常版の試験には `--rsdx9-srgb` を使います。[CPUとMetal共通の表](../../Sources/NP2Core/rs/voodoo2/srgb8.h)は、256階調と丸め境界255個の両側、16ビット入力65,536通りを[倍精度の式と比較](../../Tests/RS/RS2D/XPDM/test-srgb8.inc)します。

### 0.8.17のフルスクリーンガンマ

Direct3D 8・9 の `SetGammaRamp` と[Windows 版 Glide](glide-windows.md#表示のガンマ補正)が使えるように、
NT5 の [DrvIcmSetDeviceGammaRamp](https://learn.microsoft.com/en-us/windows/win32/api/winddi/nf-winddi-drvicmsetdevicegammaramp) を実装しています。
対応する Mac 版でだけ `D3DCAPS2_FULLSCREENGAMMA` を返します。表示時に RGB 各256個の16ビット値の上位8ビットを使います。VRAM と Mac の画面設定はそのままです。描画時の sRGB 変換とは独立に働きます。

PC-9821 版 Windows 2000 SP4 では、Direct3D 8 と 9 の16ビット・32ビット表示の全4通りで、初回の `GetGammaRamp` が各色とも 0～255 の WORD 列を返しました。そのまま上位8ビットを採用すると復元後の画面が黒くなります。768要素がこの並びと完全に一致したときも補正なしに戻します。全ゼロの表による暗転は有効です。

通常のステートのサイズは変わりません。補正中は表示ページの位置に続けて RGB の表を768バイト保存します。補正中のステートは対応版で読み込んでください。古い版に戻す場合は Windows をシャットダウンし、電源投入から起動します。

### 0.8.18のミップレベル指定

Direct3D 8・9 の [MIPMAPLODBIAS と MAXMIPLEVEL](https://learn.microsoft.com/en-us/windows/win32/direct3d9/d3dsamplerstatetype) に対応します。
拡大時にも負の LOD を保ち、`texldb` の W とサンプラーごとの補正を加えてから、使えるレベルに収めます。
例えば画面の2画素に対してテクスチャの1画素が対応するときは LOD が −1 です。ここで +2 を指定するとレベル1を選びます。
ミップフィルターが無効ならレベル0を使います。POINT は最も近いレベルを、LINEAR は隣り合う2レベルの補間を使います。
チェーンの長さ以上のレベルを指定した場合は、実在する最も小さな画像を使います。

[ドライバ](../../Tests/RS/RS2D/XPDM/commands8.inc)は補正値の32ビットを保ち、ステートブロックの適用後にアドレス指定や境界色とまとめます。
ホストが `ND2_SAMPLER_LOD` を返す場合だけ有効になり、[CPU と Metal が同じ計算](../../Sources/NP2Core/rs/voodoo2/mip8.h)を使います。

| Windows 2000 SP4、DirectX 9.0c での試験 | 各経路で一致した画面数と画素数 | 通常版の試験オプション |
| --- | --- | --- |
| `A:\RSDX8.EXE /lod` | 18画面、442,368画素 | `--rsdx8-lod` |
| [`A:\RSDX9.EXE /lod` と `/lodsw`](../../Guest/Windows2000/Voodoo2/d3d9/lod.inc) | 201画面、3,342,336画素 | `--rsdx9-lod` |

両方とも CPU と Metal で検査しました。Direct3D 9 はハードウェアとソフトウェアの頂点処理をそれぞれ通し、モード変更で5回リセットします。
別途、[遠近のついた面](../../Tests/RS/RS2D/XPDM/test-metal-lod8.inc)では有理式から画素ごとに期待値を計算し、描画失敗時の再描画も比較します。

### 0.8.20の異方性フィルタ

遠くに伸びる路面は、画面の1画素がテクスチャ上で細長い領域を占めます。
長い方向に合わせて両方向を縮小すると、横方向の細部までぼやけます。
[CPU と Metal 共通の計算](../../Sources/NP2Core/rs/voodoo2/aniso8.h)で、隣の画素への
座標変化からその領域の向きと長さを求め、長い軸に沿って最大8か所（[0.8.53 からは最大 16 か所](#0853-の異方性フィルタ)）を等間隔に読みます。
各点の間隔と短い軸の長さの大きい方からミップレベルを決めます。
読み取り先ごとに範囲外の扱いと sRGB 変換を適用し、補間した色を平均します。

- [Direct3D 9 の設定](https://learn.microsoft.com/en-us/windows/win32/direct3d9/anisotropic-texture-filtering)では
  `D3DSAMP_MINFILTER` に `D3DTEXF_ANISOTROPIC`、`D3DSAMP_MAXANISOTROPY` に2〜8を指定します。
  初期値の1は通常の線形縮小です。拡大とミップ間の補間はそれぞれのフィルタ指定に従います。
- 対応範囲は2Dテクスチャの縮小です。キューブ、ボリューム、拡大用にはこの機能を報告しません。
  Mac 側が `ND2_ANISOTROPY` を返すときだけ有効です。DDI 8 専用版の0.7.15でも
  テクスチャステージに同じ設定ができ、前節のミップレベル指定も使えます。
- [Windows 側の試験](../../Guest/Windows2000/Voodoo2/d3d9/aniso.inc)では、各段の色を変えた
  テクスチャを使い、1・2・4・8倍の切替、縦横と斜め、ミップなし、ミップ間の補間を調べます。
  Windows 2000 SP4、DirectX 9.0c で `A:\RSDX9.EXE /aniso` と `/anisosw` は
  各207画面、3,440,640画素、`A:\RSDX8.EXE /aniso` は18画面、442,368画素が一致しました。
  通常版の試験では `--rsdx9-aniso` または `--rsdx8-aniso` を使います。
- [方向と幅を指定した1,152条件](../../Tests/RS/RS2D/XPDM/test-aniso8.inc)に加えて、
  [遠近のある面](../../Tests/RS/RS2D/XPDM/test-metal-lod8.inc)の4倍・8倍の試験では
  各画素の期待値を独立に計算しました。3段の固定機能とピクセルシェーダー、
  Metal と失敗時の再描画を合わせた131,072画素が一致しました。

### 0.8.21の走査線と垂直同期

Windows 2000 が全画面で使う 60 Hz の仮想モニターを、ゲストの時計で進めます。
640×480、800×600、1024×768 の各 16・32 ビットに対応します。
1 周は順に 525、628、806 走査線です。総走査線数は
[DMT のタイミング表](https://github.com/torvalds/linux/blob/master/drivers/gpu/drm/drm_edid.c)
に合わせ、リフレッシュレートは表示ドライバが通知する 60 Hz に統一しています。
Mac の実際のディスプレイの走査位置や、ウインドウ表示の転送時刻とは独立に動作します。

- [DirectDraw の走査線](https://learn.microsoft.com/en-us/windows/win32/api/ddrawint/nc-ddrawint-pdd_getscanline)
  は上端が 0 です。垂直帰線中は `DDERR_VERTICALBLANKINPROGRESS` を返します。
  [帰線の開始待ち](https://learn.microsoft.com/en-us/windows/win32/api/ddrawint/nc-ddrawint-pdd_waitforverticalblank)
  を帰線中に呼ぶと、次の開始まで待ちます。終了待ちは次の表示開始まで待ちます。
- [ページ切り替え](https://learn.microsoft.com/en-us/windows/win32/api/ddraw/nf-ddraw-idirectdrawsurface7-flip)
  では、直前の同期切り替えから指定回数の帰線が来るまで待ちます。
  `DDFLIP_DONOTWAIT` でまだ切り替えられない場合は `DDERR_WASSTILLDRAWING` を返します。
  `DDFLIP_NOVSYNC` は帰線を待ちません。GPU が使っているページの保護はどちらでも有効です。
- DirectX 9.0c では [Direct3D の表示間隔](https://learn.microsoft.com/en-us/windows/win32/direct3d9/d3dpresent)
  を有効にするため、DirectDraw の `dwCaps2` と DDI 8・9 の `Caps2` の両方に
  `DDCAPS2_FLIPINTERVAL` と `DDCAPS2_FLIPNOVSYNC` を設定します。
  `PresentationIntervals` だけを変更した試験では、アプリから見えるフラグが 1 のままでした。
  `DEFAULT` と `ONE` の場合もランタイムが `1 << 24` を渡すことを確認しました。
- [Mac 側](../../Sources/NP2Core/rs/nd2.c)の機能レジスタ `0x58` が
  `ND2_RASTER` を返すときだけ使います。DDI 8 専用版では 0.7.16 からです。
  `0x5c` で状態を読み、`0x60` で待ちます。上位 16 ビットは 0 行目で進むカウンター、
  下位は帰線中、有効、14 ビットの走査線番号です。待ち用の読み取りで休止できるのは
  実行中の CPU の残り時間のうち最大 10 µs です。どちらも 32 ビット読み取り専用です。

[試験プログラム](../../Guest/Windows2000/Voodoo2/scanout.h)の
`A:\RSDX8.EXE /scanout` と `A:\RSDX9.EXE /scanout` は帰線の開始と終了、
可視領域の上半分と下半分、6 種類の表示間隔を調べます。各モードで 1 枚目の後の
12 回を計り、即時、既定、1、2、3、4 回ごとの順に約 0、200、200、400、600、800 ms
になることをゲスト側で確認します。これとは別に従来の画素検査も実行します。
通常版のテストには `--rsdx8-scanout` または `--rsdx9-scanout` を指定します。

### 0.8.22の描画待ちとDDI 8での同期試験

RS-GPU 0.8.22 と 0.7.17 は、対応する Mac 版と組み合わせると、前の画面を
描き終えるまでの間も [Windows のタイマーや割り込みを処理](rs-gpu.md#描画が次の画面更新にまたがる場合)
できます。古い組み合わせでは従来の待ち方を使います。

Direct3D 9 の `/scanout` はシェーダー 2.0 などの DDI 9 の試験を含むため、
DDI 8 版では走査線の検査まで進めません。0.8.22 の FD に入っている
`A:\RSDX9.EXE /raster` と `/rastersw` では、基本の 24 画面と同期だけを検査できます。
0.7.17 でハードウェアとソフトウェアの両方の頂点処理を試し、各 393,216 画素、
5 回のデバイス再設定、6 種類の表示間隔を確認しました。
通常版では `--rsdx9-fd 13900 --rsdx9-raster` に必要に応じて `--rsdx9-sw` を加えます。

### 0.8.23の表示予約とページの読み出し

[次の垂直帰線への予約](rs-gpu.md#次の垂直帰線で切り替えるページの予約)に対応しました。
DDI 8 では 0.7.18 から使えます。Direct3D 8・9 共通の
[走査試験](../../Guest/Windows2000/Voodoo2/scanout.h)では、DirectDraw 7 の
表裏 2 枚のページを 640×480、16 ビットで作り、次の手順を 8 色で繰り返します。

1. 裏ページを塗り、走査中に表示を要求します。
2. 切り替え直後に待ちなしで裏ページをロックします。成功した場合は、
   その時点で切り替えが完了したことを確認します。
3. 帰線終了後に、表示完了と次の切り替えの可否を確認します。
   表ページを読み、塗った色と一致するか検査します。

この手順は、表示要求の呼び出し中に切り替えを終える旧ドライバでも実行できます。

### 0.8.24のGlide用走査位置と切り替え間隔

[Glide 用 DLL](glide-windows.md#走査位置と画面の切り替え)から、走査中の行と列を
1 回の読み出しで取得できます。Mac 側のレジスタ `0x6c` は、下位 16 ビットに
`0x5c` と同じ行番号・有効ビット・帰線状態、上位 16 ビットに列番号を返します。
列番号には水平帰線の期間も含みます。行と列は同じ時刻のサンプルです。
読み出しによる待ち時間はありません。既存の DirectDraw の行番号や
Direct3D の表示間隔の選択肢は変わりません。

### 0.8.25のユーザークリップ平面

対応する Mac 版と DDI 9 の組み合わせで `MaxUserClipPlanes` が 6 になります。
[SetClipPlane](https://learn.microsoft.com/en-us/windows/win32/api/d3d9/nf-d3d9-idirect3ddevice9-setclipplane)
の係数を [表示ドライバ](../../Tests/RS/RS2D/XPDM/commands8.inc) が受け取り、
[Mac 側](../../Sources/NP2Core/rs/voodoo2/lighting8.h) で平面上と正の側を残します。
固定機能では複数のワールド行列の重みを反映した座標、頂点シェーダーでは
透視除算前の出力座標を使います。点は中心で判定してからスプライトに広げます。
ソフトウェア頂点処理済みの XYZRHW にこの処理を重ねることはありません。

平面を使う描画だけ、Mac の CPU で頂点を変換し、面を切ってから
通常の描画経路に渡します。追加のドライバを使わない Windows と、
旧版のホストやドライバを組み合わせた場合は、この機能を公開しません。
0.8.24 当時の Mac 版で 0.8.25 のディスクを起動し、従来の
`/scanout` の 207 画面、3,440,640 画素が一致することを確認しました。

[試験](../../Guest/Windows2000/Voodoo2/d3d9/clip.inc) は
`A:\RSDX9.EXE /clip` と `A:\RSDX9.EXE /clipsw` で実行できます。
ワールド変換とビュー変換を相殺した場合と、頂点シェーダーで W が 2 になる
場合に同じ六角形が残り、クリップを無効にすると四角形に戻ります。
状態ブロックの復元を含めて、各 225 画面、3,735,552 画素を照合します。
通常版の自動試験では `--rsdx9-clip` を指定します。

### 0.8.26の前面バッファ

[Glide 2 と 3 の前面描画](glide-windows.md#表示中の画面への描画)を追加しました。
DDI 8 の 0.7.19 でも同じページ転送と走査位置の取得を使えます。
通常の Direct3D や DirectDraw のアプリケーションは従来のページ切り替えを使います。

### 0.8.27の頂点入力

DDI 9 の頂点シェーダーで、[頂点宣言](https://learn.microsoft.com/en-us/windows/win32/direct3d9/d3ddecltype)に
次の形式を使えます。要素を詰めたまま Mac に転送し、[CPU](../../Sources/NP2Core/rs/voodoo2/vertex_program8.h)
と [Metal](../../Sources/NP2Core/rs/voodoo2/mesh_vs8.h) がそれぞれ読み出します。

| 入力 | 頂点シェーダーに渡す値 |
| --- | --- |
| `UBYTE4N` | 先頭から4バイトをそれぞれ255で割る。D3DCOLORのように赤と青は交換しない |
| `SHORT2N`、`SHORT4N` | 符号付き16ビットを32767で割り、下限を−1にする |
| `USHORT2N`、`USHORT4N` | 符号なし16ビットを65535で割る |
| `UDEC3`、`DEC3N` | 下位から10ビットずつ3成分。前者は整数値、後者は符号を拡張して511で割り、下限を−1にする |
| `FLOAT16_2`、`FLOAT16_4` | 半精度を単精度に変換する |

2成分の入力では Z を0、2成分と3成分では W を1とします。DDI 8 の宣言と固定機能の FVF は従来通りです。
[ドライバ](../../Tests/RS/RS2D/XPDM/ddraw.inc)は従来の機能レジスタを残し、`0x70` の上位16ビットが
`0x5232` でビット0と頂点シェーダー2.0が有効な場合に限り、
[DeclTypes](https://learn.microsoft.com/en-us/windows/win32/direct3d9/d3ddtcaps) の追加9ビットを返します。
旧 Mac 版 `74d85f1` との組み合わせでは追加形式を公開せず、`/clip` の225画面が一致しました。

[検査プログラム](../../Guest/Windows2000/Voodoo2/d3d9/formats.inc) は `A:\RSDX9.EXE /formats` と
`/formatssw` で、頂点シェーダー1.1と2.0を使い各形式の XYZ と W を別々の帯に描きます。
Windows 2000 と DirectX 9.0c で、デバイスの再設定5回を含む各237画面、3,932,160画素が一致しました。
通常版の試験は `--rsdx9-formats` を指定します。

### 0.8.28の描画完了通知

`D3DQUERYTYPE_EVENT` は、アプリケーションが発行済みの描画の完了を確認する機能です。最大256件をコンテキストごとに管理します。Mac側が対応するときだけ公開します。シーン内の照会でも、同じ送信に含まれる最後の描画まで待ってから完了を返します。処理中の描画をMetalに送り、失敗時はCPUでの再実行を終えてから応答します。照会自体でシーンを終了したり、画面を切り替えたりはしません。この方式では照会に後続する描画も待つ場合があります。

Windows 2000のDirectX 9.0cでは、4件を続けて発行した際にコマンド領域が36バイトしかない場合があります。[ドライバ](../../Tests/RS/RS2D/XPDM/queries9.inc)は先頭の1件を[結果として返し](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/d3dhal/ns-d3dhal-_d3dhal_dp2responsequery)、[続きがあること](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/d3dhal/ns-d3dhal-_d3dhal_dp2response)を通知します。次のコマンド長0の呼び出しでは応答に必要な範囲だけを確保し、残りの3件を44バイトで返します。

[ゲスト試験](../../Guest/Windows2000/Voodoo2/d3d9/event.inc) は `A:\RSDX9.EXE /event` と `/eventsw`、通常版では `--rsdx9-event` を指定します。1モードあたりシーン内で1回、終了後に4回、4回、1回の計10回、6モードで計60回です。状態だけを問い合わせる呼び出し、送信を促す `D3DGETDATA_FLUSH`、完了値の読み出し、同一オブジェクトの再使用とデバイス再設定時の再作成を含みます。可視画素数の照会は次の0.8.29で追加しました。

0.8.28と通常版の組み合わせでは、ハードウェア・ソフトウェア頂点処理とMetal・CPU描画を組み合わせた4通りで、各237画面、ゲスト3,932,160画素、Macの最終画面786,432画素が一致しました。各回でデバイスの再設定は5回、描画要求の拒否と再実行は0回でした。旧Mac版 `d31a4d1` との組み合わせでは `/formats` が通り、イベントの対応照会は `D3DERR_NOTAVAILABLE`（`8876086a`）を返しました。

### 0.8.29の可視画素数の照会

[`D3DQUERYTYPE_OCCLUSION`](https://learn.microsoft.com/en-us/windows/win32/direct3d9/d3dquerytype) は、指定した区間に描かれたサンプルのうち、シェーダーで破棄されず、アルファ、ステンシル、深度の各テストを通った数を返します。標準設定では1画素につき1サンプルです。2倍と4倍では、指定のマスクで有効な各サンプルを個別に数えます。同じ場所を2回描き、両方が通れば2回数えます。色や深度の書き込みを止めても、テストに通れば数えます。クリアは含みません。

[ドライバ](../../Tests/RS/RS2D/XPDM/queries9.inc)は描画完了の照会と合わせて1コンテキストに最大256件を管理します。複数の区間が重なった場合も描画ごとに1回だけ数え、各区間の開始時点からの差を返します。再度の開始で前の結果を破棄します。可視画素数を返せないMac版ではこの機能を公開しません。描画完了に対応する旧Mac版では `/event` が通り、可視画素数の対応照会は `D3DERR_NOTAVAILABLE`（`8876086a`）を返しました。

[ゲスト試験](../../Guest/Windows2000/Voodoo2/d3d9/occlusion.inc)は `A:\RSDX9.EXE /occlusion` と `/occlusionsw`、通常版では `--rsdx9-occlusion` を指定します。手前の正方形の16,384画素、奥に隠れる正方形の0画素、描画範囲を31×17に制限した527画素を調べます。アルファとステンシルで棄却される描画、入れ子の照会と外側の合計を含め、6モードで計60件を照合します。

照会区間内の描画は、先行する描画の完了後に個別に実行します。Metalでは[描画用の計算シェーダー](../../Sources/NP2Core/rs/voodoo2/shader8.h)の通過数を読み取ります。失敗時は処理途中の画素と集計を破棄し、CPUで描き直した数だけを返します。[復旧試験](../../Tests/RS/RS2D/XPDM/test-metal-ps20.inc)では、`texkill` で4分の1の画素を破棄する128×64の矩形を使い、6,144画素が残ることを確認します。照会を使わない場合は従来どおり描画をまとめて送信できます。

0.8.29の通常版で頂点処理2通りとMetal・CPU描画を組み合わせた4通りを試し、各237画面、ゲスト3,932,160画素、最終表示786,432画素が一致しました。5回のデバイス再設定を含み、ハードウェア頂点処理で5,424面、ソフトウェア頂点処理で5,493面です。Metal指定時は可視画素数の照会中もすべてMetalで処理しました。どの組み合わせでも拒否と再実行は0件でした。

### 0.8.30の複数の描画先

対応するMac版とDDI 9版ドライバを組み合わせると、1回の描画で[最大4枚のカラー画像](https://learn.microsoft.com/en-us/windows/win32/direct3d9/multiple-render-targets)を作れます。全画像で幅と高さをそろえ、[0.8.60 の機能](#0860-の異なるビット数への同時出力)を使わない場合は1画素のビット数もそろえます。16ビットではR5G6B5を使い、32ビットではX8R8G8B8とA8R8G8B8を併用できます。深度とステンシルは共通です。Mac側が対応を報告しない場合、同時に使える枚数は従来どおり1枚です。

- ピクセルシェーダー2.0で[色の出力レジスタ](https://learn.microsoft.com/en-us/windows/win32/direct3dhlsl/dx9-graphics-reference-asm-ps-registers-output-color) `oC0` から順に書きます。出力しなかった画像はそのまま残ります。描画先を割り当てていない出力は捨てます。
- アルファテストには1枚目の値を使います。深度とステンシルの判定、可視画素数の加算も1サンプルにつき1回です。各画像に同じ合成式を使い、書き込みを許す色とアルファの成分は個別に選べます。霧は1枚目に適用します。
- [ドライバ](../../Tests/RS/RS2D/XPDM/targets8.inc)は描画の直前にすべてのハンドルを解決します。[Mac側](../../Sources/NP2Core/rs/voodoo2/mrt9.h)は描画先同士、深度、表示中と切り替え待ちの画像との重なりを検査します。追加の3枚分の一時領域は必要になった時点で確保し、Metalの処理に成功したときだけ結果を書き戻します。失敗した場合は元の画像からCPUで再実行します。

[ゲスト試験](../../Guest/Windows2000/Voodoo2/d3d9/mrt.inc)は `A:\RSDX9.EXE /mrt` と `/mrtsw`、通常版の自動試験は `--rsdx9-mrt` です。各モードで4枚への部分クリア、4色の出力、同じ深度での描画の棄却、1枚目だけがアルファテストに落ちる場合、2枚だけへの加算合成を試します。可視画素数が48×48の2,304となることと、4枚の64×64画素すべてを確認します。

0.8.30の通常版で、ハードウェアとソフトウェアの頂点処理をそれぞれMetal描画とCPU描画で試しました。4通りとも5回のデバイス再設定を含む237画面でゲスト内4,030,464画素、Macの最終表示786,432画素が一致しました。ハードウェア頂点処理は5,472面、ソフトウェア頂点処理は5,541面です。Metalを選んだ場合は全てMetalで処理しました。どの組み合わせでも拒否と再実行は0件でした。0.8.29用のMac版で0.8.30のドライバを使った場合、複数描画先の検査は描画開始前に未対応となり、続く可視画素数の検査は完走しました。

`MTL_DEBUG_LAYER=1 Scripts/test-rs-xpdm --check --verify-metal` でMetalのAPI検証も行えます。[復旧試験](../../Tests/RS/RS2D/XPDM/test-metal-ps20.inc)は、4枚の合成結果や通過数を調べ、途中でMetalの作業用画像を破損させてもCPUで同じ結果に戻ることを確認します。1枚だけに描く場合も、計算シェーダーの未使用の出力引数には書き込み可能な1ワードを渡します。

この4回の通常速度区間でフレーム落ちは0回でした。消音での検証中、ハードウェア頂点処理とCPU描画の組み合わせでは音声の供給不足が1回ありました。ほかの3通りは0回でした。

### 0.7.20と0.8.31の深度バッファの読み書き

RS-GPUでDirect3D 8と9の `D3DFMT_D16_LOCKABLE` を選べます。Mac側も、描画後にVRAMからRAMへ一括転送する際の待ち合わせを修正した版が必要です。古いMac版では描画直後の読み出しで更新前の値を受け取ることがあります。

ドライバは[深度用の形式](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/ksmedia/ns-ksmedia-_ddpixelformat)として70を返します。このWindows 2000環境のランタイムは、従来の `D3DFMT_D16` も引き続き受け付けました。[LockRectで読み書き](https://learn.microsoft.com/en-us/windows/win32/direct3d9/accessing-surface-memory-directly)できるのは前者です。通常のD16でのロックは `D3DERR_INVALIDCALL` になりました。PCIのVoodoo2用ドライバでは形式の一覧を変更していません。

| 頂点処理 | Direct3D 8 | Direct3D 9 |
| --- | --- | --- |
| ハードウェア | `A:\RSDX8 /lockz` | `A:\RSDX9 /lockz` |
| ソフトウェア | `A:\RSDX8 /swlockz` | `A:\RSDX9 /lockzsw` |

`Scripts/test-rs-app-win2000` では `--rsdx8-lockz` または `--rsdx9-lockz` を、それぞれのFDを選ぶ引数に加えます。通常の描画試験に深度の検査が加わります。他の追加シーンとは組み合わせません。

640×480、800×600、1024×768の各16・32ビットで深度を3/4にクリアし、左上が(11, 13)の58×54画素を読み取ります。そこに手前と奥の値を交互に書き、外側を含む64×64画素に深度1/2の三角形を2枚描きます。外周と奥だけが置き換わり、手前の値が残ることを確認します。6モード合計で43,368点です。

Windows 2000のDDI 8版とDDI 9版で上の4通りを実行し、どちらのドライバも14,064面をMetalで描きました。通常版のDDI 8とCPU描画、DDI 9とMetal描画でも4通りずつ、深度と最終表示が一致しました。いずれも描画拒否と再実行は0件でした。

### 0.7.21と0.8.32の動的テクスチャ

Direct3D 8 にも `D3DCAPS2_DYNAMICTEXTURES` を報告します。Direct3D 9 の既存の対応に加え、
[Windows 版 Glide の書き込み](glide-windows.md#ピクセルパイプラインを通す書き込み)でも
必要なときだけ 16 ビットまたは 32 ビットの作業領域を確保できます。

`A:\RSDX8.EXE /dynamic` と `A:\RSDX8.EXE /swdynamic` でハードウェアとソフトウェアの
頂点処理を試せます。[試験](../../Guest/Windows2000/Voodoo2/d3d8/demo.c)では、
6 形式の 128×128 テクスチャに `D3DLOCK_DISCARD` で全体を書き、中央 64×64 だけを
別の色で更新します。同じテクスチャを 3 画面続けて使い、毎回、外側の色と内側の色を
両方変えます。DDI 8 と DDI 9 の Windows 2000 で各 18 画面、442,368 画素が一致しました。
通常版の `--rsdx8-dynamic` では Mac の最終表示 24,576 画素も確認します。

### 全画面のアンチエイリアス

0.7.22 と 0.8.33 から、Mac 側も対応しているときに、フリップする全画面の描画先で
2 倍と 4 倍を選べます。全画面での対象は `R5G6B5`、`X8R8G8B8`、`D16` と、
対応機での `D24S8` および [`D24X8`](#ステンシルを使わない-24-ビット深度) です。
通常の描画先と同じく最大 1024×768 です。ロックできる深度、
複数のカラーターゲットへの同時描画との組み合わせは対象外です。
以前の Mac 版と組み合わせる場合は追加機能を報告しません。

[表示ドライバ](../../Tests/RS/RS2D/XPDM/caps8.inc)は、Direct3D 9 に
[`NONMASKABLE` の品質段階](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/d3dhal/ns-d3dhal-_dd_multisamplequalitylevelsdata)
も 2 段階返します。品質 0 が 2 倍、品質 1 が 4 倍です。この場合は全サンプルが有効です。
番号を指定する 2 倍と 4 倍では `D3DRS_MULTISAMPLEMASK` で書き込むサンプルを選べます。
`D3DRS_MULTISAMPLEANTIALIAS` をオフにすると中心位置で判定します。

2 倍は対角の 2 点、4 倍は回転した格子の 4 点です。シェーダーはサンプルごとに実行し、
0.8.57 でシェーダーモデル 2 と 3 の入力の[補間位置](#0857-のマルチサンプル時の補間位置)を揃えています。
各サンプルの色、深度、ステンシルを独立に保持し、表示用の色は各チャンネルで四捨五入した平均です。
[書き戻し](../../Sources/NP2Core/rs/voodoo2/resolve8.h)では表示用のページと個別のサンプルを分けます。
`EndScene`、描画先の切り替え、部分消去、保存と復帰で過去の深度を引き継げます。
サンプルを使っている途中で保存したステートには、対応する Mac 版が必要です。

| 頂点処理 | Direct3D 8 | Direct3D 9 | 画面外の Direct3D 9、DDI 9 版のみ |
| --- | --- | --- | --- |
| ハードウェア | `A:\RSDX8 /aa` | `A:\RSDX9 /aa` | `A:\RSDX9 /resolve` |
| ソフトウェア | `A:\RSDX8 /swaa` | `A:\RSDX9 /aasw` | `A:\RSDX9 /resolvesw` |

[全画面試験](../../Guest/Windows2000/Voodoo2/samples.h)は 640×480、800×600、1024×768 の各 16・32 ビットで、
斜辺、サンプルのマスク、深度を保った重ね描き、部分消去を調べます。
`Present` の後に Windows のランタイムを通して表示面を読み、Direct3D 8 は 24 枚で 393,216 画素、
9 は `NONMASKABLE` を含む 28 枚で 458,752 画素を比較します。
`Scripts/test-rs-app-win2000` で `--rsdx8-aa` または `--rsdx9-aa` を使うと、
最後に Mac に届いた 1024×768 の表示も全画素比較します。

[画面外の試験](../../Guest/Windows2000/Voodoo2/d3d9/resolve.inc)では、
描画先を切り替えてから `ColorFill` で一部を緑に塗り、再び描画して
[`StretchRect` で 1 枚に合成](https://learn.microsoft.com/en-us/windows/win32/api/d3d9/nf-d3d9-idirect3ddevice9-stretchrect)します。
塗った色が残ること、画面端で半画素が欠けないこと、小さなビューポートの外に書き込まないことを
合計 65,536 画素で調べます。可視サンプル数の照会では、マスクで 1 点だけ指定した 64×64 の
矩形が 4,096、全点を有効にした 43×45 の矩形が 2 倍で 3,870、4 倍で 7,740 になることも確かめます。
`--rsdx9-resolve` ではこの検査が通った後に全画面試験へ進みます。

ソフトウェア頂点処理で左端が半分欠けた例では、Windows が座標 −0.5 を 0 で切ってから渡していました。
[画面外の描画可能範囲](https://learn.microsoft.com/en-us/windows/win32/api/d3d9caps/ns-d3d9caps-d3dcaps9)
を ±2048 と報告し、元の頂点を保ったまま [表示ドライバ](../../Tests/RS/RS2D/XPDM/commands8.inc)
でビューポートとシザー矩形の共通部分に書き込みを制限します。
余白の有無で Windows が分割する三角形の数も変わるため、描画回数と三角形数は組で検査します。

### ウインドウの移動と透明度の検証

0.7.23 と 0.8.34 では、[ウインドウの転送用の形式](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/ksmedia/ns-ksmedia-_ddpixelformat)
にも 2 倍と 4 倍を報告します。ウインドウは表示済みの画像をデスクトップに転送します。
全画面のページ切り替えが起きないため、通常版の試験では `--flips` と `--gpu-log` を外します。

| 頂点処理 | Direct3D 8 | Direct3D 9 | 画面外のアルファを含む Direct3D 9、0.8.34 |
| --- | --- | --- | --- |
| ハードウェア | `A:\RSDX8 /aawin` | `A:\RSDX9 /aawin` | `A:\RSDX9 /resolvealpha` |
| ソフトウェア | `A:\RSDX8 /swaawin` | `A:\RSDX9 /aawinsw` | `A:\RSDX9 /resolvealphasw` |

[ウインドウ試験](../../Guest/Windows2000/Voodoo2/samples.h)では 320×240 と 512×384 を使います。
それぞれを 2 か所に表示し、描画前後にウインドウの外周 1 画素が変わらないことも確認します。
Windows 2000 SP4 の 1024×768、16 ビットと 32 ビットのデスクトップで、各頂点処理について
Direct3D 8 で 4 枚、65,536 画素、9 で 8 枚、131,072 画素が一致しました。
通常版の `--rsdx8-aawin` と `--rsdx9-aawin` では、最後のウインドウの中も 196,608 画素すべて比較します。
0.7.23 で Direct3D 9 を試すときは、0.8.34 の FD に入っている試験プログラムだけを使えます。

0.8.34 の 32 ビットデスクトップでは、ウインドウのバックバッファに
[`A8R8G8B8` を指定](https://learn.microsoft.com/en-us/windows/win32/direct3d9/d3dpresent-parameters)できます。
`A:\RSDX9 /aargb` と `A:\RSDX9 /aargbsw`、通常版の `--rsdx9-aargb` で試せます。
デスクトップではアルファ値が見えないため、表示の直前に `StretchRect` で別の面にサンプルをまとめ、
`GetRenderTargetData` で読み戻します。消去した領域の 16、三角形の内側の 255、斜辺の 136、
サンプルマスクで書き分けた 70 と 230 の加重平均、部分消去した領域の 124 を照合します。
8 枚の全 1,093,632 画素でアルファ値が一致し、表示後の色と外周の検査も通りました。

`--rsdx9-resolve-alpha` は 0.8.34 の `A8R8G8B8` の描画先を画面外の試験に加えます。
消去、三角形、塗りつぶし、マスク付きの描画、ビューポート内の描画で透明度を変えます。
輪郭の半分だけが覆われた画素では 16 と 254 の平均の 135 が必要です。
16 ビットと 32 ビットの従来の試験を含め、6 枚、合計 98,304 画素を検査します。

### 0.8.38の立体テクスチャ

DDI 9版で、奥行きのあるテクスチャに対応しました。Mac版から対応の通知を受けたときだけ、[対応形式](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/d3dumddi/ns-d3dumddi-_formatop)に `D3DFORMAT_OP_VOLUMETEXTURE` を加えます。0.8.38ではX8R8G8B8とA8R8G8B8を扱い、幅、高さ、奥行きはそれぞれ1から128までの2の累乗です。アプリが用意したミップマップを使います。立体テクスチャの自動生成と異方性フィルターは対象外です。

- [表示ドライバ](../../Tests/RS/RS2D/XPDM/volume_surfaces9.inc)は[各面の間隔](https://learn.microsoft.com/en-us/windows/win32/api/ddrawint/ns-ddrawint-dd_surface_global)を確認します。幅と高さがともに1でも、奥行きが2以上なら縮小は続きます。縮小画像をひとまとめに確保する場合は、全段の転送に成功してから下位レベルを公開します。
- [転送処理](../../Tests/RS/RS2D/XPDM/volumes9.inc)は [D3DHAL_DP2VOLUMEBLT](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/d3dhal/ns-d3dhal-_d3dhal_dp2volumeblt) の指定範囲を各段へ写します。更新領域の終端は各軸で切り上げ、すべての転送元と転送先を確認してから書き込みます。
- [CPUとMetalの共通処理](../../Sources/NP2Core/rs/voodoo2/volume_math8.h)は、UとVに加えてWの変化から縮小率を求めます。線形補間時は隣り合う2面を合成し、必要に応じて2段のミップマップを合成します。Wの範囲外の扱いはサンプラーごとに指定できます。

[Windows 2000での試験](../../Guest/Windows2000/Voodoo2/d3d9/volume.inc)は `A:\RSDX9.EXE /volume` と `/volumesw`、通常版での自動試験は `--rsdx9-volume` です。従来の `/mrt` の試験に6画面ずつ加え、8×4×16の5段を使って動的な書き込み、再設定後の管理テクスチャ、2面だけの部分更新、システムメモリからの転送、W方向の縮小と境界色を検査します。固定機能と `ps_2_0` のサンプラー15を使います。

[Mac側の検査](../../Tests/RS/RS2D/XPDM/test-metal-volume8.inc)では固定機能、ピクセルシェーダー1.1、1.4、2.0の4経路で、Wの5種類のアドレス指定と3種類のフィルター条件を試しました。送信後にテクスチャを書き換え、Metalでの処理とエラーからのCPUでの再実行を合わせた122,880画素が期待値と一致しました。

0.8.38の通常版で、ハードウェアとソフトウェアの頂点処理をそれぞれMetalとCPUで試しました。4通りとも5回のデバイス再設定を含む273画面でゲスト内4,620,288画素、Macの最終表示786,432画素が一致しました。各回で5,556面を処理し、描画の拒否、再実行、フレーム落ちは0件でした。別の試験では最大の128×128×128を2個と細長い3個の全8段を同時に確保しました。全行の両端に異なる値を書き、画像を逆順に読み戻して、動的、管理、システムメモリの各方式で88,031箇所が一致しました。

0.8.37用のMac版と0.8.38のドライバでは、立体テクスチャは描画開始前の機能確認で未対応となり、続く `/mrt` は237画面すべてが一致しました。

初回の消音試験での音声バッファ不足は、Metalのハードウェア頂点処理で0回、ソフトウェア頂点処理で571回、CPU描画ではそれぞれ1回、2回でした。571回の試験では表示番号203から204までに実時間3.190秒を要し、GPUの処理は0.08 msでした。単独で再試験した同区間は0.186秒で、通常速度60.37 fps、音声バッファ不足とフレーム落ちは0回でした。初回の停止原因は未特定です。

### ミップマップの自動生成

RS-GPU 0.8.40では、2次元と立方体の `A8R8G8B8` と `X8R8G8B8` で
[縮小画像の自動生成](https://learn.microsoft.com/en-us/windows/win32/direct3d9/automatic-generation-of-mipmaps)を使えます。
アプリから見えるのは元画像の1段だけです。ドライバは[サーフェスの属性](https://learn.microsoft.com/en-us/windows/win32/api/ddraw/ns-ddraw-ddscaps2)を見て、
1×1までの縮小画像を各面と一緒に確保します。立体テクスチャや圧縮形式には自動生成を通知しません。

Windows 2000のランタイムは、管理テクスチャの転送前に
[生成要求](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/d3dhal/ns-d3dhal-_d3dhal_dp2generatemipsublevels)を送ることがあります。
[表示ドライバ](../../Tests/RS/RS2D/XPDM/autogen9.inc)は転送、書き換え、描画、フィルター変更を追跡し、画像を使う時点で縮小を要求します。
立方体では、面ごとに転送される画像と共通のハンドルを対応付けます。通常の多段構成を指定した場合はアプリが渡した各段を保持します。

[Mac側](../../Sources/NP2Core/rs/voodoo2/generate9.h)は描画の完了を待ち、全段と全6面の領域が互いに重ならず、表示中のページにも重ならないことを確かめてから、CPUで縮小します。
点抽出と線形補間に対応します。異方性の指定では縮小に線形補間を使い、描画時の異方性フィルターは別に処理します。
[単体試験](../../Tests/RS/RS2D/XPDM/check-autogen9.inc)では、幅か高さが1の画像や奇数寸法を含めて1,277,052画素を別計算で照合しました。

[Windows用試験](../../Guest/Windows2000/Voodoo2/d3d9/autogen.inc)を `A:\RSDX9.EXE /autogen` または `/autogensw` で実行します。
通常版の自動試験では `--rsdx9-autogen` を指定します。`/volume` に各11画面を加え、バインド中の動的な書き換え、管理テクスチャとフィルターの切り替え、描画先の塗りつぶし、立方体の6面を検査します。

0.8.40の通常版ではMetalとCPU描画、それぞれでハードウェアとソフトウェアの頂点処理を試しました。
4通りとも5回のデバイス再設定を含む339画面で、ゲスト内5,701,632画素とMacの最終表示786,432画素が一致しました。
各回6,048面を処理し、描画拒否、CPUへの再実行、フレーム落ちは0件でした。

| 描画 | 頂点処理 | 通常速度区間 | 消音試験の音声バッファ不足 |
| --- | --- | ---: | ---: |
| Metal | ハードウェア | 60.351 fps | 8回 |
| Metal | ソフトウェア | 60.362 fps | 2回 |
| CPU | ハードウェア | 60.254 fps | 60回 |
| CPU | ソフトウェア | 60.365 fps | 0回 |

音声バッファは100 msです。Mac上で別の検証も進めていたため、この差から描画方式ごとの音声の優劣は判断できません。
0.8.39用のMac版と0.8.40のドライバを組み合わせると、自動生成は描画前の機能照会で未対応となり、続く `/volume` は273画面が一致しました。

### 0.8.41の立体テクスチャの形式と部分更新

各辺が2の累乗で最大128の立体テクスチャに、次の21形式を使えます。Mac版が `ND2_VOLUME_FORMATS` を返すときだけ、0.8.38の2形式から拡張します。
深度、符号付きバンプマップ、立体画像への直接描画、自動ミップ生成は対象外です。

| 種類 | 形式 |
| --- | --- |
| RGBと透明度 | R5G6B5、X1R5G5B5、A1R5G5B5、A4R4G4B4、X8R8G8B8、A8R8G8B8 |
| 輝度とアルファ | L8、A8、A4L4、A8L8、L16 |
| その他の配列 | R3G3B2、A8R3G3B2、X4R4G4B4、A8B8G8R8、X8B8G8R8 |
| [4×4画素の圧縮](https://learn.microsoft.com/en-us/windows/win32/direct3d9/compressed-texture-formats) | DXT1、DXT2、DXT3、DXT4、DXT5 |

Windows 2000のDirect3D 9は、システムメモリ上の8×8×16のDXT1画像を幅16バイト、高さ2行、奥行き16の形式未指定のデータとして渡すことがあります。
[転送処理](../../Tests/RS/RS2D/XPDM/volumes9.inc)は各段階の行幅と行数を検査し、転送先で形式が決まってから画素単位の寸法を復元します。
1×1でも1面につき1ブロックを使います。奥行きの異なる面をまたいで1ブロックにまとめることはありません。

ビデオメモリ上のFOURCC形式は、[部分ロック](https://learn.microsoft.com/en-us/windows/win32/api/ddrawint/ns-ddrawint-dd_lockdata)の先頭をドライバが計算します。
奥行きの指定があるときは矩形の上位16ビットから読みます。今回のWindows 2000ではOSが奥行きの分を加算したので、ドライバ側は縦横だけを計算します。
また、1つの三角形でUやVの値が一定なら、その値を補間後も維持します。8画素の画像で0.75が0.74999994に変わり、手前の画素が選ばれるケースを修正しました。

[Windows用試験](../../Guest/Windows2000/Voodoo2/d3d9/volume-formats.inc)は `A:\RSDX9.EXE /volfmt` と `/volfmtsw`、通常版では `--rsdx9-volfmt` を使います。
動的な直接書き込み、管理テクスチャ、システムメモリからの `UpdateTexture` をそれぞれ検査します。最初の4枚の面を残し、次の4枚の右下だけを書き換えます。
8×8×16から1×1×1までの5段階と、最上位のアルファ値を別々に描画します。

- Windows 2000の検証用複製で、ハードウェアとソフトウェアの頂点処理はそれぞれ393画面、6,586,368画素が一致しました。解像度と色数の切り替えに伴うデバイスの再設定は各5回です。
- 署名済みの通常版ではMetalとCPU描画に各頂点処理を組み合わせた4通りで、上記の画素とMac側の最終表示786,432画素が一致しました。各回10,584枚の三角形を描画し、描画拒否、再実行、フレーム落ちはいずれも0件でした。通常速度区間は60.363〜60.367 fps、消音試験の音声バッファ不足は各回0〜1件でした。
- Macの単体試験では、元のデータを上書きした後のMetal描画と、失敗を模擬した後のCPU再描画を合わせて430,080画素が一致しました。
- 0.8.40用のMac版では追加形式を使う試験が開始前の機能確認で止まり、従来の `/autogen` は339画面が一致しました。

### 0.8.42の平面と立方体の圧縮テクスチャ

DXT1〜5のミップマップを使うとき、Windows 2000では立体テクスチャと同様に、システムメモリ上の画像の形式が転送まで分からない場合があります。
たとえば8×8のDXT1を縮小すると、先頭は幅16バイトで2行、続く4×4、2×2、1×1はすべて幅8バイトで1行です。
[面の登録時](../../Tests/RS/RS2D/XPDM/cubes8.inc)に各段階の行幅、行数、アドレスを保持し、
[転送時](../../Tests/RS/RS2D/XPDM/blits9.inc)に転送先の形式と全段階の寸法を照合します。
立方体では面ごとに縮小画像をたどります。領域の大きさが同じでも別の段階として扱います。

転送先を先に作る場合も、[DDSCAPS3_LIGHTWEIGHTMIPMAP](https://learn.microsoft.com/en-us/windows/win32/api/ddraw/ns-ddraw-ddscaps2) の指定に従って縮小画像の領域を確保します。
初回の全体転送が終わるまでこの領域は描画に使いません。立方体では6面がそろうまで待ちます。
ビデオメモリの一部をロックするときは4画素ごとに1ブロック分のアドレスを加算します。8×8のDXT1の右下を指定したときの先頭は、画像の先頭から24バイト後です。

[Windows用試験](../../Guest/Windows2000/Voodoo2/d3d9/blocks.inc)は `A:\RSDX9.EXE /blocks` と `/blockssw`、通常版では `--rsdx9-blocks` を使います。
12×8の平面と8×8の立方体の各面に4段階の画像を書き込み、最上位の4×4画素だけを更新します。各段階の色とアルファを別々に読み戻します。
直接書き込み、管理テクスチャ、システムメモリからの転送を試し、最後の方法では16ビット表示で転送先、32ビット表示で転送元を先に作ります。

- Windows 2000の検証用複製で、ハードウェアとソフトウェアの頂点処理はそれぞれ429画面、7,176,192画素が一致しました。別に縮小画像を含めて2段階だけの画像も試しました。
- 署名済みの通常版はMetalとCPU描画、各頂点処理を組み合わせた4通りで、上記の画素とMac側の最終表示786,432画素が一致しました。各回20,664枚の三角形を描画し、描画拒否、再実行、フレーム落ちは0件です。通常速度区間は60.361〜60.363 fps、消音試験の音声バッファ不足は各回0〜3件でした。
- [Macの単体試験](../../Tests/RS/RS2D/XPDM/test-program9.inc)では、4〜2048画素の縦横13通りと2種類のブロック長を組み合わせた338通りを検査します。L8との区別、領域の終端を越える転送の拒否、DXT1〜5の部分更新も検査します。

### 0.8.43の頂点ごとの条件分岐

Macが `ND2_VS2X` を返すときだけ、[頂点シェーダー2.0の追加機能](https://learn.microsoft.com/en-us/windows/win32/direct3d9/d3dvs20caps)を有効にします。
`VertexShaderVersion` の値は2.0のままです。`VS20Caps` で一時レジスタ32本、動的な分岐の深さ24、条件付き書き込みに対応すると知らせます。
ループとサブルーチンの呼び出しはそれぞれ深さ4までです。

- [vs_2_x](https://learn.microsoft.com/en-us/windows/win32/direct3dhlsl/dx9-graphics-reference-asm-vs-2-x) は各頂点の値で処理を変えられます。
  `setp` で4成分を比較し、結果を保持する `p0` の各成分で書き込みを選択できます。条件の反転、単一成分の全成分への複製、条件を満たすときの呼び出しとループからの脱出を扱います。
- Windows 2000 SP4とDirectX 9.0cでは、アプリから渡した `0xfffe0201` がドライバの `CREATE_FUNC9` で `0xfffe0200` になりました。拡張命令はそのまま届きます。
  [ドライバ](../../Tests/RS/RS2D/XPDM/functions20.inc)は通常の2.0の条件を満たさないとき、追加機能が有効なら拡張形式でも検査します。
  [Mac側](../../Sources/NP2Core/rs/voodoo2/vertex_program20.h)でも命令と参照先を検査し、頂点ごとに実行数を制限します。
- 頂点シェーダーの減算を直接 `D3DSIO_SUB` として渡すと、Windowsは作成時に `D3DERR_INVALIDCALL` を返しました。[命令の仕様](https://learn.microsoft.com/en-us/windows-hardware/drivers/display/instruction-token)に従い、2番目の入力の符号を反転した加算で表現しています。

[Windows用試験](../../Guest/Windows2000/Voodoo2/d3d9/vs2x.inc)は `A:\RSDX9.EXE /vs2x` と `/vs2xsw`、通常版は `--rsdx9-vs2x` を使います。
1回の描画で16区画に異なる色を入力します。分岐とサブルーチン、成分ごとの条件付き書き込み、ループ途中の脱出を別々に試します。
Windows 2000の検証用複製では、頂点処理の2通りでそれぞれ447画面、7,471,104画素が一致しました。ハードウェア頂点処理で頂点シェーダー2系の描画は162件、ソフトウェアでは0件です。
[Macの単体試験](../../Tests/RS/RS2D/XPDM/test-program2x.inc)は比較条件、書き込み対象、成分選択と反転の13,500通りに加え、ループ変数の復元、呼び出しの上限、不正な指定の拒否を確認します。

0.8.43 の通常版では Metal と CPU のそれぞれで両方の頂点処理を試しました。
各回で 5 回のデバイスリセットを経て、上記の画素に加え最後に表示した 786,432 画素が一致しました。
描画の拒否と再実行、表示フレームの欠落は 4 回とも 0 件でした。
CPU 描画にソフトウェア頂点処理を組み合わせた回では音声バッファの不足を 8 回記録しました。

0.7.28 と 0.8.44 で対応した [Glide の霧](glide-windows.md#距離に応じた霧) は、通常版の Metal と CPU で検査しました。
各 6 画面で、Glide 2.1 は 104,448 画素、Glide 2.x と 3 はそれぞれ 393,216 画素が一致しました。

### 0.7.29 と 0.8.45 の画素ごとの霧

Direct3D 8 と 9 で [テーブルフォグ](https://learn.microsoft.com/en-us/windows/win32/direct3d9/pixel-fog) の線形、指数、指数二乗の 3 種類を選べます。
対応する Mac 版と表示ドライバを組み合わせたときに `FOGTABLE`、`ZFOG`、`WFOG` を通知します。
[頂点フォグと同時に指定された場合](https://learn.microsoft.com/en-us/windows/win32/direct3d9/fog-state) は画素ごとの指定を優先します。
Glide の霧の表とは計算方法も指定方法も異なります。

Windows 2000 SP4 では、ハードウェア頂点処理のときは投影行列で Z と W を区別できます。
ソフトウェア頂点処理では透視投影に変えてもドライバ側の行列が単位行列のままになる例がありました。
同じ描画で届いた `D3DNTHAL_DP2WINFO` の近端と遠端は、平行投影で同じ値、透視投影で異なる値でした。
[表示ドライバ](../../Tests/RS/RS2D/XPDM/commands8.inc)ではこの範囲も記録し、投影行列が届いたときは以前の範囲を破棄します。
テクスチャがなく深度テストも無効な場合でも、W を使う面では各頂点の逆数を補間してから画素ごとに逆数を取ります。

[Windows 用試験](../../Guest/Windows2000/Voodoo2/pixel-fog.h)では、青い面に赤い霧をかけます。
バックバッファから色を読み戻し、描画処理とは独立に求めた期待値と照合します。
幅 128、高さ 64 の中で、Z と W による 3 通りずつの計算、頂点フォグとの同時指定、無効化を試します。
640×480、800×600、1024×768 の 16 ビットと 32 ビットで計 49,152 画素です。

| 試験 | ハードウェア頂点処理 | ソフトウェア頂点処理 | Mac 側の通常版試験 |
| --- | --- | --- | --- |
| Direct3D 8 | `A:\RSDX8 /fog` | `A:\RSDX8 /swfog` | `--rsdx8-fog`、必要に応じて `--rsdx8-sw` |
| Direct3D 9 | `A:\RSDX9 /fog` | `A:\RSDX9 /fogsw` | `--rsdx9-fog`、必要に応じて `--rsdx9-sw` |

[Mac の描画試験](../../Tests/RS/RS2D/XPDM/test-metal-depth9.inc)は深度バイアスの影響、Metal の描画と計算、送信失敗後の CPU 再描画を含め 262,144 画素を比較します。
[画面端を横切る面](../../Tests/RS/RS2D/XPDM/test-metal-mesh8.inc)でもフラットシェーディングと滑らかな補間を使い分け、さらに 262,144 画素を確認します。

署名した通常版で、Direct3D 8 には 0.7.29、Direct3D 9 には 0.8.45 を使いました。
各版とも Metal と CPU の両方で、ハードウェアとソフトウェアの頂点処理を確認しました。
全 8 回で上記の 49,152 画素が一致し、続く基本試験も全画素が一致しました。
描画拒否、再実行、フレーム落ちはいずれも 0 件です。並行してほかの試験を動かした状態で音声バッファの不足は各 1〜6 回ありました。

| API | 基本試験 | 基本試験で読み戻した画素 | 最後に表示した画面での確認 | 霧を含む三角形の総数 |
| --- | ---: | ---: | ---: | ---: |
| Direct3D 8 | 18 画面 | 442,368 | 24,576 | 7,680 |
| Direct3D 9 | 24 画面、5 回リセット | 393,216 | 786,432 | 864 |

0.8.44 用と 0.8.45 用で、Mac と表示ドライバの片方だけを更新した組み合わせも調べました。
どちらも 3 種類の機能ビットは立たず、続けて実行した Direct3D 8 の基本 18 画面と Direct3D 9 の基本 24 画面が一致しました。

### 0.8.46 のピクセルシェーダー ps_2_b

[ps_2_b の追加機能](https://learn.microsoft.com/en-us/windows/win32/direct3d9/d3dxgetpixelshaderprofile)を、対応する Mac と DDI 9 で試せます。
`PixelShaderVersion` は 2.0 のままです。[PS20Caps](https://learn.microsoft.com/en-us/windows/win32/direct3d9/d3dps20caps) で
一時レジスタ 32 個、命令 512 スロット、テクスチャ命令数の個別制限なしを通知します。
[命令ごとの消費量](https://learn.microsoft.com/en-us/windows/win32/direct3dhlsl/dx9-graphics-reference-asm-ps-instructions-ps-2-x)は異なります。例えば 2D の通常の読み出しは 1、立方体は 4、バイアス付きは 6 スロットです。

- PC-9821 版 Windows 2000 SP4 の Direct3D 9.0c では、アプリから渡した `0xffff0201` が
  ドライバの `CREATEPIXELSHADER` に届く時点で `0xffff0200` に変わりました。512 スロットの試験で長さは 10,260 バイトでした。
- [Windows 側](../../Tests/RS/RS2D/XPDM/pixels20.inc)では 2.0 の命令列を従来の形式で検査します。
  範囲を超える場合は Mac が拡張に対応していれば再度検査し、最大 3 ブロックに分けて渡します。
  [Mac 側](../../Sources/NP2Core/rs/voodoo2/pixel_draw8.h)でも全ブロックを読み、命令列やレジスタ番号を検査してから描画します。
- [Windows 用試験](../../Guest/Windows2000/Voodoo2/d3d9/ps2b.inc)は `A:\RSDX9.EXE /ps2b` と `/ps2bsw` です。
  512 スロットを使い切る色反転、32 個の一時レジスタと 36 回のテクスチャ参照、4 番目の成分による画素の破棄と深度出力を、3 解像度、各 16・32 ビット色で確認します。
  通常版では `--rsdx9-ps2b --frames 26800` を指定します。

Windows 2000 で CPU 描画を使った試験では、ハードウェアとソフトウェアの両方の頂点処理で
各 465 画面、7,766,016 画素が一致しました。各 5 回の画面の再設定を含み、描画拒否と再実行は 0 件です。
0.8.45 から Mac と表示ドライバの片方だけを更新した 2 通りでも、拡張機能は通知されず、
直後の `/vs2x` は各 447 画面、7,471,104 画素が一致しました。

署名済み通常版で、Metal と CPU 描画のそれぞれで両方の頂点処理を試しました。
4 通りとも 465 画面の検査に合格し、Mac での最終画面 786,432 画素も一致しました。
描画拒否、再実行、フレーム落ちは 0 件です。通常速度の消音試験で音声バッファ不足は、
頂点処理をハードウェア、ソフトウェアの順に試して、Metal が 4 件と 2 件、CPU が 33 件と 16 件でした。

### 0.8.47 のピクセルシェーダー ps_2_a

[ps_2_a](https://learn.microsoft.com/en-us/windows/win32/direct3d9/d3dxgetpixelshaderprofile) の機能を追加しました。
DDI 9 の [PS20Caps](https://learn.microsoft.com/en-us/windows/win32/direct3d9/d3dps20caps) で 5 個の機能ビットを通知し、
一時レジスタ 32 個と 512 スロットは引き続き使えます。`ps_2_b` のプログラムも動作します。

- [比較命令](https://learn.microsoft.com/en-us/windows/win32/direct3dhlsl/setp-comp---ps)で条件を求め、
  色の各成分について書き込みを制御できます。命令の入力とサンプラーの出力で成分の順序を指定できます。
- [横方向](https://learn.microsoft.com/en-us/windows/win32/direct3dhlsl/dsx---ps)と縦方向の差分が必要なときは、
  2×2 画素の組で途中の計算結果を求めます。[texldd](https://learn.microsoft.com/en-us/windows/win32/direct3dhlsl/texldd---ps) では
  シェーダーから受け取った差分でテクスチャの細かさを選べます。前の読み出しの結果を次の座標に使う回数にも個別の上限はありません。
- [試験プログラム](../../Guest/Windows2000/Voodoo2/d3d9/ps2a.inc)は条件付きの色の書き込み、積の差分、
  左右で異なるミップレベル、8 回の連続した参照を確認します。`A:\RSDX9.EXE /ps2a` または `/ps2asw` で実行できます。
  通常版の自動試験では `--rsdx9-ps2a --frames 27500` を指定します。

Mac と表示ドライバの片方を 0.8.46 にした両方の組み合わせで、新しい機能は通知されず、
`/ps2b` は各 465 画面、7,766,016 画素が一致しました。

署名済み通常版は Metal と CPU 描画にハードウェア・ソフトウェアの両頂点処理を組み合わせ、
4 通りとも各 5 回のデバイス再設定と 489 画面を完了しました。Windows 側の 8,159,232 画素と
Mac で取得した最終画面の 786,432 画素が一致し、描画拒否、再実行、フレーム落ちは 0 件でした。
通常速度の消音試験で音声バッファ不足は、頂点処理をハードウェア、ソフトウェアの順に試して、
Metal が 0 件と 2 件、CPU が 12 件と 15 件でした。

### 0.8.48 のピクセルシェーダーの静的な分岐

同じ描画要求の全画素で共有する整数と真偽値を使って、分岐、繰り返し、サブルーチンの呼び出しができます。
[Direct3D 9 の仕様](https://learn.microsoft.com/en-us/windows/win32/direct3dhlsl/dx9-graphics-reference-asm-ps-instructions-flow-control)に従い、
条件分岐は 24 段、繰り返しと呼び出しはそれぞれ 4 段まで独立に数えます。
格納できる命令は 512 スロットで、繰り返しを展開した実行回数は 65,535 回までです。

- [Windows 側](../../Tests/RS/RS2D/XPDM/pixels20.inc)で `i0`〜`i15` と `b0`〜`b15` の値を保持し、描画時にシェーダー内の定義を優先します。
  [共有の検査処理](../../Sources/NP2Core/rs/voodoo2/pixel_flow20.h)で、到達しない分岐内も含めてラベルと呼び出し先を調べ、再帰や上限超過を拒否します。
- [Windows 用試験](../../Guest/Windows2000/Voodoo2/d3d9/psflow.inc)は `A:\RSDX9.EXE /psflow` と `/psflowsw` です。
  同じシェーダーで繰り返し回数を 4 から 0 に変える処理、ローカル定義の優先順位、2 段の呼び出し先でのテクスチャ参照を試します。
  通常版の自動試験は `--rsdx9-psflow --frames 28200` を使います。

Mac と表示ドライバの一方だけ 0.8.47 を使った 2 通りでは、静的な分岐は通知されず、
`/ps2a` はどちらも 489 画面、8,159,232 画素が一致しました。

署名済み通常版は Metal と CPU 描画にハードウェア・ソフトウェアの両頂点処理を組み合わせ、
4 通りとも各 5 回のデバイス再設定と 513 画面を完了しました。Windows 側の 8,552,448 画素と
Mac で取得した最終画面の 786,432 画素が一致し、描画拒否、再実行、フレーム落ちは 0 件でした。
通常速度の消音試験で音声バッファ不足は、頂点処理をハードウェア、ソフトウェアの順に試して、
Metal が 12 件と 2 件、CPU が 7 件と 15 件でした。

### 0.8.49 の画素ごとの分岐

[Direct3D 9 のピクセルシェーダーの分岐規則](https://learn.microsoft.com/en-us/windows/win32/direct3dhlsl/dx9-graphics-reference-asm-ps-instructions-flow-control)に合わせて、
画素ごとに異なる条件で分岐、サブルーチンの呼び出し、繰り返しの中断ができます。
静的な条件分岐とは別に動的な分岐を 24 段まで通知します。

- [共有の検査処理](../../Sources/NP2Core/rs/voodoo2/pixel_flow20.h)は、分岐先から再び呼び出すサブルーチンも調べます。
  実行する画素がそろわない部分で、一時レジスタから隣接画素の差を求める命令を拒否します。
  勾配を明示する `texldd` は使えます。
- [Metal と CPU の実行処理](../../Sources/NP2Core/rs/voodoo2/pixel_math20.h)は、隣接する 2×2 画素のうちどれが
  分岐先を実行するかを記録します。中断した画素への書き込みを止め、分岐が合流したら再び差分を計算できます。
- [Windows 用試験](../../Guest/Windows2000/Voodoo2/d3d9/psdynamic.inc)は `A:\RSDX9.EXE /psdynamic` と `/psdynamicsw` です。
  左右の塗り分け、上下で異なる回数の繰り返し、右下だけに色を付ける呼び出しを調べます。
  最後に 64 列目と 65 列目（0 始まり）の間で値を変え、合流後の横方向の差分が幅 2 画素の白線になることを確かめます。
  通常版の自動試験は `--rsdx9-psdynamic --frames 28900` を使います。

Mac と表示ドライバの一方だけ 0.8.48 を使った 2 通りでは、動的な分岐は通知されず、
`/psflow` はどちらも 513 画面、8,552,448 画素が一致しました。

署名済み通常版は Metal と CPU 描画にハードウェア・ソフトウェアの両頂点処理を組み合わせ、
4 通りとも各 5 回のデバイス再設定と 537 画面を完了しました。Windows 側の 8,945,664 画素と
Mac で取得した最終画面の 786,432 画素が一致し、描画拒否、再実行、フレーム落ちは 0 件でした。
通常速度の消音試験で音声バッファ不足は、頂点処理をハードウェア、ソフトウェアの順に試して、
Metal が 4 件と 1 件、CPU が 48 件と 56 件でした。

### 0.8.51 の頂点入力の共有

同じデータを異なる形式で読む [Direct3D 9 の頂点宣言](https://learn.microsoft.com/en-us/windows/win32/direct3d9/mapping-fvf-codes-to-a-directx-9-declaration)を使えます。
DDI 9 で追加の頂点形式が使えるときに `D3DDEVCAPS2_VERTEXELEMENTSCANSHARESTREAMOFFSET` を返します。
すでに変換を終えた `POSITIONT` は、これまで通り 0 番のストリームに順番に置きます。

- [ドライバ](../../Tests/RS/RS2D/XPDM/declarations9.inc)は入力ごとの開始位置と長さを調べます。
  固定機能用に並べ直すときも、メモリの検査には並べ直す前の最後の読み出し位置を使います。
  `DrawPrimitiveUP` はその呼び出しのデータだけを参照します。
- [Windows 側の試験](../../Guest/Windows2000/Voodoo2/d3d9/shared.inc)は、同じ 4 バイトを
  `D3DCOLOR` と `UBYTE4N` の 2 通りで読み、赤と青の順番の違いを調べます。
  `FLOAT4` と `FLOAT2` の部分的な重なり、逆順の入力、2 本目のストリームでの共有も試します。

`A:\RSDX9 /shared` と `/sharedsw` は 6 モードで計 24 画面を追加します。
通常版の検査は `--rsdx9-shared` を使い、ソフトウェア頂点処理には `--rsdx9-sw` を加えます。

署名済み通常版は Metal と CPU 描画にハードウェア・ソフトウェアの両頂点処理を組み合わせ、
4 通りとも各 5 回のデバイス再設定と 561 画面を完了しました。Windows 側の 9,338,880 画素と
Mac で取得した最終画面の 786,432 画素が一致し、描画拒否、再実行、フレーム落ちは 0 件でした。
通常速度の消音試験で音声バッファ不足は、頂点処理をハードウェア、ソフトウェアの順に試して、
Metal が 1 件と 5 件、CPU が 42 件と 73 件でした。

### 0.8.52 のインスタンス描画

[インスタンス描画](https://learn.microsoft.com/en-us/windows/win32/direct3d9/efficiently-drawing-multiple-instances-of-geometry)では、
同じ形を一度用意し、位置や色だけを変えて複数回描けます。
Windows 2000 SP4 の DirectX 9.0c では、ハードウェア頂点処理で `vs_2_0` を選んだ場合にも
[ストリームごとの更新頻度](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/d3dhal/ns-d3dhal-_d3dhal_dp2setstreamsourcefreq)がドライバに届きました。
Microsoft がインデックス付きの方式の要件に挙げる `vs_3_0` は、この版では報告していません。

[DDI 9](../../Tests/RS/RS2D/XPDM/streams8.inc) は、使用するストリームの最後の要素まで
読み取れることを確かめてから、1 個ずつ描画します。プリミティブ数の上限は合計 65,535 個です。
ソフトウェア頂点処理で変換済みのデータが届く場合は、同じ組をもう一度展開しません。

[Windows 側の試験](../../Guest/Windows2000/Voodoo2/d3d9/instances.inc)では、
1 回の呼び出しで四角形を 4 個並べ、1・2・3・4 個ごとに色を変えます。
負の頂点基準位置、バッファ先頭の余白、ステートブロックによる更新頻度の適用も試します。
`A:\RSDX9 /inst` は 6 モードで 24 画面を追加します。
`/instsw` は後半の 2 条件でソフトウェアの `vs_3_0` とインデックスなしの描画を使います。
通常版の試験は `--rsdx9-inst` を使い、ソフトウェア頂点処理には `--rsdx9-sw` を加えます。

署名済み通常版は Metal と CPU 描画にハードウェア・ソフトウェアの両頂点処理を組み合わせ、
4 通りとも各 5 回のデバイス再設定と 585 画面を完了しました。Windows 側の 9,732,096 画素と
Mac で取得した最終画面の 786,432 画素が一致し、描画拒否、再実行、フレーム落ちは 0 件でした。
通常速度の消音試験で音声バッファ不足は、頂点処理をハードウェア、ソフトウェアの順に試して、
Metal が 20 件と 3 件、CPU が 47 件と 59 件でした。

### 0.8.53 の異方性フィルタ

0.8.53（DDI 9）と 0.7.31（DDI 8）では、[2D テクスチャを縮小する](#0820の異方性フィルタ)ときの
異方性を最大 16 倍に設定できます。アプリが指定した倍率を上限に、面の傾きに応じて読み取る点数を決めます。
初期値は 1 です。画質と負荷の変化はアプリが選ぶフィルタと視点によって異なります。

Mac 側が `ND2_ANISOTROPY` と `ND2_ANISOTROPY16` を両方通知したときに限り、
ドライバは `MaxAnisotropy` に 16 を返します。従来の 8 倍に対応する Mac 版と
新しいドライバ、または新しい Mac 版と従来のドライバの組み合わせでは 8 までです。
Windows 2000 で新旧両方向を DDI 8 と DDI 9 で試し、描画拒否がないことを確認しました。

[Direct3D 8](../../Guest/Windows2000/Voodoo2/d3d8/demo.c) は `A:\RSDX8 /aniso` で
4・8・16 倍を切り替えます。[Direct3D 9](../../Guest/Windows2000/Voodoo2/d3d9/aniso.inc) は
`A:\RSDX9 /aniso` で、一つの面を 8 列に分け、縦横の方向と読み取り範囲を変えて
ミップレベルと色を照合します。通常版の試験には `--rsdx8-aniso` と `--rsdx9-aniso` を使います。

署名済み通常版は Metal と CPU 描画にハードウェア・ソフトウェアの両頂点処理を組み合わせ、
4 通りとも各 5 回のデバイス再設定と 207 画面を完了しました。Windows 側の 3,440,640 画素と
Mac で取得した最終画面の 786,432 画素が一致し、描画拒否、再実行、フレーム落ちは 0 件でした。
通常速度の消音試験で音声バッファ不足は、頂点処理をハードウェア、ソフトウェアの順に試して、
Metal が 9 件と 7 件、CPU が 67 件と 9 件でした。

Direct3D 8 も署名済み通常版のハードウェア頂点処理で Metal と CPU の両方を試し、各 18 画面で
Windows 側の 442,368 画素と最終画面の 24,576 画素が一致しました。描画拒否、再実行、
フレーム落ちは 0 件で、消音時の音声バッファ不足は Metal が 5 件、CPU が 5 件でした。

### 0.8.54 のテクスチャ寸法と繰り返し

0.8.54（DDI 9）と 0.7.32（DDI 8）は、新しい Mac 版が `ND2_TEXTURE_4K` と
縮小画像の読み取りに対応する場合、2D テクスチャの幅、高さ、縦横比に最大 4096、
座標の繰り返しに最大 8192 を返します。古い Mac 版と組み合わせたときは従来の上限を使います。

[画像の記述](../../Sources/NP2Core/rs/voodoo2/stream.h)は 88 バイトに保ち、
4096 から 1 までの 13 段を格納できます。実際の割り当てには空き VRAM と行間隔の制約もあります。
例えば 4096 × 4096 の 32 ビット画像は先頭の 1 枚で 64 MiB に達するため、表示領域も使う
RS-GPU の 64 MiB には収まりません。Mac 側の試験では 4096 × 4096 の圧縮画像も検査します。

大きな繰り返し座標で、三角形の全頂点で等しい U または V が補間時の丸めで隣のテクセルへずれる問題も
修正しました。片方だけ一定のときは、もう片方の補間を残します。
[Metal と CPU の試験](../../Tests/RS/RS2D/XPDM/test-metal-lod8.inc)では、正負の座標と
遠近補正の有無を変え、各テクスチャ段で最後のテクセルを選べるか確かめます。

`A:\RSDX9 /wide` と `/widesw` は 4096 × 4、4 × 4096、4095 × 7 の画像と
その縮小画像を使います。`A:\RSDX8 /edge` は長辺の向きを変え、段 0・11・12 を調べます。
通常版の試験ではそれぞれ `--rsdx9-wide`、`--rsdx8-edge` を指定します。

署名済み通常版は Metal と CPU 描画にハードウェア・ソフトウェアの両頂点処理を組み合わせ、
4 通りとも各 5 回のデバイス再設定と 609 画面を完了しました。Windows 側の 10,125,312 画素と
Mac で取得した最終画面の 786,432 画素が一致し、描画拒否、再実行、フレーム落ちは 0 件でした。
通常速度の消音試験で音声バッファ不足は、頂点処理をハードウェア、ソフトウェアの順に試して、
Metal が 6 件と 13 件、CPU が 52 件と 48 件でした。

Direct3D 8 も署名済み通常版のハードウェア頂点処理で Metal と CPU の両方を試し、各 18 画面で
Windows 側の 442,368 画素と最終画面の 24,576 画素が一致しました。描画拒否、再実行、
フレーム落ちは 0 件で、消音時の音声バッファ不足は Metal が 5 件、CPU が 23 件でした。

### 0.8.55 の投影テクスチャ

0.8.55（DDI 9）と 0.7.33（DDI 8）は、Mac 側で `ND2_PROJECTED` が有効なときに
`D3DPTEXTURECAPS_PROJECTED` を返します。固定機能とピクセルシェーダー 1.1 から 1.3 で
`D3DTTFF_PROJECTED` を指定すると、各段で補間後の座標を最後の成分で割ります。
2 成分なら Y、3 成分なら Z、4 成分なら W で割り、縮小画像を選ぶときも投影後の変化量を使います。
1.4 以降のシェーダーには命令で指定した投影を使うため、この設定で二重には割りません。

[各段の試験](../../Tests/RS/RS2D/XPDM/test-metal-lod8.inc)では、画素の組の左右を
取り違えて、遠近補正のない面でも、奇数列だけ隣の縮小画像を選ぶ場合がありました。
組の左上を基準に変化量を計算するよう直し、6 段をそれぞれ Metal と CPU で照合した
合計 147,456 画素で期待値と一致しました。

[Direct3D 9](../../Guest/Windows2000/Voodoo2/d3d9/projection.inc) を
`A:\RSDX9 /project` と `/projectsw` で実行すると、段 0 と 1、縮小画像、
変換済み頂点と `ps_1_3` を確かめられます。Direct3D 8 では `A:\RSDX8 /project` と
`/swproject` を使います。通常版の試験は `--rsdx9-project` と `--rsdx8-project` です。

署名済み通常版は Metal と CPU 描画にハードウェア・ソフトウェアの両頂点処理を組み合わせ、
4 通りとも各 5 回のデバイス再設定と 633 画面を完了しました。Windows 側の 10,518,528 画素と
Mac で取得した最終画面の 786,432 画素が一致し、描画拒否、再実行、フレーム落ちは 0 件でした。
通常速度の消音試験で音声バッファ不足は、頂点処理をハードウェア、ソフトウェアの順に試して、
Metal が 6 件と 6 件、CPU が 37 件と 49 件でした。

Direct3D 8 も署名済み通常版の同じ 4 通りで試し、各 18 画面で
Windows 側の 442,368 画素と最終画面の 24,576 画素が一致しました。描画拒否、再実行、
フレーム落ちは 0 件で、消音時の音声バッファ不足は Metal が 8 件と 5 件、CPU が 4 件と 8 件でした。

### 0.8.56 のシェーダーモデル 3

Mac 側と DDI 9 の両方が `ND2_SM30` と前提機能を備えた場合に、
[シェーダーモデル 3](https://learn.microsoft.com/en-us/windows/win32/direct3dhlsl/shader-model-3)
の頂点・ピクセル両方のバージョンを 3.0 として通知します。ドライバか Mac 側の一方だけを
0.8.55 にした構成でも `/project` と `/projectsw` を試しました。旧機能の範囲で動作し、
各 633 画面、10,518,528 画素の結果が一致しました。DDI 8 のシェーダーの上限は従来どおりです。

[頂点処理](../../Guest/Windows2000/Voodoo2/d3d9/vs30.inc)の出力と
[ピクセル処理](../../Guest/Windows2000/Voodoo2/d3d9/ps30.inc)の入力は、用途と番号を
各成分について照合します。Windows がソフトウェア頂点処理で出力した浮動小数点の色も保持します。
ハードウェア頂点処理の指定時は Mac の CPU が頂点プログラムを実行します。
三角形の向き、画素位置、頂点側の 4 つのテクスチャサンプラ、ピクセル側の 10 入力と
定数 c223、ループ変数による入力の参照、縮小段階を明示した読み出しを検証しています。
[4 枚の描画先](../../Guest/Windows2000/Voodoo2/d3d9/mrt.inc)では、命令ごとに
書き込んだ成分をまとめ、分岐で書き込みを飛ばした描画先は元の画像を残します。

- `A:\RSDX9 /vs30` と `/vs30sw` で頂点からのテクスチャ読み出しを試せます。
- `/ps30` と `/ps30sw` はさらに遠近補正、点の切り抜きと座標、ピクセル処理、複数の描画先を調べます。
- `/hlsl` と `/hlslsw` では Windows のシステムディレクトリの `d3dx9_42.dll` を読み、
  [試験用の HLSL](../../Guest/Windows2000/Voodoo2/d3d9/hlsl.inc) を
  [D3DXCompileShader](https://learn.microsoft.com/en-us/windows/win32/direct3d9/d3dxcompileshader)
  でコンパイルします。行列変換、照明、テクスチャ座標の勾配、表裏と位置、繰り返しを試します。
  実際に生成された `cmp` の第 1 入力に `vFace` が現れる場合や、`texldd` の結果が
  直接 `oC0` に入る場合も扱います。
- 通常版の試験は `--rsdx9-vs30`、`--rsdx9-ps30`、`--rsdx9-hlsl` です。
  ソフトウェア頂点処理には `--rsdx9-sw` を加えます。

この試験は DirectX 9.0c の互換性を網羅するものではありません。例えば 0.8.56 の
マルチサンプル時は各サンプル位置で個別に補間しており、輪郭で `centroid` が指定された入力と
通常の入力との差は再現していません。

署名済み通常版は Metal と CPU 描画にハードウェア・ソフトウェアの両頂点処理を組み合わせ、
4 通りとも各 5 回のデバイス再設定と 789 画面を完了しました。Windows 側の 13,074,432 画素と
Mac で取得した最終画面の 786,432 画素が一致し、描画拒否、再実行、フレーム落ちは 0 件でした。
通常速度の消音試験で音声バッファ不足は、頂点処理をハードウェア、ソフトウェアの順に試して、
Metal が 8 件と 6 件、CPU が 49 件と 57 件でした。

### 0.8.57 のマルチサンプル時の補間位置

画素の中心が三角形の外側にあるときも、サンプルの一部だけが三角形に含まれる場合があります。
シェーダーモデル 2 と 3 では、通常の入力には画素中心の値を使います。
[`_centroid` を指定した入力と色の入力](https://learn.microsoft.com/en-us/windows/win32/direct3dhlsl/dx9-graphics-reference-asm-ps-instructions-modifiers-ps-2-0#centroid)
には、三角形の内側の値を使います。シェーダーモデル 3 では同じレジスタに入った成分を個別に扱います。

[CPU と Metal で共有する計算](../../Sources/NP2Core/rs/voodoo2/centroid8.h)では、
全サンプルを有効にして中心が内側なら、`centroid` も画素中心を使います。
それ以外は有効かつ三角形が覆う最初の位置を選びます。画素中心で透視変換の分母が正にならない場合は、
通常の入力も内側の値を使います。サンプルごとの深度、ステンシル、カバレッジは保持します。
個々の GPU の位置の選び方や輪郭での偏微分の数値まで一致する保証はありません。

[Windows 用の試験](../../Guest/Windows2000/Voodoo2/d3d9/centroid.inc)は
`A:\RSDX9 /centroid` と `/centroidsw`、通常版での指定は `--rsdx9-centroid` です。
赤を通常のテクスチャ座標、緑を `_centroid` 付きの座標、青を色の入力から作ります。
2 倍と 4 倍で全点有効、最後の 1 点だけ有効の両方を試します。
0.8.56 の組み合わせでは座標 (32,16) の期待値 `000c0c` に対して `0c0c0c` になりました。
Mac 版を更新すると 0.8.56 の表示ドライバでも合格しました。

署名済み通常版で、Metal と CPU のそれぞれでハードウェアとソフトウェアの頂点処理を試しました。
全 4 通りで、全画面 28 枚の 458,752 画素、画面外の描画先 14 枚の 229,376 画素、
Mac で取得した最終画面の 786,432 画素が期待値に一致しました。描画拒否、再実行、フレーム落ちは
0 件です。消音時の音声バッファ不足は、頂点処理をハードウェア、ソフトウェアの順に試して、
Metal が 24 件と 20 件、CPU が 15 件と 13 件でした。

### 0.8.58 の浮動小数点テクスチャ

ピクセルシェーダーと頂点シェーダーに、負の数や 1 より大きな数をそのまま渡せます。
例えば、照明の強さを 1.5 として記録しておき、シェーダーで表示用の範囲に変換できます。
[Windows 側の試験](../../Guest/Windows2000/Voodoo2/d3d9/fptex.inc)では −0.5 と 1.5 を
含む画像を用意し、読み出した値を 0.25 倍して 0.375 を足してから表示します。

| 形式 | 読み出す値 | 1 画素のバイト数 |
| --- | --- | ---: |
| `R16F`、`R32F` | R、1、1、1 | 2、4 |
| `G16R16F`、`G32R32F` | R、G、1、1 | 4、8 |
| `A16B16G16R16F`、`A32B32G32R32F` | R、G、B、A | 8、16 |

[Microsoft の texld の表](https://learn.microsoft.com/en-us/windows/win32/direct3dhlsl/texld---ps-2-0)
に従い、符号付きの `V8U8` と `V16U16` でも青を 1 に修正しました。
修正前は最初の RGB565 の (256, 176) で、期待する `24f3` が `24ec` になりました。

新しい形式は Mac 側の対応を確認してから[ドライバが通知](../../Tests/RS/RS2D/XPDM/caps8.inc)します。
2D、立方体、立体のテクスチャを試せます。浮動小数点の描画先は 0.8.59 で追加しました。
Windows 2000 は転送元の形式を省略することがあります。幅 4,096 の場合、
1 行が 32,768 バイトや 65,536 バイトになるので、
[転送先の形式が分かる時点](../../Tests/RS/RS2D/XPDM/blits9.inc)まで元の行長を残します。
転送前に全段階のアドレスと行長を検査します。
Mac との通信には[従来と同じ 88 バイトの記述子](../../Sources/NP2Core/rs/voodoo2/stream.h)を使います。

Windows 内では `A:\RSDX9 /fptex` または `/fptexsw` で試します。通常版の試験では
`--rsdx9-fptex` と必要に応じて `--rsdx9-sw` を指定します。
6 画面モードで点と線形のフィルタ、動的更新、各形式の立方体と立体の読み出し、
幅 4,096 の行末と 13 段階のうち 2×1 の画像、頂点シェーダーの読み出しを確認します。
ソフトウェア頂点処理では Direct3D ランタイムがシステムメモリから読みます。

0.8.57 用の Mac 版と 0.8.58 のドライバでは、新形式のフィルタの照会で
`D3DERR_NOTAVAILABLE` が返り、描画前に停止しました。同じ Windows セッションで
続けて試した `/aatex` は 28 画面が一致しました。旧 Mac 版と新ドライバ、新 Mac 版と旧ドライバの
両方で、`/hlsl` と `/hlslsw` はそれぞれ 789 画面、13,074,432 画素が一致しました。

署名済みの通常版で Metal と CPU の各描画にハードウェアとソフトウェアの頂点処理を組み合わせ、
各回 5 回のリセットを挟んで 78 画面を照合しました。4 通りともゲストの 1,277,952 画素と
表示側の 786,432 画素が一致しました。各回 720 回の描画、1,440 三角形で再実行と拒否は 0 件です。
消音試験の音声バッファ不足は Metal で 10 回と 8 回、CPU で各 9 回、破棄は全て 0 でした。

### 0.8.59 の浮動小数点の描画先

FP16 と FP32 の各 3 形式を画面外の描画先に指定できます。色の各成分はそのまま保存します。
例えば、シェーダーから出力した −0.5 や 1.5 を、次の描画で読み戻せます。
`_sat` を指定した命令と整数形式の出力では、従来どおり 0〜1 に収めます。

- [Windows 側のドライバ](../../Tests/RS/RS2D/XPDM/targets8.inc)は描画先ごとに形式を渡します。
  画面の色数を変更せずに切り替えられます。複数の面に出力する場合は、大きさと 1 画素の
  バイト数をそろえます。0.8.60 では異なるバイト数も選べます。マルチサンプルの描画先や画面モードには使えません。
- [Mac 側](../../Sources/NP2Core/rs/voodoo2/mrt9.h)で各面の範囲、重なり、深度バッファ、
  アルファの有無を検査します。画面表示用の RGB565 や XRGB を経由すると範囲外の値を失うため、
  浮動小数点の色はビデオメモリの各面に残し、切り替え時は深度とステンシルだけを移します。
- [Metal](../../Sources/NP2Core/rs/voodoo2/queue8.h)は使用中の面の描画範囲だけを
  一時バッファに集めます。R16F は隣の画素と同じワードを変更しないよう 1 画素 4 バイトを
  割り当てます。成功したときだけ書き戻し、失敗時は元の面から CPU で描き直します。
- [ホスト試験](../../Tests/RS/RS2D/XPDM/test-metal-fprt.inc)は D16 と D24S8 で、
  固定機能、ピクセルシェーダー 1 と 2、空きスロットのある出力、同時に 4 枚への出力、
  成分別の書き込み制限、加算合成と失敗からの復旧を検査します。
  同じ浮動小数点形式の面の塗りつぶし、コピー、点と線形の拡縮は
  [転送試験](../../Tests/RS/nd2.c)に含めています。

Windows 内で `A:\RSDX9 /fprt` または `/fprtsw` を実行します。
通常版では `--rsdx9-fprt` と必要に応じて `--rsdx9-sw` を使います。
[検査用プログラム](../../Guest/Windows2000/Voodoo2/d3d9/fprt.inc)は D16 を使い、
各画面モードで 6 枚の 64×64 テクスチャに描画します。上半分にクリアした値を残し、
下半分の左右に異なる値を書きます。`GetRenderTargetData` で全画素のビット列を照合し、
同じテクスチャで点と線形の読み出しも試します。

0.8.58 と 0.8.59 の Mac 版とドライバを入れ替えた 2 通りとも、`/fprt` は
形式の照会で `D3DERR_NOTAVAILABLE` を返し、描画開始前に終了しました。
続く `/fptex` は 78 画面、1,277,952 画素、`/hlsl` は 789 画面、13,074,432 画素が一致しました。

署名済みの通常版で Metal と CPU の描画、ハードウェアとソフトウェアの頂点処理を組み合わせて
試しました。4 通りとも 5 回のリセットを挟み、表示用の 78 画面と画面外の 36 枚、
合計 1,425,408 画素と Mac の最終表示 786,432 画素が一致しました。
各回 792 回の描画、1,584 三角形で、拒否と再実行は 0 件でした。消音試験の音声バッファ不足は
Metal で 15 回と 26 回、CPU で 6 回と 12 回、破棄は全て 0 でした。

### 0.8.60 の異なるビット数への同時出力

例えば 1 回の描画で、影の強さを 16 ビット、速度を 32 ビット、色を 64 ビット、
別の計算に使う 4 成分を 128 ビットで残せます。各面は幅と高さをそろえ、
共通の深度とステンシルを使います。[Direct3D 9 の複数の描画先](https://learn.microsoft.com/en-us/windows/win32/direct3d9/multiple-render-targets)
の制約に沿い、マルチサンプルと同時には使えません。整数の描画先には従来の
RGB565 または 32 ビットの画面と同じビット数を使います。

[ドライバ](../../Tests/RS/RS2D/XPDM/ddraw.inc)は浮動小数点の出力が有効で、
Mac 版が `ND2_MIXED_TARGETS` を返したときだけ `D3DPMISCCAPS_MRTINDEPENDENTBITDEPTHS`
を報告します。コマンドの大きさは 0.8.59 と同じです。
[Mac 版](../../Sources/NP2Core/rs/voodoo2/mrt9.h)は 1 行のバイト数と領域を
面ごとに検査します。古い組み合わせでは従来どおり各面のビット数をそろえます。

[試験プログラム](../../Guest/Windows2000/Voodoo2/d3d9/fprt.inc)の `/fpmrt` と
`/fpmrtsw` は、最初に R16F、G16R16F、A16B16G16R16F、A32B32G32R32F の 4 面へ出力し、
次に G32R32F と R32F の 2 面へ出力します。少しずつ手前へ重ねながら、
書き込みを止めた面にも異なる値を送り、元の値が残ることを読み戻して確認します。
通常版は `--rsdx9-fpmrt` と必要に応じて `--rsdx9-sw` を使います。
6 画面モードで表示 78 回、画面外の描画終了 12 回を数えるため、6 面を個別に描く
`/fprt` の結果を渡すと検査に失敗します。

Windows 2000 SP4 で Mac 版とドライバのどちらか一方だけを 0.8.59 相当に戻すと、
`/fpmrt` は描画前の機能照会で `D3DERR_NOTAVAILABLE` を返しました。
そのまま続けて、`/fprt` は 78 画面、1,425,408 画素、`/mrt` は 237 画面、
4,030,464 画素が両方の組み合わせで一致しました。

0.8.60 と署名済み通常版で、Metal と CPU、ハードウェアとソフトウェアの頂点処理を
組み合わせた 4 通りが合格しました。各回 5 回のリセット、792 回の描画、1,584 三角形で、
ゲスト内の 1,425,408 画素と Mac の最終表示の 786,432 画素が一致し、拒否と再実行は 0 件でした。
消音試験の音声バッファ不足は頂点処理の順に Metal で 19、20 回、CPU で 7、24 回、
音声の破棄は全て 0 でした。

### 0.8.62 の線分と折れ線

DDI 9 版 0.8.62 と DDI 8 版 0.7.35 は、対応する Mac 版で `D3DPT_LINELIST` と
`D3DPT_LINESTRIP` を扱います。古い Mac 版から `ND2_LINES` が返らないときは、線の機能を通知しません。
[頂点バッファとインデックスの処理](../../Tests/RS/RS2D/XPDM/streams8.inc)に加え、
[従来の DP2 形式](../../Tests/RS/RS2D/XPDM/commands8.inc)も受け取れます。

[線の展開](../../Sources/NP2Core/rs/voodoo2/lines8.h)は座標変換とクリッピングの後に行います。
[Direct3D 9 の画素中心](https://learn.microsoft.com/en-us/windows/win32/direct3d9/rasterization-rules)
は整数座標です。単一サンプルでの境界の扱いには
[後の世代で明文化された菱形の判定](https://learn.microsoft.com/en-us/windows/win32/direct3d11/d3d10-graphics-programming-guide-rasterizer-stage-rules)
を参考にしました。[D3DRS_LASTPIXEL](https://learn.microsoft.com/en-us/windows/win32/direct3d9/outline-and-fill-state)
で終点を省いても、色や奥行き、テクスチャの補間には元の端点を使います。
Metal では境界に触れた画素の候補を広めに取り、実際に書き込むかを元の座標で判定します。
マルチサンプルでは線に垂直な方向に幅 1 画素の長方形を作り、各サンプルの位置で判定します。
単一サンプル用のアンチエイリアス線は DDI 9 版 0.8.64 で追加しました。三角形のワイヤーフレーム表示は次節で扱います。

| Windows 2000 での実行 | 通常版の試験オプション | ソフトウェア頂点処理 |
| --- | --- | --- |
| `A:\RSDX8 /lines` | `--rsdx8-fd 13900 --rsdx8-lines` | `/swlines` または `--rsdx8-sw` |
| `A:\RSDX9 /lines` | `--rsdx9-fd 13900 --rsdx9-lines` | `/linessw` または `--rsdx9-sw` |

ソフトウェア頂点処理を選ぶ場合、Windows では `/lines` を右端の引数に置き換えます。
通常版の [試験スクリプト](../../Scripts/test-rs-app-win2000) では対応する `--rsdx8-sw` または
`--rsdx9-sw` を追加します。表の 13900 は起動後に試験用 FD を挿入するフレーム番号の例です。

[共通の検査プログラム](../../Guest/Windows2000/Voodoo2/lines.h)は、
終点の初期状態、逆向きの線、インデックス付き折れ線、前後に重なる線を描きます。
640×480、800×600、1024×768 の各 16・32 ビットで 128×64 画素ずつ、
毎回合計 49,152 画素を読み戻します。通常の Direct3D 8 の 18 画面、Direct3D 9 の
24 画面も続けて照合します。

署名した通常版で Windows 2000 SP4 の複製を毎回起動し、DDI 8 版 0.7.35 で Direct3D 8、
DDI 9 版 0.8.62 で Direct3D 9 を試しました。各 API とも、ハードウェア頂点処理と Metal、
ソフトウェア頂点処理と CPU の組み合わせで、線の 49,152 画素が一致しました。
後続の試験も Direct3D 8 は 442,368 画素、Direct3D 9 は 393,216 画素が一致し、
4 回とも描画の拒否・再実行はありませんでした。

[CPU の試験](../../Tests/RS/RS2D/XPDM/test-lines8.inc)では整数座標 338 通りと、
1/4 画素刻み 11,552 通りを、独立した整数演算による判定と照合します。
[Metal の試験](../../Tests/RS/RS2D/XPDM/test-metal-lines8.inc)では
2 倍・4 倍を含む 5,070 本で色と奥行きを CPU と比較し、投入後にゲスト側のメモリを書き換えて
失敗からの再実行も検査します。65,535 本の折れ線は展開時の容量と終点の指定を確認します。

### 0.8.63 のワイヤーフレームと点表示

DDI 9 版 0.8.63 と DDI 8 版 0.7.36 は、Mac 版から `ND2_POLYGON_FILL` と
`ND2_LINES` が返る場合に三角形リスト、ストリップ、ファンの
[点・線・塗りつぶし](https://learn.microsoft.com/en-us/windows/win32/direct3d9/d3dfillmode)
を切り替えられます。旧版の Mac で点や線による三角形の表示を要求した場合はその要求を拒否します。

[クリッピング](../../Sources/NP2Core/rs/voodoo2/lighting8.h)で元の辺を記録し、
[面の向きと領域を判定](../../Sources/NP2Core/rs/voodoo2/polygon8.h)した後に、残った辺または元の頂点を展開します。
切り口と、クリッピング後に分割した三角形の対角線は描きません。
[添字付きリストの三辺](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/d3dhal/ns-d3dhal-_d3dhal_dp2indexedtrianglelist)
と[即値ファンの外周](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/d3dhal/ns-d3dhal-_d3dhal_dp2trianglefan_imm)
は DP2 の指定に従います。32 ビットの外周マスクを持つ即値ファンでは最大 30 枚です。
通常のストリップは各三角形の共有辺も描きます。

線で囲んだ三角形の[奥行き補正](https://learn.microsoft.com/en-us/windows/win32/direct3d9/depth-bias)
はクリッピング後の面の傾きから求めます。両面ステンシルと Shader Model 3 の `VFACE` には
展開前の面の向きを使います。切り口の扱いと面積 0 の面を裏とする規則は
[後の Direct3D の公開仕様の 15.11〜15.13 節](https://microsoft.github.io/DirectX-Specs/d3d/archive/D3D11_3_FunctionalSpec.htm)
を参考にしています。個々の DirectX 9 世代のカードとの全画素比較は行っていません。

| Windows 2000 での実行 | ソフトウェア頂点処理での実行 | 通常版の試験オプション |
| --- | --- | --- |
| `A:\RSDX8 /polygon` | `A:\RSDX8 /swpolygon` | `--rsdx8-fd 13900 --rsdx8-polygon` |
| `A:\RSDX9 /polygon` | `A:\RSDX9 /polygonsw` | `--rsdx9-fd 13900 --rsdx9-polygon` |

ソフトウェア頂点処理は試験スクリプトで `--rsdx8-sw` または `--rsdx9-sw` を追加して選べます。
[共通の試験](../../Guest/Windows2000/Voodoo2/polygon.h)では、裏向きの面、添字付きの線、
幅 3 の点、通常の塗りつぶしに戻した後の矩形を 6 モードで計 49,152 画素照合します。
Direct3D 9 の試験は DDI 9 と Shader Model 3 が必要です。
表を白、裏を赤にする[シェーダー](../../Guest/Windows2000/Voodoo2/d3d9/ps30.inc)で
線と点を照合します。開発中は裏向きの線を白で描く誤りがあり、640×480 の RGB565 では
座標 (120, 28) が `F800` になるところで `FFFF` が返りました。
修正後は Windows 2000 SP4 のハードウェア・ソフトウェア両方の頂点処理で CPU と Metal の検査を通過しました。
同じ DDI 9 の `/ps30` と `/ps30sw` も各 759 画面、12,582,912 画素が一致しました。

[CPU の検査](../../Tests/RS/RS2D/XPDM/test-polygon8.inc)は外周マスク 16 通りを
フラットとグーローで試し、クリッピング後の色、傾き、末尾の不正な添字で部分的に描かないことも確認します。
[Metal の検査](../../Tests/RS/RS2D/XPDM/test-metal-polygon8.inc)は 1、2、4 サンプルで
計 1,152 枚の三角形を描画し、色と D24S8 を CPU と比較します。Metal の失敗による再実行も含みます。

### 0.8.64 の線のアンチエイリアス

DDI 9 版 0.8.64 は `ND2_LINES` と `ND2_SMOOTH_LINES` がそろったときだけ
`D3DLINECAPS_ANTIALIAS` を返します。既定では無効です。単一サンプルの描画先で
[アルファブレンドと線のアンチエイリアス](https://learn.microsoft.com/en-us/windows/win32/direct3d9/line-drawing-support-in-d3dx)
を両方有効にすると、線分、折れ線と三角形のワイヤーフレームに適用します。
[D3DRS_ANTIALIASEDLINEENABLE](https://learn.microsoft.com/en-us/windows/win32/direct3d9/d3drenderstatetype)
の指定は線の描画に限って適用します。2 倍と 4 倍の MSAA では従来どおり各サンプルで判定します。
DDI 8 版と旧版の Mac ではこの機能を報告しません。

[幅 1 画素の長方形を使う後の Direct3D の規則](https://learn.microsoft.com/en-us/windows/win32/direct3d11/d3d10-graphics-programming-guide-rasterizer-stage-rules)
を参考にしました。[CPU と Metal の共通処理](../../Sources/NP2Core/rs/voodoo2/smooth_line8.h)で
画素が線に覆われる割合を求め、1/256 刻みに丸めてシェーダー出力のアルファに掛けます。
覆われない画素は奥行きとステンシルも更新しません。線の側面にかかる画素は投影した距離から、
斜めの線の端にかかる画素は線と画素の共通部分の面積から計算します。長い斜線では二つの積の
差を取るときの丸め誤差も補正します。実機ごとのフィルターの違いは未検証です。

| Windows 2000 での実行 | 通常版の試験オプション |
| --- | --- |
| `A:\RSDX9 /lineaa` | `--rsdx9-fd 13900 --rsdx9-lineaa` |
| `A:\RSDX9 /lineaasw` | `--rsdx9-fd 13900 --rsdx9-lineaa --rsdx9-sw` |

[Windows 2000 の試験](../../Guest/Windows2000/Voodoo2/d3d9/lineaa.inc)では、
水平・垂直線の端と中間、背後にある赤い線、頂点のアルファが 0 でも半透明の青を出す
`ps_1_1`、設定を解除した後の黄色の線を 16 ビットと 32 ビットの計 6 モード、49,152 画素で照合します。
[CPU の検査](../../Tests/RS/RS2D/XPDM/test-lines8.inc)では 45 度の線の色を検算します。
また、短い線から 2,000 画素を超える線までの両端と中点を含む 117,912 件で、倍精度で
画素を切り抜いた面積と比較します。判定の許容差は丸めの半幅 1/512 に 0.000001 を加えた値です。
[Metal の検査](../../Tests/RS/RS2D/XPDM/test-metal-lines8.inc)では通常の線とアンチエイリアスを指定した線を
各 5,070 本、三角形の試験では計 1,728 枚を比較します。Metal の描画、計算、失敗後の再実行で
色、奥行き、ステンシルが CPU と一致することを確認しました。

#### テクスチャを貼ったアンチエイリアス線

Mac 版 `384d3761` では、アルファテストを有効にすると、線の両端を 1 画素ずつ延ばした
補助図形からテクスチャ座標の丸め誤差を補正していました。テクスチャの縮小率もこの余白の
影響を受けました。修正後は元の線分に投影した位置を使い、同じ線分から画面上の 1 画素に
相当する座標変化を計算します。テクスチャの解像度選択とシェーダーの偏微分で使います。

`/lineaa` と `/lineaasw` の試験に追加した 2 本の線では、8 画素の線で 8 色の縞、
4 画素の線で 1 段縮小した赤い画像を照合します。Windows 2000 SP4 の 640×480、
RGB565 の座標 (25, 50) は修正前に `528A`、修正後に期待値の `630C` になりました。
全 6 モードで CPU と Metal の両方に合格しました。ゲストの表示ドライバを入れ替える必要はありません。
[Metal の比較](../../Tests/RS/RS2D/XPDM/test-metal-lines8.inc)では、長さ、傾き、
透視補正の有無を変えた 64 本について、描画結果と奥行きを CPU と照合します。

### ステンシルを使わない 24 ビット深度

DDI 9 版 0.8.66 は、Mac 側が D24S8 に対応するとき、Direct3D 8 と 9 に
[`D3DFMT_D24X8`](https://learn.microsoft.com/en-us/windows/win32/direct3d9/d3dformat) も報告します。
これまでのテクスチャと深度の列挙順を保ち、形式番号 77 を最後に加えます。
Windows 2000 SP4 と DirectX 9.0c で、0.8.65 は形式と色の組み合わせの照会に
`D3DERR_NOTAVAILABLE` を返しました。0.8.66 では RGB565 と XRGB8888 の両方で
[深度の組み合わせ](https://learn.microsoft.com/en-us/windows/win32/api/d3d9/nf-d3d9-idirect3d9-checkdepthstencilmatch)
を確認し、自動深度面を取得できます。

Windows が渡す 32 ビットの上位 24 ビットが深度です。下位 8 ビットは未使用で、
[ステンシルの消去](https://learn.microsoft.com/en-us/windows/win32/api/d3d9/nf-d3d9-idirect3ddevice9-clear)
は `D3DERR_INVALIDCALL` になります。ドライバは D24X8 と D24S8 を描画先ごとに区別します。
Mac 側では同じ 32 ビットの領域を使い、D24X8 の深度を消す範囲だけ下位 8 ビットも初期化します。
これで 2 倍と 4 倍のマルチサンプルでも、最初の全面消去だけで各サンプルの初期値が決まります。

| 試験 | Direct3D 8 | Direct3D 9 |
| --- | --- | --- |
| 3 段階の深度と部分消去 | `RSDX8 /d24x8` または `/swd24x8` | `RSDX9 /d24x8` または `/d24x8sw` |
| 2 倍と 4 倍の深度とマスク | `RSDX8 /aax8` または `/swaax8` | `RSDX9 /aax8` または `/aax8sw` |

[精度の試験](../../Guest/Windows2000/Voodoo2/depth24.h)は、D16 では同じ値になる
連続した 3 段階の深度で面を重ね、等値比較と中央だけの深度消去を行います。
640×480、800×600、1024×768 の 16 ビット色と 32 ビット色で 64×64 画素ずつ、
計 24,576 画素を Windows から読み戻します。
[マルチサンプルの試験](../../Guest/Windows2000/Voodoo2/samples.h)は描画を一度終了して
再開した後も各サンプルの深度が保たれることを確かめます。ハードウェアとソフトウェアの
頂点処理それぞれで、Direct3D 8 の 24 画面 393,216 画素と、Direct3D 9 の
`NONMASKABLE` を含む 28 画面 458,752 画素が期待値と一致しました。

通常版の検査では `--rsdx8-fd 14000` に `--rsdx8-d24x8` または `--rsdx8-aax8` を、
`--rsdx9-fd 14000` に `--rsdx9-d24x8` または `--rsdx9-aax8` を指定します。
ソフトウェア頂点処理には対応する `--rsdx8-sw` または `--rsdx9-sw` を加えます。

### 頂点ごとに行列を選ぶ変形

RS-GPU 0.7.39（DDI 8）と 0.8.68（DDI 9）で、
[インデックス付き頂点ブレンド](https://learn.microsoft.com/en-us/windows/win32/direct3d9/using-indexed-vertex-blending)
を利用できます。対応する Mac 版で `MaxVertexBlendMatrixIndex` は 255 です。
[Direct3D の仕様](https://learn.microsoft.com/en-us/windows/win32/api/d3d9caps/ns-d3d9caps-d3dcaps9)では
行列番号は 0～255 で、照明用の法線もある場合、アプリから利用できる個数は半分です。
古い Mac 版では従来どおり 0 として報告します。ドライバが利用できない機能を
選ばないように、起動時に対応の有無を確認しています。

メッシュの頂点を指定する番号と、頂点に対して使う行列の番号は別々です。
`D3DRS_INDEXEDVERTEXBLENDENABLE` をオンにして、`D3DRS_VERTEXBLEND` を
[`D3DVBF_0WEIGHTS`～`D3DVBF_3WEIGHTS`](https://learn.microsoft.com/en-us/windows/win32/direct3d9/d3dvertexblendflags)
に設定します。各頂点に 0～3 個の重みと 4 バイトの行列番号を渡すと、
1～4 個の行列を選べます。最後の重みは 1 から明示した重みの和を引いた値です。
`D3DVBF_0WEIGHTS` でも最初の番号が有効です。`D3DVBF_DISABLE` に戻すと
番号を使わず、ワールド行列 0 だけを適用します。

Windows 2000 SP4 と DirectX 9.0c では、Direct3D 8 に
`XYZB1 | LASTBETA_UBYTE4 | DIFFUSE`（`0x1046`）を渡すと、
ドライバの `SETVERTEXSHADER` に届いた値は `0x46` でした。後続の描画では
インデックスが有効で重みが 0 個でも、頂点形式の上では重みが 1 個に見えます。
このため DDI 8 の直接指定でインデックスが有効な場合に限り、重みの直後に
ちょうど 4 バイトあるときにそこを行列番号として解釈します。
後でブレンドを解除しても元の登録内容は変わりません。

[Mac の描画処理](../../Sources/NP2Core/rs/voodoo2/lighting8.h)は、
番号付きの描画ごとに追加の 255 行列を読み取り、ワールド・ビュー変換と
必要な逆転置行列を作ります。並列に頂点を処理する間はこの内容を変えません。
選択していない行列が未初期化でも、それだけでほかの頂点が消えないようにします。
通常の `XYZ` と番号を使わない描画にこの追加領域は不要です。
[Mac の検査](../../Tests/RS/RS2D/XPDM/test-skin8.inc)は位置と法線、
ユーザー指定の平面による切り抜きを新たに 2,048 通り比較します。
5 ページにまたがる読み出し、末尾のページが読めない場合と
描画要求後に行列が書き替わる場合も検査します。

Direct3D 9 の `GetVertexDeclaration` で調べると、`XYZB2 | LASTBETA_D3DCOLOR` に限り、
[通常の対応表](https://learn.microsoft.com/en-us/windows/win32/direct3d9/mapping-fvf-codes-to-a-directx-9-declaration)
とは異なり、バイト位置 12 の重みが `D3DCOLOR`、位置 16 の番号が `UBYTE4` でした。
[Wine の頂点宣言の試験](https://github.com/wine-mirror/wine/blob/master/dlls/d3d9/tests/device.c#L607-L613)
にも同じ例があります。固定機能では元の重みを浮動小数で読みます。行列番号はどちらの
形式でも下位バイトから読み、色の入れ替えや正規化は行いません。
プログラム可能な頂点シェーダーでは、宣言された型に応じて色とバイト列を区別します。

固定機能では、指定した重みの個数と行列番号の手前にある重みの欄の数が一致する
`XYZB1`～`XYZB4` を扱います。余分な欄のある形式はソフトウェア頂点処理で
指定数のすぐ後ろが読まれ、宣言が示す番号の位置とは一致しない例がありました。
[固定機能の重みは 3 個まで](https://learn.microsoft.com/en-us/windows/win32/direct3d9/geometry-blending)
です。重み用の欄が余る形式や `XYZB5` の固定機能描画は拒否します。
シェーダー用の宣言では `XYZB5` の 4 成分と最後の欄を区別できます。

#### Windows 2000 での確認

[共通の試験](../../Guest/Windows2000/Voodoo2/world-palette.h)は、行列番号 0、3、79、255 と
三角形ストリップ、頂点番号を使ったリストを組み合わせます。4 本の帯を上下に離し、
周囲の黒い部分も含めて 64×64 画素を読み戻します。横に隣接して並べる試作では、
後の帯が先の帯のはみ出しを隠すことがありました。

| API | ハードウェア頂点処理 | ソフトウェア頂点処理 | 行列の照合点数 |
| --- | --- | --- | ---: |
| Direct3D 8 | `A:\RSDX8 /palette` | `A:\RSDX8 /swpalette` | 24,576 |
| Direct3D 9 | `A:\RSDX9 /palette` | `A:\RSDX9 /palettesw` | 98,304 |

Direct3D 8 は `LASTBETA_UBYTE4`、Direct3D 9 は `UBYTE4` と `D3DCOLOR` を
`SetFVF` と明示的な頂点宣言の両方で試します。いずれも 3 解像度と 16・32 ビット色です。
DDI 8 版で Direct3D 9 も試す場合は、DDI 9 版の試験用 FD にある `RSDX9.EXE` を実行します。

DirectX 9.0c のソフトウェア頂点処理には違いが 1 つあります。
`D3DVBF_0WEIGHTS` で左端が 16 の図形に、行列 0 で −8、指定した行列 32 で
+8 の平行移動を設定すると、Direct3D 9 のソフトウェア頂点処理だけが左端 8、
Direct3D 8 の両経路と Direct3D 9 のハードウェア頂点処理では 24 でした。
このため Direct3D 9 のソフトウェア試験だけは最初の赤い帯に行列 0 を適用した
位置を検査します。ハードウェア処理では指定した行列 255 が必須です。

2 CPU の Windows 2000 SP4 の複製で DDI 8 と 9 の両版を試し、各版で上記 4 通りが
それぞれの期待値に一致しました。CPU 描画で基礎試験を含め各版 768 回の描画と
14,496 枚の三角形を処理し、拒否と再実行は 0 件でした。
通常版の試験では `--rsdx8-palette` と `--rsdx9-palette` を使います。
ソフトウェア頂点処理を選ぶには対応する `--rsdx8-sw` か `--rsdx9-sw` を併用します。
0.8.68 と旧 Mac 版（`99da440d`）では両 API で行列番号の上限が 0 となり、
`/palette` は最初の描画前に未対応を返します。その後で Direct3D 9 の `/raster`
と Direct3D 8 の `/skin` の合計 42 画面、7,008 三角形を確認しました。

署名した通常版（Mac 側 `2b7b69ba`）と 0.8.68 の組み合わせで、上の 4 通りを
Metal と CPU の両方で試しました。行列番号を検査する画素は 8 回の合計で 491,520、
基礎試験の最終表示は 3,244,032 画素で、それぞれ期待値と一致しました。基礎試験を
含めて 1,536 回の描画、28,992 枚の三角形を処理し、拒否と再実行は 0 件です。
0.7.39 でも Direct3D 9 の Metal と Direct3D 8 の CPU でハードウェア頂点処理を試し、
両方とも一致しました。消音中の音声不足は 0.8.68 の 8 回で計 98 回、0.7.39 の 2 回で
計 28 回です。記録した 28 区間はすべて音声のピークが 0 で、音声の破棄はありませんでした。

### 2 組の頂点位置と法線の補間

RS-GPU 0.7.40（DDI 8）と 0.8.69（DDI 9）から、対応する Mac 版と組み合わせると
`D3DVTXPCAPS_TWEENING` を通知します。1 個のモデルの形を 2 組の頂点データの間で
変化させるための機能です。アプリが指定する [補間率](https://learn.microsoft.com/en-us/windows/win32/direct3d9/vertex-tweening)
を `t` とすると、位置と法線のそれぞれで、照明やクリッピングの前に
`(1 − t) × 第 1 の値 + t × 第 2 の値` を求めます。ワールド行列の重み付けとは併用できません。

- `D3DRS_VERTEXBLEND` に `D3DVBF_TWEENING` を設定し、`D3DRS_TWEENFACTOR` に
  32 ビット浮動小数の補間率を指定します。既定値は 0 です。
- [頂点の宣言](https://learn.microsoft.com/en-us/windows/win32/direct3d9/using-vertex-tweening)
  で、第 2 の位置、第 2 の法線、または両方を `FLOAT3` として渡します。
  [DDI 8 の位置 15 と法線 16](https://learn.microsoft.com/en-us/windows/win32/direct3d9/mapping-between-a-directx-9-declaration-and-directx-8)
  は、DDI 9 の `POSITION1` と `NORMAL1` に対応します。
- [ドライバ](../../Tests/RS/RS2D/XPDM/streams8.inc)が描画中だけ入力範囲を確保し、
  [Mac 版](../../Sources/NP2Core/rs/voodoo2/gather9.h)が頂点を読み取るときに補間します。
  Metal に渡すコピーと CPU が直接読み取る頂点で同じ計算を使います。
  補間を無効にした後は第 2 のデータに触れません。頂点シェーダーには元の入力を渡します。

[検査用プログラム](../../Guest/Windows2000/Voodoo2/world-tween.h)は、位置のみ、法線のみ、
両方の順に入力を変えます。補間率を 0、1/4、3/4、1 と変えると、位置は
横方向に 0、8、24、32 画素動きます。法線は正規化を切り、直交する赤と緑の平行光で、
赤、緑それぞれの強さを 51 刻みで照合します。Direct3D 9 のハードウェア頂点処理で
複数のストリームとオフセットが使える場合、両方の補間では 2 本の頂点バッファを使います。
各バッファの先頭 8 バイトと最初の 1 頂点を飛ばし、頂点ごとに 4 バイトの隙間を入れます。

| Windows 2000 のコマンド | 入力と照合内容 |
| --- | --- |
| `A:\RSDX9.EXE /tween`、`A:\RSDX8.EXE /tween` | 片方を省いた頂点宣言と、両方ある頂点宣言。移動量と照明の色を検査 |
| `A:\RSDX9.EXE /tweensw` | ソフトウェア頂点処理。2 組とも明示して移動量と照明の色を検査 |
| `A:\RSDX8.EXE /swtween` | ソフトウェア頂点処理。移動量と第 1 法線での照明を検査 |

Windows 2000 SP4 と DirectX 9.0c のソフトウェア頂点処理では、第 2 の位置や法線を
省略すると、直前の描画やデバイス再設定によって位置や照明の色が変わる場合がありました。
この経路では同じ頂点宣言を使い、変えない位置や法線も繰り返して渡します。
さらに Direct3D 8 のソフトウェア頂点処理では、補間率を変えても赤のままでした。
この条件での一致は第 1 法線を使った描画の再現で、法線補間の成功には数えません。

通常版で再現するには、`Scripts/test-rs-app-win2000` の
`--rsdx9-fd` に `--rsdx9-tween`、`--rsdx8-fd` に `--rsdx8-tween` を組み合わせます。
ソフトウェア頂点処理では `--rsdx9-sw` または `--rsdx8-sw` を追加します。
640×480、800×600、1024×768 の各 16・32 ビットで、3 種類の入力に対して
背景を含む 128×128 画素、合計 294,912 画素をゲスト内で読み戻します。
Mac 側では通常の最終画面と、途中の描画回数を照合します。

[入力の検査](../../Tests/RS/RS2D/XPDM/test-program20.inc)では 3,084 通りの補間と
範囲外の入力を試しました。[Metal 向けの頂点のコピー](../../Tests/RS/RS2D/XPDM/test-metal-mesh8.inc)
では、頂点番号 0、341、65,535 だけを使うメッシュを 3 頂点分にまとめ、
元の入力を消した後も補間した座標を参照できることを確かめました。

署名した通常版で、DDI 9 は API、頂点処理、描画先（Metal または CPU）を
切り替えた 8 条件、DDI 8 は Direct3D 9 と Metal、Direct3D 8 と CPU の 2 条件を
検査しました。合計 2,949,120 画素が上の条件別の期待値と一致しました。
描画要求は計 2,040 回で、拒否と CPU による再実行は 0 回でした。
Direct3D 8 では頂点宣言を作成する前にクリアすると各入力で余分に描画が終了したため、
宣言の作成後、`BeginScene` の直後にクリアします。終了回数は 54 回から想定した 36 回に戻りました。
0.8.68 用の Mac 版に 0.8.69 を入れた場合は、両 API とも補間を通知せず、
補間の検査は `D3DERR_NOTAVAILABLE` で終了しました。同じ環境で従来の行列の検査は通ります。

Windows 2000 SP4、2 CPU、DDI 9、1024×768、32 ビットで 3DMark2001 SE Build 330 の
全 17 項目が完了し、結果画面は 3,741 点でした。各項目の計測中に 22,328 枚を描き、
表示のために送った 22,278 枚はすべて完了しました。50 枚は送信前に置き換わりました。
画面の取り込みと別の検査を並行した 1 回の記録です。Car Chase High 開始時には
約 11.22 秒の黒画面が残ります。各場面の全画素の正しさや実時間での速度を保証する値ではありません。

### テクスチャの色と透明度を合成する

RS-GPU 0.7.41（DDI 8）と 0.8.70（DDI 9）から、対応する Mac 版で
[固定機能のテクスチャ演算](https://learn.microsoft.com/en-us/windows/win32/direct3d9/d3dtextureop)
を 9 種類追加しました。入力を `A`、`B`、第 1 入力のアルファを `a` とします。
入力の反転とアルファの複製を済ませてから計算します。

| `D3DTOP_` に続く名前 | 計算 |
| --- | --- |
| `BLENDDIFFUSEALPHA`、`BLENDTEXTUREALPHA`、`BLENDFACTORALPHA`、`BLENDCURRENTALPHA` | `w × A + (1 − w) × B`。順に頂点色、テクスチャ、定数色、直前の段のアルファを `w` に使う |
| `BLENDTEXTUREALPHAPM` | `A + (1 − w) × B`。テクスチャのアルファを `w` に使う |
| `MODULATEALPHA_ADDCOLOR`、`MODULATEINVALPHA_ADDCOLOR` | `A + a × B`、`A + (1 − a) × B` |
| `MODULATECOLOR_ADDALPHA`、`MODULATEINVCOLOR_ADDALPHA` | `A × B + a`、`(1 − A) × B + a` |

下 2 行の 4 演算は色専用です。上 2 行の重みは入力の選択や反転に影響されません。
とくにテクスチャのアルファを重みにする場合は、入力に `D3DTA_TEXTURE` がなくても
画像が必要です。各段で RGB とアルファを同じ入力から独立に計算し、結果を 0〜1 に収めます。
[CPU と Metal の共通演算](../../Sources/NP2Core/rs/voodoo2/combiner8.h)を
[整数の期待値](../../Tests/RS/RS2D/XPDM/check8.inc)と 589,824 通りで照合しました。

[ゲスト内の検査](../../Guest/Windows2000/Voodoo2/texture-blend.h)では
1 段目で定数色と頂点のアルファの反転を選び、2 段目で 9 列に異なる演算を指定します。
3 段目では 1 行おきにアルファを RGB へ複製し、アルファのない表示形式でも
重みと出力を確かめます。2 種類の頂点色、6 つの表示モードで、余白を含めて
128×128 画素を読み戻します。1 回の起動で計 98,304 画素、216 回の追加描画です。

| API | ハードウェア頂点処理 | ソフトウェア頂点処理 | 通常版のオプション |
| --- | --- | --- | --- |
| Direct3D 8 | `A:\RSDX8.EXE /texblend` | `A:\RSDX8.EXE /swtexblend` | `--rsdx8-texblend` |
| Direct3D 9 | `A:\RSDX9.EXE /texblend` | `A:\RSDX9.EXE /texblendsw` | `--rsdx9-texblend` |

0.8.69 用の Mac 版に 0.8.70 を導入した場合は、この 9 種類を通知しません。
同じ検査が両 API で `D3DERR_NOTAVAILABLE` になること、従来の頂点補間の検査が
引き続き 6 モードとも通ることを確かめました。

署名した通常版の Windows 2000 SP4 で、DDI 9 は API、頂点処理、描画先（Metal または CPU）を
切り替えた 8 条件、DDI 8 は Direct3D 9 と Metal、Direct3D 8 と CPU の 2 条件を
試しました。追加した検査の 983,040 画素が一致し、従来の最終画面も全 10 回で一致しました。
合計 3,480 回の描画要求、39,360 面で、拒否、CPU による再実行、フレーム落ちはすべて 0 回でした。
消音区間では計 191 回の音声不足を記録しました。

3DMark2001 SE の 16 場面、2,935,724 プリミティブを同じ入力から再描画したところ、
`99da440d` の時点と各場面の差の集計が一致しました。CPU と Metal で
RGB の差は最大 1 階調、24 ビット深度の差は 1 画素で 3、ステンシルの差はありません。
この比較の基準は CPU 再描画です。

### 3 入力のテクスチャ合成と一時レジスタ

RS-GPU 0.7.42（DDI 8）と 0.8.71（DDI 9）から、Direct3D 8 と 9 で
[3 入力の演算](https://learn.microsoft.com/en-us/windows/win32/direct3d9/d3dtextureop)と
[一時レジスタ](https://learn.microsoft.com/en-us/windows/win32/direct3d9/d3dta)を使えます。
色とアルファには別々の入力を指定でき、各入力で反転とアルファの複製ができます。

| 演算 | 各成分の計算 |
| --- | --- |
| `MULTIPLYADD` | `ARG0 + ARG1 × ARG2` |
| `LERP` | `ARG0 × ARG1 + (1 − ARG0) × ARG2` |

各画素で `CURRENT` は頂点色、`TEMP` はゼロから始まります。色とアルファの計算を終えたら
`RESULTARG` で選んだ片方だけを更新します。省略時の書き込み先は `CURRENT` です。
DDI 9 版で Direct3D 9 を使う場合は段ごとに定数色 `CONSTANT` も指定できます。
初期値は白です。DDI 8 版または Direct3D 8 では検査に共通の定数色 `TFACTOR` を使います。

[表示ドライバ](../../Tests/RS/RS2D/XPDM/commands8.inc)は各状態を別々に記録し、
状態ブロックを復元した後も描画時に [既存のパケット](../../Sources/NP2Core/rs/voodoo2/stream.h)
の空きビットにまとめます。パケットの長さは変わりません。`ARG0` だけがテクスチャを
参照するときも画像が必要です。整数で求めた期待値と 131,072 通りで照合しました。

[ゲスト内の検査](../../Guest/Windows2000/Voodoo2/texture-blend.h)では、前半の 2 行を 3 段で、
後半の 2 行を 6 段で描きます。後半は計算結果を `TEMP` に保存したまま `CURRENT` を黒、白と
書き換え、最後に保存した値を重みにして色を反転します。1 行おきにアルファを RGB に複製し、
16 ビットと 32 ビットの計 6 モードで 98,304 画素を読み戻します。

| API | ハードウェア頂点処理 | ソフトウェア頂点処理 | 通常版のオプション |
| --- | --- | --- | --- |
| Direct3D 8 | `A:\RSDX8.EXE /texargs` | `A:\RSDX8.EXE /swtexargs` | `--rsdx8-texargs` |
| Direct3D 9 | `A:\RSDX9.EXE /texargs` | `A:\RSDX9.EXE /texargssw` | `--rsdx9-texargs` |

Mac 側が 0.8.70 対応版の場合、0.8.71 は新しい機能を通知しません。両 API で
`/texargs` が `D3DERR_NOTAVAILABLE` を返し、従来の `/texblend` は合格しました。

署名した通常版で Windows 2000 SP4 を起動し、DDI 9 で API、頂点処理、描画先（Metal または CPU）
を組み合わせた 8 条件、DDI 8 で Direct3D 9 と Metal、Direct3D 8 と CPU の 2 条件を確認しました。
追加検査の 983,040 画素と従来の最終画面が一致しました。計 3,480 回の描画要求、39,360 面で
拒否、CPU による再実行、フレーム落ちは 0 回でした。通常速度の区間は 60.155〜60.383 fps、
無音区間の音声バッファ不足は計 261 回です。DDI 8 の CPU 検査はホストのスリープをまたいで
一度時間切れになったため、制限時間を延ばして同じフレーム数で再実行した結果を採用しました。

Metal の検証を有効にした試験では 4,236 件の処理を計測し、3 入力と一時レジスタを使う
36 件も CPU と一致しました。3DMark2001 SE の 16 組の再描画で、`24f2747a` から
RGB、深度、ステンシルの差の集計に変化はありませんでした。

### 次の段のテクスチャで色とアルファを事前乗算する

RS-GPU 0.7.43（DDI 8）と 0.8.72（DDI 9）から
[`PREMODULATE`](https://learn.microsoft.com/en-us/windows/win32/direct3d9/d3dtextureop)
を使えます。この指定がある段では `ARG1` を出力します。直後の段にテクスチャがあれば、
その段で入力に選んだ `CURRENT` にテクスチャの値を掛けます。色とアルファを個別に指定でき、
テクスチャがない場合や次の次の段には引き継ぎません。これで Direct3D 8 と 9 の
`TextureOpCaps` は `DISABLE` から `LERP` までの 26 ビットがそろいます。
個々の演算の組み合わせや DirectX 全体の互換性は引き続き検証が必要です。

[共通の合成処理](../../Sources/NP2Core/rs/voodoo2/combiner8.h)では、反転やアルファの複製を
適用する前に乗算します。入力だけを変えるため、`RESULTARG` が `TEMP` なら `CURRENT` の
保存値は変わりません。`BLENDCURRENTALPHA` が暗黙に使う重みも元のアルファを参照します。
この適用順序は RS の解釈です。実機との照合は未実施です。

色のみ、アルファのみ、両方の 3 通りで各 256×256 組を整数の期待値と比較しました。
[Windows 側の検査](../../Guest/Windows2000/Voodoo2/texture-blend.h)では 3 通りを
`ARG1`、反転した `ARG2`、テクスチャなしで繰り返します。3 段と 6 段の経路でアルファを
色としても読み戻し、6 モードで 98,304 画素を照合します。

| API | ハードウェア頂点処理 | ソフトウェア頂点処理 | 通常版のオプション |
| --- | --- | --- | --- |
| Direct3D 8 | `A:\RSDX8.EXE /premod` | `A:\RSDX8.EXE /swpremod` | `--rsdx8-premod` |
| Direct3D 9 | `A:\RSDX9.EXE /premod` | `A:\RSDX9.EXE /premodsw` | `--rsdx9-premod` |

0.8.71 対応の Mac 版に新しい DDI 9 ドライバを導入すると、両 API の機能ビットは
`0x03feffff` のままで `/premod` は `D3DERR_NOTAVAILABLE` を返します。
従来の `/texargs` は両 API とも引き続き通ります。

検証用コアで DDI 8、DDI 9 の両方を試しました。各ドライバで API と頂点処理を
切り替えた計 8 条件で追加検査の 786,432 画素が一致しました。描画の拒否や再実行はありません。
Metal の検証層を有効にした試験では 4,282 件を計測し、追加の 36 件で CPU と一致しました。

署名済みの通常版 `bb675e7c` でも、SP4 の複製を条件ごとに起動しました。
0.8.72 では Direct3D 8 と 9、ハードウェアとソフトウェアの頂点処理、Metal と CPU の描画を
組み合わせた 8 通りを検査しました。0.7.43 ではハードウェア頂点処理で Direct3D 9 と Metal、
Direct3D 8 と CPU の 2 通りです。追加検査の全 983,040 画素が一致しました。
合計 3,480 回の描画、39,360 面で拒否、再実行はともに 0 件でした。

通常速度の区間は 60.006〜60.374 fps でした。消音時のバッファ不足は計 206 回、
破棄は 0 フレームでした。これは Mac のスリープをまたいだ最初の 1 条件を測り直した結果です。
最初の試行でも描画は一致しましたが、通常速度の区間で音声が 56,602 フレーム破棄されました。
いずれの試行でも音声の不足・破棄を記録した区間のピークは 0 です。

### 固定機能とピクセルシェーダー 1 のマルチサンプル

Direct3D 8 と 9 で、板に貼った画像をアルファテストで切り抜く場合を調べました。
例えば 1 画素の中でテクスチャのアルファ値がしきい値をまたぐと、2 倍のマルチサンプルで
片方の点だけが合格し、全体に白くなるはずの画素に背景色が混ざっていました。

固定機能と `ps_1_1` から `ps_1_4` のテクスチャ座標は各サンプルで元の画素の中心を参照します。
Metal で頂点を変換するときは[ビューポートの移動量](../../Sources/NP2Core/rs/voodoo2/mesh_metal8.h)を
補間位置から引きます。シェーダーの処理と深度テストは引き続きサンプルごとに行います。
点のスプライトもテクスチャは中心で読みます。通常の描画にはマルチサンプル専用の計算を加えません。
Metal が失敗して [CPU で再描画](../../Sources/NP2Core/rs/voodoo2/mesh8.h)するときも、選択された
サンプルの位置と有効な点のマスクを引き継ぎます。

[Windows の試験](../../Guest/Windows2000/Voodoo2/aa-textures.h)は白い 2×1 テクスチャに
透明と不透明の両端を作り、線形フィルタ、反対方向の座標、遠近補正を使います。
修正前は Direct3D 8 と 9 の両方で最初の 640×480、16 ビット、2 倍の (80, 64) が
`ffff` の代わりに `841f` になりました。Mac 側の更新だけで直ります。

| API | Windows 内での起動方法 | 通常版の追加オプション | Windows 内の比較 |
| --- | --- | --- | ---: |
| Direct3D 8 | `A:\RSDX8 /aatex`、`/swaatex` | `--rsdx8-aatex` と必要に応じて `--rsdx8-sw` | 24 画面、393,216 画素 |
| Direct3D 9 | `A:\RSDX9 /aatex`、`/aatexsw` | `--rsdx9-aatex` と必要に応じて `--rsdx9-sw` | 28 画面、458,752 画素 |

署名済みの NP2A-RS 通常版、Windows 2000 SP4、RS-GPU 0.8.57 で、各 API とも頂点処理と描画を切り替えた
4 通りが表のとおり一致しました。Mac でもそれぞれ最終画面の 786,432 画素が一致しました。
8 回とも拒否、再実行、フレーム落ちは 0 件です。通常速度の消音試験では、音声バッファ不足を
1 回の試験あたり 5〜15 件記録しました。

### 全画面の解像度の変更

RS-GPU 0.7.25 と 0.8.36 の [14 解像度と切り替えの検査](rs-gpu.md#ゲーム用の全画面モード) は、
Direct3D 9 では `A:\RSDX9 /modes` で試せます。DDI 8 版を使う場合も、
DDI 9 版の FD から試験プログラムだけを起動できます。

### 全画面のページの順序

RS-GPU 0.7.24 と 0.8.35 では、Direct3D 8 と 9 の全画面で背面を 1〜3 枚指定できます。
[Direct3D のフリップ](https://learn.microsoft.com/en-us/windows/win32/direct3d9/flipping-surfaces)
で前面が A、背面が B、C の場合、B を表示すると次に書くのは C です。
旧版は A を描画先に戻していました。Windows 2000 で 2 回目の表示が古いままになる場合や、
Direct3D 9 が `0x88760827` を返す場合がありました。

[ドライバ](../../Tests/RS/RS2D/XPDM/ddraw.inc) は
[DdFlip](https://learn.microsoft.com/en-us/windows/win32/api/ddrawint/nc-ddrawint-pdd_surfcb_flip)
の呼び出し中だけ、[次のカラーバッファ](../../Tests/RS/RS2D/XPDM/flip8.inc)を調べます。
最初の表示前に別の背面が指定されても描けるように、[コンテキストの作成時](../../Tests/RS/RS2D/XPDM/d3d.inc)に
背面と元の前面の識別番号を登録します。前方のリストの末尾からは逆方向にたどって先頭を選びます。深度バッファは回転させません。
幅・高さ・行サイズと重なりを調べ、リンクに循環や分岐がある場合は探索を打ち切ります。
単に表示する順序を切り替えるこの機能と、複数の描画先へ同時に色を書く MRT は別の機能です。

[確認用プログラム](../../Guest/Windows2000/Voodoo2/chain.h)は `A:\RSDX8 /chain` と
`A:\RSDX9 /chain` です。ソフトウェア頂点処理ではそれぞれ `/swchain`、`/chainsw` を指定します。
DDI 8 版で Direct3D 9 を試すときは、DDI 9 版の FD から試験プログラムだけを起動します。

- 640×480、800×600、1024×768 で背面をそれぞれ 1、2、3 枚に設定します。
  RGB565 と D16 の組み合わせ、深度なしの XRGB8888 の両方で `FLIP` を 8 回ずつ繰り返します。
  背面に四角形を描き、表示前後と次にそのページを使うときの色を検査します。
  最初の 2 回は背面を逆順に指定します。以降は自動で描画先が移ることを確認します。
  合計は 48 回、176,128 画素です。初期化前の画素は比較しません。
- 同じデバイスを `DISCARD` に再設定し、2 倍は背面を 2 枚、4 倍は 3 枚使います。
  このときは表示後に内容を保持する必要がないので、表示された色を検査します。
  Direct3D 8 は 24 フレーム、393,216 画素、Direct3D 9 は `NONMASKABLE` も含む
  28 フレーム、458,752 画素を照合します。
- 通常版では `--rsdx8-chain` または `--rsdx9-chain` を使います。
  Mac に表示された最後の 786,432 画素と、描画数、拒否、再実行も検査します。

### 画面端の奥行きと描画の復旧

画面の端で三角形を切ると、新しい頂点を1/256画素単位で丸めたときに深度がずれます。検証したAppleシリコンのMetalでは、左右に表示幅の1/4、上下に高さの1/4を残してから切る計算が、位置と大きさの異なる9種類のビューポートで実測に合いました。これは実測に基づく近似で、すべてのGPUに共通する仕様とは限りません。

[CPUでの頂点処理](../../Sources/NP2Core/rs/voodoo2/lighting8.h)とMetal失敗時の再描画でも同じ余白を残します。描き込む範囲は元のビューポートとシザー矩形の共通部分に限ります。手前と奥のクリップ面、点の描画範囲は広げません。

内側の端点の W が大きいと、そこから測った交点の位置が単精度で 1 に丸まり、補間の途中で W が 0 になることがあります。
外側の端点が切断面に近く、かつ W が非負で内側より小さいときは、外側を起点にします。それ以外は内側を起点にします。
隣の三角形が同じ辺を逆順に渡しても、位置、色、霧、テクスチャ座標を同じ順で計算します。
[線分の試験](../../Tests/RS/RS2D/XPDM/model8.inc)では7面、両方向、5種類の W の計70通りを倍精度の計算と比較します。

3DMark2001 SE から保存した16組の描画命令を、各1024×768、D24S8でMetalとCPUに渡しました。
両者の深度が2段階以上違う画素は延べ162から104、最大差は4から3に減りました。
このうち Advanced Pixel Shader の水面が161から103です。RGBのいずれかが2階調以上違う画素は修正前後とも6、最大差は10でした。
ステンシルの差はありません。これは同じ命令の再描画の比較です。実機との一致や全フレームの一致は未確認です。

`Scripts/test-rs-xpdm --check --verify-metal` の [mesh_clipped_depth](../../Tests/RS/RS2D/XPDM/test-metal-mesh8.inc) では、4辺と6通りの頂点順を試します。転送後にゲストのデータを上書きして描画失敗を再現し、復旧した186点の深度が計算値から2段階以内で、描画範囲外の色と深度が変化しないことを検査します。

画面の隅では複数の辺で切られた面が最大七角形になります。XとYだけで切る場合は、元のクリップ座標をWで割る前に並べ、Y、Xの順で切ります。検証機のMetalに合わせ、五角形までは先頭の頂点から、六角形と七角形は最初の2頂点から三角形に分けます。分割後の表裏は元の頂点順に戻します。フラットシェーディングの色は入力時の先頭頂点から取ります。

同じ試験で四〜七角形になる5図形をMetalで描き、裏面の除去を有効にして6通りの順でCPUに再描画させます。全画素の色と描画範囲が一致し、D24の差が2段階以内に収まることを検査します。[model_clip_attributes](../../Tests/RS/RS2D/XPDM/model8.inc) ではWと頂点順を変えた七角形384通りで、各三角形の向きと全頂点の色、テクスチャ座標を検査します。

日本語版Windows 2000 SP4、DirectX 9.0c、RS-GPU 0.8.9で保存した3DMark2001 SEの場面を再生し、同じ描画要求をMetalとCPUで比較しました。各場面1フレーム、1024×768、D24S8での結果です。

| 場面 | 深度差が2以上の画素数（変更前 → 変更後） | 最大深度差 | RGBのいずれかの差が9以上の画素数 |
| --- | ---: | ---: | ---: |
| Car Chase | 0 → 0 | 1 → 1 | 15 → 15 |
| Dragothic | 534 → 2 | 3 → 2 | 2 → 2 |
| Lobby | 0 → 0 | 1 → 1 | 1 → 1 |
| Nature | 188 → 187 | 1,354,980 → 136,324 | 11 → 10 |

ステンシルの差は4場面とも0です。1段階の色差も数えるとCar Chaseで9画素、Dragothicで4画素増えています。Natureでは、テクスチャの補間値がアルファテストのしきい値に近いと、わずかな丸めの差で手前と奥の別の面が残る例があります。

### 傾いた面の24ビット深度

Metalで頂点を変換する三角形は、クリップ座標の `Z` と `W−Z` を透視補間します。ピクセル側で両者の和を使い、近い方の端からビューポート内の深度を求めます。頂点で `W` が0になる場合にも、その場で割る必要がありません。傾きによるバイアス、点、16ビット深度には引き続きMetalの深度を使います。シェーダーが明示的に深度を書いた場合はその値が優先されます。

[metal_eye_depth](../../Tests/RS/RS2D/XPDM/test-metal-depth9.inc) は頂点を視点の前後に移動し、手前と奥のクリップ面、深度範囲3通りを組み合わせて検証します。MetalとCPU復旧の各9,576点で深度差の平均を0.5段階以下、最大を4段階以下とし、`W` が変わっても深度が一定になる面は全画素の完全一致を確認します。

### 奥行きが一定の面

3DMark2001 SEのNatureでは、同じ奥行きの頂点で構成された面に葉のテクスチャを貼ります。
Metalのラスタライザーが返す深度とCPUの投影結果に最大2段階の差がありました。
24ビット深度を使う三角形で、隣接画素間の深度と `W` の変化がどちらも0のときは、
CPUと同じ順で `Z/W` を求め、ビューポートの拡大と移動を1回の積和演算で行います。
深度が一定でも `W` が変わるときは、後続の等値比較を保つためラスタライザーの深度を使います。

[metal_constant_w](../../Tests/RS/RS2D/XPDM/test-metal-depth9.inc) は96枚の面、3通りの投影、
3通りの深度範囲で入力から期待値を計算します。M4 MaxのMetalで修正前に異なった
147,456画素を含め、修正後はMetalとCPU復旧の各884,736画素が一致しました。
同じ4場面でCPUとMetalの描画命令をそろえて照合すると、深度差が1段階を超える画素は
Natureで4,788から228に減り、Car Chaseで10、Dragothicで566、Lobbyで4のままでした。
透明度の判定で前後の面が入れ替わる画素などには差が残ります。

### 遠くにある面の深度

奥行きが1に近いと、頂点ごとに `Z/W` を単精度へ丸めただけで、深度テストで残る面が変わることがあります。標準の深度範囲で三角形全体が奥側にあり、深度に傾きがあるとき、[CPUで投影する経路](../../Sources/NP2Core/rs/voodoo2/lighting8.h)は先に `(W−Z)/W` を求めます。画素の位置で補間してから1から引きます。独立した霧の値を渡す場合、投影済みの入力、深度の一定な面や傾きによるバイアスには従来の値を使います。

[Metalで投影する経路](../../Sources/NP2Core/rs/voodoo2/mesh_shader8.h)では隣接画素間の深度差が丸めで0になる場合があります。`Z` と `W−Z` の和で復元する `W` は、加算による単精度の丸めで1段階だけ変化することもあります。この範囲で奥側の面に変化があれば、引き続き奥の端からの距離を使います。奥行きも `W` も一定のときの計算は維持します。

[mesh_far_depth](../../Tests/RS/RS2D/XPDM/test-metal-mesh8.inc) は、補間の重みが1/2、1/4、1/4になる画素を検査します。丸めで期待値の上下にずれる2例と、ほぼ水平な面の上り・下りを使います。6通りの頂点順、Metalの描画と計算シェーダー、失敗時のCPU復旧で期待値に一致しました。

上記と同じ3DMark2001 SEの4場面で、1フレームずつCPUとMetalの出力を比較しました。各786,432画素のうち、値が異なる画素の数です。

| 場面 | 深度差が1以上（変更前 → 変更後） | 深度差が2以上 | RGBのいずれかの差が9以上 |
| --- | ---: | ---: | ---: |
| Car Chase | 83,915 → 22,009 | 0 → 0 | 15 → 13 |
| Dragothic | 165,903 → 55,489 | 2 → 0 | 2 → 2 |
| Lobby | 92,294 → 22,023 | 0 → 0 | 1 → 1 |
| Nature | 66,049 → 4,316 | 187 → 3 | 10 → 6 |

ステンシルは全画素で一致しました。Natureで残った3画素のうち、1画素は深度差2です。ほかの2画素ではアルファテストの境目で残る面が入れ替わり、深度の最大差は136,324でした。これらの比較だけで実機の描画との一致は判断できません。

### アルファテストと一定のW

三角形の3頂点のWが等しいとき、テクスチャ座標は画面上で線形に変化します。
各頂点の重みを単精度に丸めてから足すと、和が1から外れることがあります。
例えば2×1のテクスチャの両端のアルファが0と253で、中央の値が126.5の場合、
8ビットに丸めて127以上を描く設定では中央が描かれます。
補間で中央より少し左にずれると、手前の色と深度が両方とも失われます。

固定機能のアルファテストで、CPU描画と投影済みの頂点を使うMetal描画に
[共通の補正](../../Sources/NP2Core/rs/voodoo2/gradient8.h)を加えました。
三角形の辺から求めた整数の重みを上位と下位に分け、いったん求めた座標から各頂点までの差を
重み付けして補います。テクセルの座標を粗い格子に丸める方法では、中央のすぐ近くで
異なるはずの合否まで同じになるため採用していません。

[回帰試験](../../Tests/RS/RS2D/XPDM/check-affine8.inc)は180通りの三角形で、
すべての頂点が同じ座標の場合と横方向に変化する場合を試します。
中央と左右に2の−19乗ずつ離した点の計14,040点で、CPU、Metalの描画と計算、
GPU処理が失敗した後のCPU再描画がそれぞれ期待した深度と一致しました。

同じNatureの1フレームで、CPU再描画とMetalの頂点処理から始める描画を再比較しました。
RGBの異なる画素は350から340、いずれかの成分の差が9以上の画素は6から5、
深度差が2以上の画素は3から2、最大深度差は136,324から19,897に減りました。
Car Chase、Dragothic、Lobbyの3場面は上の表の補正後と同じ結果でした。

Natureの座標 (618, 110) と (756, 410) で、実際に読み出した4テクセルの透明度と
丸めた頂点位置から別に計算したアルファは、約126.499946と126.499412です。
CPUは両方の画素を棄却しました。Metalのハードウェア補間を使う経路は
(756, 410) で約126.50023になり、この段階では手前の面が残っていました。

### 頂点シェーダーで座標を作る切り抜き

Natureのこの描画では頂点シェーダー1.1がテクスチャ座標を作ります。
画素を処理する時点では既に補間されていて、元の3頂点の値は直接読めません。
そこで、該当する描画の頂点を[同じコマンドバッファの中で先に計算](../../Sources/NP2Core/rs/voodoo2/mesh_alpha_metal8.h)し、
頂点の出力と1/256画素に丸めた位置をGPU内に保存します。
[画素処理](../../Sources/NP2Core/rs/voodoo2/mesh_alpha8.h)では面番号から3個のインデックスをたどり、
Wが等しくクリップされていない面に、CPUと同じ辺の重みを使います。
遠近補正が必要な面とクリップで生じる頂点は従来の補間を使い、
ミップレベルを選ぶための微分は補正の前に求めます。

[回帰試験](../../Tests/RS/RS2D/XPDM/test-metal-alpha8.inc)では、アルファが0から253になる
境界を7か所設け、中央とその左右に2の−23乗、2の−22乗だけ離した点を調べます。
頂点シェーダーで誤った面が残るか消える箇所は134,400点中5,334点から0点になりました。
固定機能と頂点シェーダー、それぞれのMetal描画とCPU復旧の計537,600点で
色と深度が期待値に一致しました。

同じNatureの1フレームで上の2点の合否が一致し、RGBの異なる画素は340から306、
9階調以上違う画素は5から4、最大の成分差は79から17に減りました。
24ビット深度の最大差は19,897から2になり、差が2の画素が1点残りました。
ステンシルの差は0です。ほかの3場面の差の件数と最大値は変わりませんでした。
これは同じ描画命令をCPUとMetalで比べた結果です。実機との一致は別途確認が必要です。

追加の処理時間も同じ描画命令で調べました。変換後の頂点を保存する処理を切り替え、
4回の準備後に「入、切、切、入」の順で10組、各条件20回のGPU時間を記録しました。
Natureのこのフレームは92,789面で、82件中19件の描画が対象です。
短い頂点シェーダーの特殊化と、ARGBのテクスチャと頂点色を掛ける専用の画素処理を
頂点の保存時にも使うと、4回ごとに求めた時間差の中央値は2.19 msから0.41 msに減りました。
最終版で条件ごとに集計した中央値は無効時2.81 ms、有効時3.26 msです。
各条件内で全画素の色、深度、ステンシルは毎回同じでした。ゲーム全体の速度を示す値ではありません。

### 1/256画素の境界をまたぐ頂点

Metalに渡すクリップ座標がCPUの計算とビット単位で一致しても、透視除算とビューポート変換を経て
別の格子点に丸められることがあります。細い葉のように[アルファテスト](https://learn.microsoft.com/en-us/windows/win32/direct3d9/alpha-testing-state)
で前景の有無を決めると、わずかな位置の差で背景が見えるかどうかが変わります。

[固定機能と頂点シェーダー1.1](../../Sources/NP2Core/rs/voodoo2/mesh_shader8.h)では、
CPUと同じ順で投影した位置が格子の中間から1/2048画素以内にあるときだけ、選んだ格子点に向けて
最大1/2048画素ずらします。頂点を毎回格子点まで動かすと画面外で辺を切る位置までずれるためです。
[CPU復旧](../../Sources/NP2Core/rs/voodoo2/lighting8.h)でも、辺を切る必要がある場合は
交点を求める前に同じ補正を行います。点とユーザークリップ平面は対象外です。

[mesh_coverage_grid](../../Tests/RS/RS2D/XPDM/test-metal-mesh8.inc) は
幅1024、800、640、639と高さ768、600、480、479で、傾いた辺が通る整数座標を検査します。
M4 MaxのMetalで1,536点中155点の差が解消し、CPU再描画も含めて215点を描き、1,321点を除外しました。

次の表は当初の補正幅1/4096画素で、3DMark2001 SEの同じ4場面をMetalとCPUで比較した結果です。
各場面とも1024×768でD24S8を使いました。現在の補正幅と交点の計算での結果は
[クリップで生じた頂点と画素の境界](rs-gpu.md#クリップで生じた頂点と画素の境界)にあります。

| 場面 | 深度差が1を超えた画素 | RGBに差のある画素 | いずれかの色差が8を超えた画素 |
| --- | ---: | ---: | ---: |
| Car Chase | 10 → 0 | 7,054 → 7,046 | 15 → 15 |
| Dragothic | 566 → 534 | 475 → 488 | 2 → 2 |
| Lobby | 4 → 0 | 162 → 143 | 1 → 1 |
| Nature | 228 → 188 | 617 → 363 | 13 → 11 |

Dragothicの深度差の最大値は11から3になりました。色差がある画素は13増え、2以上の差がある画素数は
変わりません。Natureにはアルファテストの境界で奥の面が見えるかどうかの差が残ります。
この比較から実機との一致までは判断できません。

### 頂点シェーダーの積と和

同じ頂点に対する `mad`、`dp3`、`dp4`、行列演算の結果が、積と和を一度に丸めるか、別々に丸めるかで変わります。Metalの `vsStep` に合わせ、[1.1](../../Sources/NP2Core/rs/voodoo2/vertex_program8.h)と[2.0](../../Sources/NP2Core/rs/voodoo2/vertex_program20.h)をCPUで実行するときも積と和を分けます。内積の関数内にも同じ指定が必要です。2.0の頂点処理は引き続きCPUで行います。

[vs_rounding](../../Tests/RS/RS2D/XPDM/test-program20.inc) では、1に2の−13乗を足した数と引いた数を掛け、1を引きます。単精度で積を丸めれば0、まとめて丸めれば2の−26乗だけ負になります。命令と成分を変えた6組を両モデルで検査します。

3DMark2001 SEの4場面で[テクスチャ境界の試験](rs-gpu.md#頂点を共有する面の境界)と同じ入力を使うと、MetalとCPU再実行で24ビット深度が1段階を超えて異なる画素は20,694から5,368に減りました。8段階を超える差は13から9、32段階を超える差は8から6です。画面全体の比較では、半透明の面などで差が残っています。

16ビット深度でも1段階を超える深度差は8画素から6画素に減りました。一方、RGBのいずれかの成分で32階調を超える差は、Car Chaseで1画素増えて4場面合計6画素でした。

## RS-GPU 0.7.13で直した問題

0.7.12では、Direct3D 9のソフトウェア頂点処理を選ぶと最初のフレームを描けませんでした。最初のクリアより前に、Windowsが無効な状態のユーザークリップ平面0〜5の係数を初期化します。ドライバはこの命令を認識できず、後続の描画にも進めませんでした。

DDI 8と、ユーザークリップ平面に対応しない旧版のMacで使うDDI 9では、[命令の読み取り](../../Tests/RS/RS2D/XPDM/commands8.inc)でクリップ平面の有効化マスクが0の場合に限り、`D3DNTHAL_DP2SETCLIPPLANE` の個数、長さ、各平面の番号を確認して次の命令に進みます。[試験](../../Tests/RS/RS2D/XPDM/parser8.c)では、途中で切れたデータや範囲外の番号を拒否すること、直後の深度設定を正しい位置から読めることを調べます。`MaxUserClipPlanes` は0のままです。ユーザークリップ平面を有効にしたモデルや頂点シェーダーの描画は拒否します。

## 試験の手順

Windowsは必ず終了してから複製します。[RS-GPU](rs-gpu.md) 0.7.13以降とMicrosoftのDirect3D 9ランタイムが入った検証用の複製を使います。次のコマンドで作るFDには `RSDX9.EXE` だけが入ります。WindowsやDirectXのファイルは含みません。

```sh
Scripts/build-rs-voodoo2 --d3d9 --llvm-mingw "$LLVM_MINGW" --output "$WORK/rsdx9.hdm"
```

- ゲスト内で `A:\RSDX9.EXE` を実行するとハードウェア頂点処理、`A:\RSDX9.EXE /sw` ならWindowsのソフトウェア頂点処理です。どちらもHALで描画します。
- 640×480、800×600、1024×768で各RGB565とXRGBを試します。デバイスを作るのは1度だけです。解像度または色深度を変えるたび[Reset](https://learn.microsoft.com/en-us/windows/win32/api/d3d9helper/nf-d3d9helper-idirect3ddevice9-reset)を呼び、最初に登録した管理テクスチャとシェーダーを再使用します。
- 各モードの最初にフラットシェーディングで帯と扇を左右に描きます。4頂点の色を別々にし、各面の先頭の頂点で色を決め、[霧の濃さだけ](rs-gpu.md#フラットシェーディングで使う頂点と霧)を縦に変えます。2本の斜辺と画素中心が重ならないよう、横に1/4画素ずらします。色を選ぶ比較式と行番号から期待値を計算します。
- 続いて変換済みの頂点、インデックス付きの立体座標、頂点とピクセルのシェーダーを順に試します。手前の面の後に奥の面を重ね、深度検査も確かめます。最後は頂点シェーダーでUとVを反転し、ピクセルシェーダーでハードウェア頂点処理なら青、ソフトウェア頂点処理なら赤を足します。
- `Present` の前に中央128×128画素をすべて照合します。24フレームの合計は393,216画素です。解像度の変更中にWindowsのカーソルやウインドウの背景が混ざらないよう、試験用のウインドウが前面にある間だけポインタを隠し、終了時に戻します。

## Mac側でも表示を確認する

空き容量が少ないときは、次の例に `--clone-only` を追加できます。
`Scripts/test-rs-app-win2000` と `Scripts/benchmark-rs-win2000` で使えます。
macOS がシステムディスクや追加ディスクをクローンできなければ、その試験の起動前に停止します。
別のボリュームから全体をコピーすることはありません。元のディスクと試験用の一時領域は
同じ APFS ボリュームに置いてください。クローン作成後に Windows が書き換える部分や、
ログ、画面の記録には空き容量が必要です。

```sh
Scripts/test-rs-app-win2000 --app out/NP2A-RS.app --disk "$DISK" \
    --display rs-gpu --pci --memory-mb 256 --cpu-multiplier 96 \
    --issue --slice 4 --mode auto --frames 16900 --fast-until 12900 \
    --llvm-mingw "$LLVM_MINGW" --audio-buffer-ms 100 --flips \
    --rsdx9-fd 13900 --renderer metal
```

PCIを有効にしてインストールし、管理者で自動ログオンするディスクの例です。試験ごとに一時複製を作ります。`--rsdx9-sw` はWindowsの頂点処理、`--renderer cpu` はMacの描画先を切り替えます。2つは独立に指定できます。自動試験用のFDはゲスト内の照合がすべて通った場合だけ最後の画面を維持します。Macで頂点処理に応じた4色の領域と、その外側の背景を含む全786,432画素を確認し、描画命令の拒否やCPUへの再実行も調べます。

2026年12月27日、上記のDirectX 9.0cを導入した同じシステムを毎回複製し、ローカル署名済みの通常版（Mac側 `e8137b6`、ゲスト側0.7.13）で確認しました。これはフラットシェーディングの試験を追加する前の18画面の結果です。

| Windowsの頂点処理 | Macの描画 | ゲストの照合 | 最終表示の照合 | Metal / CPUの三角形 |
| --- | --- | ---: | ---: | ---: |
| ハードウェア | Metal | 294,912 | 786,432 | 72 / 0 |
| ハードウェア | CPU | 294,912 | 786,432 | 0 / 72 |
| ソフトウェア | Metal | 294,912 | 786,432 | 72 / 0 |
| ソフトウェア | CPU | 294,912 | 786,432 | 0 / 72 |

どの組み合わせも不一致は0画素、デバイスの再設定は5回、描画命令の拒否と再実行は0件でした。アプリの最終画面を反対の頂点処理の期待値で検査すると、全4条件で不一致を検出しました。

## フラットシェーディングを含む24画面の試験

同じ0.7.13で、上の試験に帯と扇を追加して再測定しました。修正前のMac側 `2d4a16d` では最初の640×480、16ビットの座標 (319, 178) で、期待値の黒に対して青が残りました。フラットシェーディングの頂点順と霧の修正後は次の結果になりました。

| Windowsの頂点処理 | Macの描画 | ゲストの一致画素 | 最終表示の一致画素 | Metal / CPUの三角形 |
| --- | --- | ---: | ---: | ---: |
| ハードウェア | Metal | 393,216 | 786,432 | 96 / 0 |
| ハードウェア | CPU | 393,216 | 786,432 | 0 / 96 |
| ソフトウェア | Metal | 393,216 | 786,432 | 96 / 0 |
| ソフトウェア | CPU | 393,216 | 786,432 | 0 / 96 |

いずれも署名済みの通常版を一時複製から起動し、24回のシーン終了、48回の描画、拒否0件、再実行0件を確認しました。期待値を逆にした場合は4通りともMac側で不一致を検出しました。

## 3DMark2001 SEの通し試験

RS-GPU 0.8.28の通常版では、1024×768、32ビット、Hardware T&L、深度24ビット、圧縮テクスチャ、アンチエイリアスなしで全17項目を完走し、3,543点でした。試験本編の17,365枚のうちMetalへ送信した17,293枚はすべて完了し、描画の拒否と再実行はありませんでした。消音試験中に音声の供給不足が5,555回、破棄した音声が2,246サンプルフレームありました。Car Chase Highの冒頭では約6.92秒の表示間隔が残りました。この間のエミュレーションスレッドのCPU時間は6.60秒、GPU時間は約21ミリ秒です。別試験も並行しており、以下の測定とは深度や実行条件が異なります。

DirectX 9.0cの導入後にDirect3D 8の既存アプリも動くかを確認しました。Windows 2000の2 CPU、倍率96、RS-GPU 0.7.13、Mac側 `e8137b6` で起動し、Build 330の17項目を1024×768、32ビット、Hardware T&L、D16、圧縮テクスチャ、アンチエイリアスなしで完走しました。設定変更ありの表示で3,766点です。別の試験も並行していたため、速度比較には使っていません。

ロードと切り替えを含む85,820回の描画結果を記録しました。本編69,727枚のうち、Metalに送信した54,999枚はすべて完了しました。描画命令の拒否と再実行は0件です。消音試験中に音声データの不足が69,218回ありました。実画面の表示時刻や全画素の正しさはこの集計からは判断できません。

Mac側 `8e53e66` とRS-GPU 0.8.0、DDI 9でも同じ17項目を完走しました。結果画面は3,792点で、設定変更ありの表示です。85,179回のうち本編69,284枚、Metalに送信した56,204枚はすべて完了し、拒否と再実行は0件でした。音声データの不足は73,601回です。どちらも早送りを使い、複数の試験を並行しているため、点差から性能の変化は判断できません。

RS-GPU 0.8.3では、ピクセルシェーダー1.4を使うAdvanced Pixel Shaderを含む全17項目を2回完走しました。どちらも設定変更ありで、結果画面の17個の測定値を `Scripts/check-rs-win2000-samples --gpu-table` で各項目の表示記録に対応付けました。

| Mac側 | スコア | 切り替えを含む全表示 | 本編 | Metal完了 / 送信 | Advanced Pixel Shaderの2段処理 |
| --- | ---: | ---: | ---: | ---: | ---: |
| `44b4c83` | 3,712 | 84,354 | 68,593 | 56,432 / 56,432 | 7,454 |
| `6bbb4e0` | 3,836 | 85,320 | 69,469 | 53,424 / 53,424 | 7,446 |

どちらも拒否と再実行は0件でした。Metalの列は本編で送信した画面だけを数え、全表示とは一致しません。消音再生中、音声コールバックでサンプルが不足した回数は順に83,043回、64,049回、遅延を抑えるために破棄した音声は2,290サンプルフレーム、0サンプルフレームです。いずれも早送り、途中の画面保存、他の試験との並行実行を含みます。

最長の表示間隔はどちらもCar Chase Highの最初の2枚の間で、7.39秒と7.11秒です。後者の記録では、この区間にエミュレーションスレッドが7.01秒、GPUが約12ミリ秒動いています。個別再生でも場面の開始時に黒い画面が続いてから車が見えることを確認しました。完走や送信の成功だけでは、画質や表示間隔の問題までは検出できません。

別途、[Pro版](https://benchmarks.ul.com/legacy-benchmarks)の画質試験で4場面を確認しました。16ビットのデスクトップから起動し、`Scripts/report-rs-gpu --quality-2001` で各場面の描画命令を確認しました。

| 場面 | 描画回数 | Metalの三角形 |
| --- | ---: | ---: |
| Car Chase | 493 | 134,212 |
| Dragothic | 228 | 89,909 |
| Lobby | 131 | 26,163 |
| Nature | 92 | 92,877 |

いずれも描画命令の拒否や再実行はありませんでした。CPUとMetalに同じ命令を渡す個別の照合では、輪郭や奥行きが近い箇所などに差が残っています。

### RS-GPU 0.8.39のダブルバッファ

Mac側 `1b54bd57` と同じ実装の通常版で、Windows 2000の2 CPU、倍率96、86音源、1024×768、32ビット、Hardware T&L、D24S8、圧縮テクスチャ、ダブルバッファ、AAなしで全17項目を完走しました。結果は3,392点です。各項目の数値と画面切り替えの記録を `Scripts/check-rs-win2000-samples --gpu-table` で照合しました。

本編16,869枚のうち表示処理に渡した16,828枚はすべて完了し、描画拒否と再実行は0件です。High Polygon 1はWindows内で127.5 MTriangles/sを記録し、1,218枚中41枚は表示処理への提出前に次の画像に置き換わりました。Car Chase Highの冒頭は6.85秒の空白があり、その間のエミュレーションスレッドの処理は6.24秒、GPUの処理は約20ミリ秒です。消音下の音声データの不足は11,481回でした。ウインドウを開かずに、他の検証と並行して画面を保存しているため、単独実行時の性能比較には使えません。

Natureの21.76秒付近が白くなる場面は、個別の再生で描画内容を確認しました。ベンチマークは画面全体に2枚の三角形を描き、頂点色と既存の色を加算します。21.75秒付近でRGB各成分に238を加え、4回後に254まで上げてから視点が切り替わります。画面全体の輝度だけでは描画の失敗を判定できない例です。

### RS-GPU 0.8.42のダブルバッファ

Windows 2000 SP4と通常版でBuild 330の全17項目を完走し、3,415点を記録しました。2 CPU、倍率96、86音源、1024×768、32ビット、Hardware T&L、Z24、圧縮テクスチャ、ダブルバッファ、AAなしです。
ゲストの結果画面と計時ログを照合し、各項目の本編中に一枚ずつ表示例を確認しました。全画素と実機の比較はまだです。

本編で描いた16,697枚のうち、Metalに送った16,620枚はすべて完了しました。次の画像に置き換わって送られなかった77枚の内訳はHigh Polygon 1が73枚、Natureが2枚、Pixel ShaderとAdvanced Pixel Shaderが各1枚です。拒否、再実行、送信失敗、完了待ちは0件でした。
Car Chase Highの最長間隔は6.74秒で、CPUスレッド時間が6.00秒、GPU実行時間の合計が21.4ミリ秒でした。通常速度区間の消音試験で音声バッファ不足は8,830件です。ほかの検証と並行して画面を保存したため、各版の数値は速度の優劣を判定する目的には使えません。

### RS-GPU 0.8.45 と葉の輪郭の修正

[索引付き描画でアルファテストの入力を揃えた版](../../Sources/NP2Core/rs/voodoo2/mesh_alpha_metal8.h)で、0.8.42 と同じ条件の 17 項目を完走しました。
総合点は 3,403 点、Nature は Windows の計測で 61.2 fps、Mac に届いたフレームの間隔から求めた平均は 60.41 fps です。
各項目の本編中から代表画像を 1 枚ずつ選び、結果画面とログの順序も照合しました。実機との全画素比較はまだです。

本編の 17,324 枚のうち、Metal に送った 17,249 枚はすべて表示処理を完了しました。
送信前に次の画像に置き換わったのは High Polygon 1 で 68 枚、Nature で 3 枚、Pixel Shader と Point Sprites で各 2 枚です。
描画拒否と再実行はありませんでした。モニターへの実際の表示枚数は計測していません。

Car Chase High の冒頭では 6.96 秒の間隔があり、同区間の CPU スレッド時間は 6.52 秒、GPU 実行時間の合計は 25.0 ミリ秒でした。
通常速度の消音試験で音声バッファ不足は 9,064 件です。別の Windows 複製での CPU 描画試験と一部並行したため、点数による版間の性能比較はできません。

### RS-GPU 0.8.50 の通常版

署名済み通常版で Build 330 の全 17 項目を完走しました。表示は 1024×768、32 ビット、
Z24、圧縮テクスチャ、Hardware T&L、ダブルバッファ、AA なしです。CPU は 2 個、倍率 96、Turbo、
音源は 86 に設定しました。結果画面の 3,458 点と各項目の数値を採録し、すべての項目で
本編中の画像を 1 枚ずつ確認しました。Nature は Windows で 61.4 fps、Mac で平均 60.96 fps です。

本編で描いた 17,413 枚のうち、Metal に送った 17,374 枚はすべて処理が完了しました。
次の画像に切り替わって送られなかったのは High Polygon 1 で 35 枚、Lobby Low、
Fill Rate Single、DOT3、Point Sprites で各 1 枚です。描画拒否、再実行、送信失敗は 0 件でした。
実機と全画素が一致するか、モニターに何枚表示されたかは検証していません。

Car Chase High の冒頭で画面の更新間隔が 6.56 秒まで開きました。同じ区間で
CPU スレッド時間は 5.86 秒、GPU の実行時間は合計 20.6 ミリ秒でした。
通常速度の消音試験で音声バッファ不足は 8,139 件です。

### RS-GPU 0.8.57 の通常版

署名済み通常版で Build 330 の全 17 項目を完走し、各項目の本編中の画像を確認しました。
2 CPU、倍率 96、Turbo、音源 86 で、1024×768、32 ビット、Z24、圧縮テクスチャ、
Hardware T&L、ダブルバッファ、AA なしを指定しました。

最初の測定は 3,888 点でした。デスクトップも同じ画面モードだったため、最後のモード復帰を
記録できませんでした。そこで `--desktop-16-fd 13800` でデスクトップだけを 16 ビットにして
測り直しました。結果画面で本編の 32 ビット設定と 3,921 点を確認し、
[測定の検査](../../Scripts/check-rs-win2000-samples)で全項目と終了時のモード復帰を確認しました。

再測定で本編の 19,296 枚のうち、Metal に送った 19,182 枚はすべて処理を完了しました。
描画拒否、再実行、送信失敗は 0 件です。送信前に次の画像に切り替わった 114 枚のうち、
Environment Bump Mapping が 78 枚、DOT3 が 25 枚です。モニターへの表示は計測していません。

Car Chase High はゲストで 8.5 fps、Mac での平均更新は 6.4 fps でした。
冒頭の更新間隔は最長 6.63 秒で、この間に CPU スレッドが 5.80 秒、GPU が合計 22.8 ミリ秒を
使っています。通常速度での消音試験で音声バッファ不足が 6,865 回ありました。
音声の破棄は Lobby High で 2,358 フレーム、Nature で 2,250 フレームです。
どちらの計測区間も音声のピークは 0 でした。

#### RS-GPU 0.8.59 で再測定した 3DMark2001 SE

上と同じ Windows 2000 SP4 の検証用複製と通常版の組み合わせで、Build 330 の全 17 項目と
終了時のモード復帰を 2 回確認しました。2 CPU、倍率 96、Turbo、86 音源、1024×768、
32 ビット、Hardware T&L、D24S8、圧縮テクスチャ、ダブルバッファ、AA なしです。

| 本体 | 総合点 | 本編の描画 | Metal に送信 / 完了 | 送信前の切り替え | Car Chase High の最長間隔 |
| --- | ---: | ---: | ---: | ---: | ---: |
| `27049a9d` | 3,864 | 19,531 | 19,144 / 19,144 | 387 | 6.81 秒 |
| `9f1c34f1` | 3,862 | 19,175 | 19,049 / 19,049 | 126 | 6.95 秒 |

どちらも描画拒否、再実行、送信失敗、計測終了時の未処理は 0 件です。送信前の切り替えは、
前者では High Polygon 1 が 191 枚、Environment Bump Mapping が 187 枚でした。
後者では順に 11 枚と 101 枚です。後者の Environment Bump Mapping で新しい画像が届いた時刻に
120 Hz の等間隔の表示時刻を重ね、開始位置を 1 周期内で 100 通りに変えると、
次の表示までに置き換わる画像は 86〜99 枚です。実際のモニターへの表示時刻は未計測です。

後者の Car Chase High はゲストで 7.8 fps、Mac の平均更新は 5.88 fps でした。最長間隔の間に
CPU スレッドは 6.46 秒、GPU は合計 33.4 ms を使いました。通常速度での消音試験で
音声バッファ不足は順に 7,920 回、6,857 回、音声の破棄はともに 0 フレームです。
各 1 回の測定で、最初の実行中は別の検証も行っています。点差だけで性能の変化は判断できません。

#### 0.8.63 での暗転の長さ

`45762595` に [暗転の記録](../../Scripts/test-rs-app-win2000)を追加した通常版で、
Windows 2000 SP4、96 倍、2 CPU、Turbo、86 音源、消音、ウインドウを開かない条件で測りました。
Build 330、32 ビット、Hardware T&L、Z24、ダブルバッファ、AA なしの全 17 項目で
3,791 点でした。本編の描画 18,679 枚のうち 33 枚は送信前に新しい画像に置き換わり、
Metal に送った 18,646 枚はすべて完了しました。描画拒否と再実行は 0 件です。

Car Chase High の開始時に **10.869 秒** 連続で全画素が黒の画像が届きました。
このうち、計測対象の最初と最後の描画時刻の間に入る部分は **8.784 秒** です。
最長の更新間隔は 6.794 秒で、CPU スレッドが 6.266 秒、GPU が合計 29.9 ms を使いました。
この時間は暗転に含まれます。Mac が受け取った画像の記録で、物理モニター上の表示時間や
黒い画像の意図までは判定できません。起動から結果画面までの通常速度の区間で音声バッファ不足が
9,208 回ありました。該当する 215 区間はすべて音声出力のピークが 0 で、破棄は 0 フレームです。
別の検証と並行した 1 回の結果です。

#### 0.8.66 での全 17 項目と水面のフェード

署名済み通常版で Windows 2000 SP4、96 倍、2 CPU、Turbo、86 音源、消音、
ウインドウを開かない条件で測りました。Build 330、1024×768、32 ビット、Hardware T&L、
Z24、圧縮テクスチャ、ダブルバッファ、AA なしです。各項目の画像と結果画面を確認しました。
第 2 版はデスクトップだけ 16 ビットにし、本編の 32 ビットから元の表示に戻ることも確認しました。

| Mac 側 | 総合点 | 本編の描画 | Metal に送信 / 完了 | 送信前の置き換え | Car Chase High の暗転（本編内） |
| --- | ---: | ---: | ---: | ---: | ---: |
| 初版 `c0f2f84f` | 3,777 | 22,875 | 22,513 / 22,513 | 362 | 10.945 秒（8.913 秒） |
| 第 2 版 `5b374561` | 3,865 | 23,085 | 22,956 / 22,956 | 129 | 10.394 秒（8.382 秒） |

描画の拒否と再実行は 0 件でした。第 2 版の Car Chase High の最長更新間隔は 6.440 秒で、
その間の CPU スレッド時間は 5.623 秒、GPU の実行は合計 29.4 ms です。
通常速度の区間で音声バッファ不足は順に 54,030 回、49,955 回、音声の破棄は 0、
2,242 フレームでした。該当した 515 区間と 468 区間はすべてピークが 0 でした。
異なる作業を並行した各 1 回の結果で、点数や時間の差を変更の効果とは判断できません。

| Advanced Pixel Shader | 3DMark の表示 | Mac の平均 | ゲストの経過 | Mac の経過 |
| --- | ---: | ---: | ---: | ---: |
| 初版 | 269.8 fps | 29.82 fps | 16.94 秒 | 153.77 秒 |
| 第 2 版 | 280.5 fps | 32.68 fps | 16.96 秒 | 145.86 秒 |

水面の途中で、ゲストの経過約 5.5 秒と 11 秒に短い暗転があります。
0.8.67 の検証用コアで同じ項目を単独実行し、最後の描画命令とページの色を照合しました。
全 6,952 枚のうち、開始時 2 枚と途中の 7 枚ずつの計 16 枚は、画面全体を覆う 2 三角形の
頂点色が黒で、入力色に描画先の色を掛けていました。RGB 全画素が 0 だったのはこの 16 枚だけです。
途中の 2 区間の前後は頂点の RGB 各成分が 4 → 0 → 4 と変化します。
このフェードと、描画が届かないために同じ画像が残る時間は分けて計測します。

### 0.8.67 の通常版と Car Chase High の暗転

Build 330 の全 17 項目と結果画面を確認しました。Windows 2000 SP4、2 CPU、
96 倍、Turbo、86 音源、消音、ウインドウを開かない通常版で測りました。
本編は 1024×768、32 ビット、ハードウェア T&L、Z24、圧縮テクスチャ、
ダブルバッファ、AA なしです。初版は 16 ビットのデスクトップから開始し、
第 2 版は起動用セットと同じ 32 ビットのデスクトップから開始しました。
後者は色数が切り替わらないため、終了を結果画面と 17 項目の各数値で確認しました。

| Mac 側 | 総合点 | 本編の描画 | Metal に送信 / 完了 | 送信前の置き換え | Car Chase High の暗転（本編内） |
| --- | ---: | ---: | ---: | ---: | ---: |
| 初版 `f06d813a` | 3,870 | 22,816 | 22,660 / 22,660 | 156 | 9.790 秒（7.952 秒） |
| 第 2 版 `b948e386` | 3,801 | 22,491 | 22,394 / 22,394 | 97 | 11.173 秒（9.081 秒） |

両方とも拒否、再実行、送信後の失敗は 0 件でした。音声バッファ不足は通常速度の区間で
50,684 回と 52,804 回、破棄はどちらも 0 でした。記録した不足の 475 区間と 477 区間は
すべて音声のピークが 0 です。別のビルドや描画試験も並行した各 1 回の結果です。

| Advanced Pixel Shader | 3DMark の表示 | Mac の平均 | ゲストの経過 | Mac の経過 |
| --- | ---: | ---: | ---: | ---: |
| 初版 | 268.1 fps | 30.03 fps | 16.94 秒 | 151.74 秒 |
| 第 2 版 | 266.1 fps | 28.93 fps | 16.94 秒 | 156.35 秒 |

Car Chase High の最長更新間隔は順に 6.150 秒と 7.034 秒、同じ区間の CPU スレッド時間は
5.398 秒と 6.725 秒、GPU の処理は合計 25.8 ms と 28.7 ms です。
別の単独試験で、実際のページの全画素と各ページに対する最後の描画を調べました。
437〜440 回目の表示では全画面を覆う 2 三角形が黒で、ブレンド係数は
`DESTCOLOR` と `ZERO` です。RGB が 0 以外の画素は 0 でした。
続く 2 回は頂点の RGB 各成分が 40、111 と増え、黒以外の画素が 770,725、
784,094 と増えます。黒を指定するフェードに、次の描画までの待ち時間が重なります。

第 2 版では同次座標の交点をクリップ面に近い側から求めます。
記録した 16 組、計 2,935,724 プリミティブを CPU と Metal で再描画すると、
24 ビット深度の差が 1 を超えた画素は 162 から 104 に、最大差は 4 から 3 に減りました。
残る 104 画素のうち 103 画素は水面です。RGB のいずれかの差が 1 を超えた画素は
前後とも 6 画素、最大差 10、ステンシルの差は 0 です。比較した範囲に限った結果です。

#### 0.8.67 の水面と複数パスの深度

Mac 側で、インデックス付きの三角形をクリップした後の座標を 1/256 画素単位で
そろえます。ピクセル中心での D24 を固定機能とシェーダーで共用します。
`ps_1_4` は元の三頂点の重みを切断面まで引き継ぎ、二段目で参照する座標も
同じ三角形から求めます。ゲストのドライバは変更していません。

第 2 版と同じ 16 組について、CPU の再描画と Metal の結果を画素ごとに比較しました。
水面 3 組はその内数です。RGB は 3 成分のうち最大の絶対差で数えます。

| 対象 | D24 が違う | D24 の差が 1 を超える | RGB が違う | RGB の差が 1 を超える |
| --- | ---: | ---: | ---: | ---: |
| 全 16 組、第 2 版 | 30,864 | 104 | 48,573 | 6 |
| 全 16 組、修正後 | 1 | 1 | 47,457 | 0 |
| 水面 3 組、第 2 版 | 30,863 | 103 | 1,194 | 6 |
| 水面 3 組、修正後 | 0 | 0 | 78 | 0 |

残る深度差は隣接する三角形の境界の 1 画素で、差は 3 です。ステンシルは全組一致しました。
水面 3 組の最初の描画だけを、頂点キャッシュの有無を交互に切り替えて各 8 回の
予備実行と各 65 回の測定で比較しました。GPU 時間の中央値は順に
2.148 → 2.408 ms、2.090 → 2.296 ms、2.209 → 2.413 ms でした。
画面全体の所要時間や他の GPU での性能はこの値からは分かりません。

`Scripts/test-rs-xpdm --check --verify-metal` では、向きを交互に変えた 64 本の三角形を
画面端で切り、6 番目の座標 `t5` からテクスチャを読みます。通常描画と Metal 失敗時の
CPU 再描画で、21,696 画素を含むバッファ全体の一致を確認します。
頂点キャッシュを無効にした場合と、456 回の描画が 16 MiB の上限を超える場合は、
一部のパスだけが違う深度を使わないよう、まとめて通常の補間に戻します。
この 2 条件では対象画素が抜けずに描画されることを確認します。

#### 0.8.67 第 3 版の通常版での確認

`99da440d` の署名済みアプリで、第 2 版と同じ 32 ビットデスクトップから
3DMark2001 SE Build 330 を実行しました。全 17 項目の実行中の画面と
Windows が表示した数値を照合し、総合点は 3,864 点でした。
本編で描いた 22,487 枚のうち 97 枚は送信前に次の画像に置き換わり、
Metal に送った 22,390 枚はすべて完了しました。描画の拒否と再実行は 0 件でした。

| 本編 | ゲストの表示 | Mac 側の平均更新 | ゲストの経過 | Mac の経過 |
| --- | ---: | ---: | ---: | ---: |
| Car Chase High | 8.0 fps | 6.01 fps | 34.88 秒 | 34.76 秒 |
| Nature | 60.4 fps | 57.17 fps | 53.01 秒 | 55.96 秒 |
| Pixel Shader | 67.7 fps | 67.77 fps | 12.02 秒 | 12.00 秒 |
| Advanced Pixel Shader | 264.6 fps | 27.43 fps | 16.96 秒 | 163.92 秒 |

Car Chase High の全黒の区間は切り替えを含めて 11.020 秒、本編と重なった時間は
8.910 秒でした。最長の更新間隔は 6.921 秒、同じ区間の CPU スレッド時間は
6.299 秒、GPU の合計は 26.2 ms です。通常速度で音声バッファの不足は 53,652 回、
破棄は 0 でした。記録した全 484 区間で音声のピークは 0 でした。
同じ Mac で別の試験やビルドを並行した 1 回の記録で、ウインドウを開かず消音しています。

#### 0.8.72 と画面端の補間修正後の通常版

署名済みの `0dee00cc` と RS-GPU 0.8.72 で、上記と同じ条件の
3DMark2001 SE Build 330 を実行しました。全 17 項目でテスト中の画面を確認し、
結果の一覧と照合しました。総合点は 3,720 でした。
本編の 22,258 枚のうち 45 枚は送信前に新しい画像に置き換わりました。
Metal に送った 22,213 枚はすべて完了し、描画拒否と再実行は 0 件でした。

| 本編 | ゲストの表示 | Mac 側の平均更新 | ゲストの経過 | Mac の経過 |
| --- | ---: | ---: | ---: | ---: |
| Car Chase High | 7.4 fps | 5.43 fps | 35.15 秒 | 35.72 秒 |
| Nature | 59.1 fps | 53.23 fps | 53.02 秒 | 58.86 秒 |
| Pixel Shader | 71.0 fps | 71.51 fps | 12.00 秒 | 11.91 秒 |
| Advanced Pixel Shader | 266.2 fps | 28.48 fps | 16.94 秒 | 158.82 秒 |

Car Chase High で全黒が 11.530 秒続き、このうち 9.452 秒が本編と重なりました。
最長の更新間隔は 7.404 秒、同じ区間の CPU スレッド時間は 7.305 秒、
GPU 処理は計 27.8 ms でした。Advanced Pixel Shader では
ゲストの表示と実時間当たりの更新が大きく異なります。

ウインドウを開かず消音して計測しました。音声の不足は 44,435 回、破棄は
28,142 フレームで、問題を記録した 535 区間はすべてピークが 0 でした。
後半に低優先度でファイルの圧縮と短いビルドを行っています。
修正前のアプリ `bb675e7c` と同じドライバでは 3,798 点でした。
それぞれ 1 回の計測で、バックグラウンドの負荷も異なるため、点差から速度の変化は判断できません。

#### 0.8.72 の水面で視点をまたぐ三角形

Advanced Pixel Shader の冒頭では、44 回の描画命令に約 2 万面が含まれます。
このうち 38 面の[頂点色](rs-gpu.md#視点の後ろを通る三角形)を保つために
Metal の完了を途中で待ち、CPU でその面を描いていました。色を小数のまま
Metal に渡す試作版で、これらの面も前後の三角形と一緒に描けました。

同じ保存地点で変更前、試作版、試作版、変更前の順に計測しました。
冒頭 4 画面を除く 44 画面の平均処理時間は順に 61.03、21.66、22.20、60.59 ms でした。
この間に Windows の時計が進む時間も 1 画面あたり 2.27、12.85、12.85、2.65 ms と変わります。
描画ごとに計測を入れた検証用コアの数値で、通常版のフレームレートとは区別してください。

別の実行で、対象の三角形を含む最初の 12 組と、その後 103 組ごとの描画を抽出しました。
描画直前の色と深度を複製して CPU でも描き、計 46 組の 14,085,806 画素で
RGB、アルファ、深度、ステンシルが一致しました。

#### 水面の反射に使う描画範囲

左右の反射像を作る 1,024×512 の画像では、索引付きのメッシュと投影済みの三角形が
交互に現れます。左右で描画範囲を変えるたびに処理を止めていました。
[命令ごとに範囲を指定](rs-gpu.md#描画範囲を切り替える場合)すると、反射像は
12 回から 1 回、画面全体は 13 回から 2 回の送信で描けました。

- 冒頭の同じ 44 画面を検証用コアで計測しました。変更前、変更後、変更後、変更前の
  順に 24.02、15.35、16.87、24.45 ms でした。
- 反射用の描画を含めて 29 組、18,612,224 画素を CPU と比較すると、
  RGB の差は 190 画素にあり、2 階調以上が 4 画素、最大 13 階調でした。
  アルファ、深度、ステンシルは一致しました。
- 別途、反射像に差が出た 3 組を保存し、各 26 命令を同じ入力で再生しました。
  変更前の 12 分割と一括送信で Metal の色と深度は全画素が一致しました。
  3 組とも変更前から CPU と 2 階調以上異なる画素が 2 個ずつあります。
  いずれも右側の反射像に 2,048×2,048 の DXT5 画像を貼るときに生じました。

#### 反射像のテクスチャの縮小段

上の 3 組で縮小段ごとに白と黒を交互に置くと、差が出たのと同じ画素で
CPU と Metal が別の段を選びました。隣の画素との差を求める前に、
テクスチャ座標をそれぞれ丸めていたためです。

索引付きの頂点プログラムで D24 の頂点を保存している場合、ピクセルシェーダー
1.0～1.3 で最も近い縮小段を使う入力を、命令ごとに選びます。該当する
画像は、深度と共通の三角形から読み取り位置と勾配を求めます。
立体テクスチャ、射影に除算が必要な入力、専用経路を使う DXT5 の処理は従来どおりです。

- 保存していた 3 組は元の DXT5 でも色と深度が一致しました。段を選ぶ勾配だけ
  直すと最大 1 階調の色差が残り、読み取り位置も揃えると差が消えました。
- Windows 2000 上で Advanced Pixel Shader を実行し、28 組、18,087,936 画素を
  照合しました。RGB、アルファ、深度、ステンシルに差はありませんでした。
  ほかの 22 組、17,301,504 画素でも従来の一致を維持しました。
- 反射像 3 組の命令を修正前後で交互に再生しました。各 1,512 回の GPU 時間の
  中央値は 1.27 ms から 1.39 ms になりました。これは反射像だけの処理時間です。
- 自動試験では 30 画素に対して 42 個と 43 個のテクセルを割り当て、
  境界の両側を確認します。赤で縮小段、緑と青の縞でフィルタ後の色を検査します。
  4 入力それぞれで頂点の順序、遠近、手前と奥の切り取り、失敗後の CPU 再実行を試します。

#### 0.8.73 と反射像の修正後の通常版

署名済みの `effd6e68` と RS-GPU 0.8.73 で 3DMark2001 SE Build 330 の
全 17 項目を完走し、各場面の画像と結果の一覧を確認しました。総合は 3,709 点でした。
前回と同じ 1024×768、32 ビット、Hardware T&L、Z24、圧縮テクスチャ、
ダブルバッファ、AA なし、2 CPU、倍率 96、Turbo、86 音源です。

| 本編 | ゲストの表示 | Mac 側の平均更新 | ゲストの経過 | Mac の経過 |
| --- | ---: | ---: | ---: | ---: |
| Car Chase High | 7.6 fps | 5.70 fps | 35.03 秒 | 35.25 秒 |
| Nature | 59.6 fps | 51.25 fps | 53.04 秒 | 61.66 秒 |
| Pixel Shader | 67.7 fps | 67.97 fps | 12.00 秒 | 11.95 秒 |
| Advanced Pixel Shader | 88.6 fps | 61.66 fps | 16.93 秒 | 24.42 秒 |

Advanced Pixel Shader では前回とほぼ同じゲスト時間で 4,525 枚から 1,507 枚に減り、
Mac 上での所要時間も 158.82 秒から 24.42 秒に短縮しました。
1 枚ごとに Windows の時計が進む量が変わるため、ゲストの表示値と Mac の実時間で
増減が逆になりました。Mac での更新間隔の 95 パーセンタイルは 56.02 ms から
19.86 ms に短縮しました。どちらもほかの作業と並行した 1 回の測定です。

本編の 19,033 枚中、提出前に新しい画像に置き換わったのは High Polygon 8 で 1 枚、
Environment Bump Mapping で 7 枚、DOT3 で 2 枚、Point Sprites で 1 枚です。
Metal に提出した 19,022 枚はすべて完了し、描画拒否と再実行は 0 件でした。
ウインドウを開かず消音して測定しました。音声バッファの不足は 21,284 回、破棄は
0 フレームで、音声の問題を記録した 441 区間はすべてピークが 0 でした。

Car Chase High では全黒が最長 11.315 秒続き、このうち 9.173 秒が本編と重なりました。
最長の更新間隔は 7.115 秒、同じ区間の CPU スレッド時間は 6.821 秒、
GPU の処理時間は計 30.7 ms でした。

#### クリップ境界を修正した通常版

署名済みの `0b61103c` と同じ 0.8.73 のドライバで全 17 項目を再実行し、
本編の画像と結果画面を確認しました。設定は前回と同じで、総合は 3,729 点でした。
別の試験を並行した各 1 回の測定なので、20 点の差から速度の向上は判断できません。

本編の 18,958 枚のうち、Dragothic Low で 2 枚、Environment Bump Mapping で
20 枚が提出前に次の画像に置き換わりました。提出した 18,936 枚はすべて完了し、
描画拒否と再実行は 0 件でした。消音中の不足は 32,788 回、破棄は 22,168 フレームで、
該当する 427 区間の音声のピークはすべて 0 でした。

項目の切り替えを含む全黒は 36 区間、計 29.674 秒でした。Car Chase High の前後に
最長 11.369 秒の暗転があり、9.230 秒が本編と重なりました。更新間隔が最も長い
7.198 秒のうち CPU スレッドの実行時間は 6.970 秒、GPU の処理時間は計 31.2 ms
でした。全黒の時間とフレーム間隔には差があります。新しい画像を受け取っても
その画像の全画素が黒いときには、引き続き暗転として数えます。

#### RS-GPU 0.8.77 の通常版

署名済みの `2257556c` と 0.8.77 で Build 330 の全 17 項目を完了し、
各項目の実行中と結果画面を画像で確認しました。総合は 3,726 点です。
前回と同様に 1024×768、32 ビット、Hardware T&L、Z24、圧縮テクスチャ、
ダブルバッファ、AA なし、2 CPU、倍率 96、Turbo、86 音源で測りました。
前回とは並行作業の負荷や画像の記録回数が異なるため、点差から速度の変化は判断できません。

本編で描いた 19,241 枚中、Metal へ送った 19,090 枚はすべて完了し、
拒否と再実行は 0 件でした。送信前に次の画像に置き換わった 151 枚のうち、
115 枚は Environment Bump Mapping、16 枚は DOT3 でした。
ウインドウを開かず消音した試験で、モニターでの表示時刻は測っていません。
音声の不足は 29,842 回、破棄は 0 フレームで、不足があった 378 区間の音声のピークはすべて 0 でした。

項目の移行を含む全黒は 36 区間、計 29.291 秒でした。Car Chase High の冒頭は
最長 11.284 秒で、このうち 9.166 秒が本編と重なりました。最長の更新間隔は
7.147 秒、同じ区間の CPU スレッド時間は 6.935 秒、GPU の処理時間は計 31.2 ms です。
Advanced Pixel Shader の本編では、Windows が示した 81.0 fps に対して
Mac の経過時間では平均 64.76 fps、更新間隔の 95 パーセンタイルは 18.98 ms でした。

#### 0.8.80 の通常版と冒頭のフェード

署名済みの `f6b5a2e4` と RS-GPU 0.8.80 で、Build 330 の 17 項目すべてで
本編の画像と各数値を確認しました。総合は 3,747 点です。前回と同じ設定で
32 ビットのデスクトップとベンチマークの画面モードが同じだったため、
終了はスコア画面と詳細画面で確認しました。

| 項目 | Windows の表示 | Mac での平均 | 更新間隔の 95 パーセンタイル | 最長間隔 |
| --- | ---: | ---: | ---: | ---: |
| Car Chase High | 7.9 fps | 6.03 fps | 250.73 ms | 6,668.45 ms |
| Environment Bump Mapping | 96.8 fps | 96.41 fps | 16.91 ms | 51.40 ms |
| DOT3 | 98.9 fps | 99.35 fps | 16.84 ms | 35.08 ms |
| Advanced Pixel Shader | 86.7 fps | 65.06 fps | 18.57 ms | 48.86 ms |

本編で描いた 19,075 枚のうち、Metal に送った 19,071 枚はすべて完了しました。
送信前に次の画像に置き換わったのは Environment Bump Mapping と DOT3 の各 2 枚です。
拒否、再実行、送信後の失敗はありませんでした。ウインドウを開かずに消音して測定し、
音声の不足は 31,615 回、破棄は 0 フレームでした。不足のあった 380 区間はすべて
音声ピークが 0 でした。点数や送信枚数は各 1 回の記録で、版間の差には実行ごとのばらつきも含まれます。

画面全体が黒かったのは項目間を含めて 36 区間、計 29.063 秒です。
最長は Car Chase High 冒頭の 10.621 秒で、本編と重なったのは 8.600 秒でした。
最長の更新間隔の間にゲストで 6.684 秒が経過し、コアは 402 フレーム進みました。
その間の CPU スレッド時間は 5.909 秒、GPU の処理時間は計 31.7 ms です。
[フェードを調べた単独試験](#0867-の通常版と-car-chase-high-の暗転)の結果も参照してください。

同じ通常版で Car Chase High だけを選び、読み込み前から 120 Hz の画面に
1024×768 のウインドウを表示しました。冒頭の全黒は 10.705 秒でした。
画面が黒くなった時点を起点に、コアでの画像の完成と Metal の表示通知を照合しました。

| 本編の先頭から | コアの描画番号 | 画像 | 描画時刻 | 表示時刻 |
| --- | ---: | --- | ---: | ---: |
| 1 枚目 | 266 | 黒 | 1.981 秒 | 2.014 秒 |
| 2 枚目 | 267 | 黒 | 8.729 秒 | 8.756 秒 |
| 3 枚目 | 268 | 黒 | 10.590 秒 | 表示なし |
| 4 枚目 | 269 | 色あり | 10.705 秒 | 10.722 秒 |

本編の 198 枚はすべて Metal で処理が完了し、表示時刻が返った 197 枚の平均は
5.60 fps でした。描画拒否と再実行は 0 件です。1 枚目から 2 枚目までの
6.747 秒間で、CPU スレッドは 5.954 秒、GPU は 34.0 ms 動いています。
消音試験で音声バッファ不足が 293 回あり、すべて音声ピーク 0 の区間でした。
結果画面には項目数が足りないため総合点を表示できない旨が出ています。

#### 0.8.80 の Software T&L での 17 項目

同じ `f6b5a2e4` の通常版で頂点処理を Software T&L に切り替えました。
Windows 2000 SP4、Build 330、1024×768、32 ビット、D24、圧縮あり、AA なし、
2 CPU、倍率 96、Turbo、86 音源、消音でウインドウを開かずに各項目を 1 回測りました。
Windows の総合は 1,031 点です。本編 6,437 枚のうち 6,435 枚を Metal で表示処理し、
すべて完了しました。DOT3 の 2 枚が提出前に置き換わり、拒否と再実行は 0 件でした。

| 項目 | Windows の表示 | Mac での平均 | 更新間隔の 95 パーセンタイル | 最長間隔 |
| --- | ---: | ---: | ---: | ---: |
| Car Chase High | 3.1 fps | 2.12 fps | 740.32 ms | 6,911.25 ms |
| High Polygon 1 | 3.5 MTriangles/s | 3.31 fps | 322.62 ms | 344.14 ms |
| High Polygon 8 | 1.4 MTriangles/s | 1.35 fps | 971.81 ms | 971.81 ms |
| Point Sprites | 3.4 MSprites/s | 1.56 fps | 649.62 ms | 655.12 ms |

Point Sprites の 69 区間では、CPU で直接描いたプリミティブが 68,182,646、
Metal の 3D 描画コマンドが 0 件でした。表示用の 70 枚は Metal に届いています。
High Polygon 1 と Point Sprites は通し測定の撮影時刻が本編外だったため、
[3 項目を選んで](rs-gpu.md#選んだ項目を別に測る)同じ設定で画像を確認しました。
上の表はすべて通し測定の数値です。

全黒は項目間を含めて 41 区間、計 36.032 秒、最長 11.246 秒でした。
Car Chase High の最長更新間隔中に CPU スレッドは 6.282 秒、GPU は 44.9 ms 動きました。
通常速度で音声の不足は 50,291 回、破棄は 3,526 音声フレームでした。
不足や破棄を記録した 659 区間の音声ピークはすべて 0 です。
