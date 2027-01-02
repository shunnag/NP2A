# Windows 2000 で OpenGL を試す

[RS の入口](README.md) · [RS-GPU の導入](rs-gpu.md) · [Windows 版 Glide](glide-windows.md)

[試験プログラム](../../Guest/Windows2000/OpenGL/probe.c) が
[MesaFX 6.2](https://github.com/sezero/MesaFX-6.2/tree/f991518038ee6181ba1c9e1df2e7c6b909bbcf25)
の WGL と OpenGL を呼び、RS の Glide 3 互換 DLL を経由して描画します。
Windows 2000 の `OPENGL32.DLL` とレジストリはそのままです。
システム全体の ICD の登録や一般の OpenGL ゲームの互換性は未検証です。

## 手元で試す

1. 画面は RS-GPU、Voodoo2 は「なし」で、Windows 2000 SP4 が終了している検証用 HDD の複製を用意します。
   [表示ドライバ](rs-gpu.md#導入手順) は 0.7.37 または 0.8.65 以降を使います。
   `/combine` には 0.7.50 または 0.8.89 以降と対応する Mac 版が必要です。
   `/large` には 0.8.101 以降と対応する Mac 版が必要です。
   `/fog` には `FOGCOORD` に対応した RS の Glide 3 DLL と表示ドライバを使います。
   `/window` は [32 ビットのデスクトップ](#ウインドウ表示)で試します。
   `/blend` には DDI 9 版 0.8.125 以降と対応する Mac 版、Glide 3 DLL、MesaFX が必要です。
   `/rgba` は [DDI 9 の 0.8.99](windows2000-dx9.md#画面を開く前に-32-ビット表示の対応を調べる)
   以降、対応する Mac 版、今回の FD を組み合わせてください。
   古い版では、画面に出ているマウスポインターが読み戻した画像に入る場合があります。
2. [llvm-mingw](windows2000-dx8.md#ドライバをビルドする) と `gcab` を用意します。
   [MesaFX のソース一式](https://codeload.github.com/sezero/MesaFX-6.2/tar.gz/f991518038ee6181ba1c9e1df2e7c6b909bbcf25)
   は展開せずに保存し、`mesa` にファイルのパスを指定します。
   ビルドはローカルだけで完結します。
3. 空の作業フォルダーを `work` に指定して次を実行します。

```sh
Scripts/build-rs-mesafx --llvm-mingw "$llvm" --mesa "$mesa" --output "$work/rs-gl.hdm"
```

4. 作った FD を A ドライブに入れ、ゲストで `A:\RSGL.EXE` を起動します。
   640×480、800×600、1024×768 の順に全画面で描画します。
   最後に青い背景の上に、左上から時計回りに水色・黄色・緑・赤の四角形が並びます。
   Enter でデスクトップに戻ると結果が表示されます。
   正常時の読み戻しは `0 / 42488064 differ` です。

`RSGL.EXE` は同じ FD の `GLIDE3X.DLL` を先に読み込み、
[Windows の SetupAPI](https://learn.microsoft.com/en-us/windows/win32/api/setupapi/nf-setupapi-setupdecompressorcopyfilea)
で MSZIP 形式の `MESA.CAB` を一時ファイルに展開します。画面ごとに
WGL コンテキストを作り直し、最後に DLL を解放して一時ファイルを消します。
試験中は FD を入れたままにしてください。ソースに含まれる外部のバイナリは使いません。
生成した FD は手元での検証専用です。ライセンスと出典は FD の `MESA.HTM`、
`NOTICE.TXT` と元のソースを参照してください。

## 照合するもの

各解像度で 27 回、表示を切り替える前に
[`glReadPixels`](https://learn.microsoft.com/en-us/windows/win32/opengl/glreadpixels) で
背面全体を読み、RGB565 に戻して座標から計算した値と一画素ずつ比べます。
色の順序、三角形の辺、深度、繰り返しテクスチャと部分更新、アルファテストと
ブレンド、シザー、行列の変換と透視投影、頂点配列、インデックス描画、
色成分を限定したクリアを含みます。Windows のカーソルを表示して試し、
最後の表示時だけ隠します。

[ビルドスクリプト](../../Scripts/build-rs-mesafx) は SHA-256
`2436cdd2bf197aa660d683c05ab7abf66f9459518480c0e0a05f44513036c5be`
のアーカイブだけを展開します。146 個の C ファイルをコンパイルし、公開関数の
一覧にある 931 個の名前、Glide 3 のインポート 64 個と呼び出し規約を確認します。
関数名の検査だけで各関数の動作までは保証できません。
古い MSVCRT 用の[互換コード](../../Guest/Windows2000/OpenGL/runtime.c)をリンクし、
一時フォルダー内のソースに次の調整を加えます。

- `fxapi.c` では、呼び出し元が解放した DLL をプロセス終了時に再度呼ばないようにします。
  試験プログラムが毎回 `wglDeleteContext` を呼びます。
- `fxddspan.c` では、画素行を上下反転する式 `height - 1 - y` と、範囲の端を
  上下反転する式 `height - y` を使い分けます。
  修正前は 640×480 の左上 320×240 の赤成分だけを書き換えると、最下行の
  320 画素が青のままでした。下端 1 行だけの矩形と、画面の途中にある矩形も検査します。

## ウインドウ表示

Windows 2000 のデスクトップを 1024×768、32 ビットに設定し、
RS-GPU の DDI 9 版 0.8.127 以降と同じ版の Glide 3 DLL を使います。
上の手順で作った FD から `A:\RSGL.EXE /window` を実行してください。

[MesaFX の WGL](https://github.com/sezero/MesaFX-6.2/blob/f991518038ee6181ba1c9e1df2e7c6b909bbcf25/src/mesa/drivers/glide/fxwgl.c#L304-L315)
が、枠付きウインドウで `MESA_GLX_FX=w` を読むと、Glide 3 に
[`GR_RESOLUTION_NONE`](glide-windows.md#glide-3-のウインドウ表示) を渡します。
この環境変数は試験プログラム内だけで設定します。

384×224、512×320、640×400 の順にダブルバッファのウインドウを開きます。
各 6 回、RGBA の全画素と 4 点の深度・ステンシルを照合して表示します。
最後のウインドウで Enter を押すと、合格時は `0 / 3035208 differ` と表示されます。
内訳は 3,035,136 画素と 72 組の深度・ステンシルです。Mac 側の
`--glide-mesafx-window` は最後のクライアント領域 256,000 画素も照合します。
デスクトップへの転送に Blt を使うので、全画面用の `--flips` と
`--gpu-log` は付けずに実行してください。

## 同じ OpenGL アプリで Windows 標準と MesaFX を比べる

[RSWGL.EXE](../../Guest/Windows2000/OpenGL/application.c) は、通常の GDI のピクセル形式、
`SwapBuffers`、OpenGL 1.1、GLU の透視投影を使う小さな Windows プログラムです。
32 ビットの 1024×768 で試します。先に用意した llvm-mingw と MesaFX の圧縮ファイルから、
検証用の新しいフォルダに 2 組を作ります。

```sh
Scripts/build-rs-mesafx --llvm-mingw "$llvm" --mesa "$mesa" --wgl-tests "$work/WGL"
cmp "$work/WGL/SYSTEM/RSWGL.EXE" "$work/WGL/MESA/RSWGL.EXE"
```

`WGL` フォルダごと検証用の Windows 2000 にコピーします。
標準版は `SYSTEM\RSWGL.EXE`、MesaFX は `MESA\RUN.CMD` を起動します。
後者はこのコマンドの中だけで `MESA_GLX_FX=w` を設定し、同じ場所の DLL を使います。
Windows のシステムフォルダに DLL を上書きしたり、ICD を登録したりする必要はありません。
ダイアログで実際のレンダラー名を確認します。

| 引数 | 確認する動作 |
| --- | --- |
| なし | 320×240 のままコンテキストを外し、同じスレッドで再び割り当てます。 |
| `/resize` | 割り当てを外した間にウインドウを 640×480 に広げます。 |
| `/desktop` | 1280×960 を要求して枠付きで始め、割り当てたままデスクトップと同じ 1024×768 の枠なし表示に変えます。 |
| `/edge` | 初めから枠なしの 1280×1024 を作り、デスクトップからはみ出す四隅も読み戻してから、1024×768 に縮めます。 |

最初は左が赤、次は緑です。中央に 4 色のテクスチャがあり、その外側に白い線が残ります。
各回で背面と前面を読み戻し、表示先は GDI の `GetPixel` でも検査します。
表示範囲を広げても、左下の 320×240 の外側は黒のままです。以前の実装では、
2 回目も以前の寸法で描き、表示だけが 2 倍に引き伸ばされていました。
このとき OpenGL の読み戻しは一致しても、GDI は 11 点で不一致でした。

Mac 側でも、同じ起動の 1 枚目と 2 枚目のスクリーンショットを等倍で保存し、
[照合用スクリプト](../../Scripts/check-rs-wgl) に渡せます。通常表示は `--mode normal`、
ウインドウ拡大は次の例、`/desktop` と `/edge` の全画面化後は `--mode desktop` を使います。照合範囲は各回 54,096 画素と線の 944 点です。
整数座標上の線だけは隣接するどちらの側に引いたかを区別しません。

```sh
Scripts/check-rs-wgl first.png second.png --mode resize
```

Windows 2000 SP4 の GDI Generic 1.1 では、テクスチャの明るい成分が 255 から 254 に
変わりました。各回の 6,400 画素すべてに現れ、通常の照合は失敗します。
`--texture-254` は、この変換を指定したときだけテクスチャ部分の期待値を 254 にします。
別スレッドの未割り当て状態での解放と、解放後の再解放にも戻り値の差がありました
（`binding 41000`、現在の DC とコンテキストはいずれも空）。どちらも合格扱いにしません。

### MesaFX と Glide 3 の変更点

- [wglMakeCurrent](https://learn.microsoft.com/en-us/windows/win32/api/wingdi/nf-wingdi-wglmakecurrent)
  で解放したときは保留中の描画を送り、Glide の状態を保存し、現在の DC とコンテキストを外します。
  再び割り当てるまでスワップを受け付けません。描画デバイスを作ったスレッドだけで使います。
  他スレッドはそのスレッドの割り当てを参照したり、取り消したりできません。
  複数コンテキストの同時使用、共有、スレッド間の移動は未対応です。
- 再割り当てやビューポート変更時は、クライアント領域と実際の描画領域を突き合わせます。
  大きさが変わった場合は、対になる Glide 3 DLL の内部拡張 `grNP2AResizeWindow` を呼び出し、
  Direct3D 8 のリセットが成功してから Mesa の寸法とクリップ範囲を更新します。
  最小化中に幅や高さが 0 になったときは、前の領域を残して復帰後に再確認します。
  Glide 2.1 と 2.x の公開インターフェースは変わりません。
- `/desktop` と `/edge` には DDI 9 版 **RS-GPU 0.8.134** 以降と対応するホストが必要です。
  Windows 2000 SP4 の 1024×768 では、最初の枠付きウインドウのクライアント領域は
  1030×755 でした。0.8.133 は表示幅を超えるためコンテキストを作れませんでした。
  色の上限だけを広げても、深度面の検査が先に失敗しました。
  0.8.134 は色と深度の検査に同じ寸法の条件を使います。各面のピッチ、メモリ範囲、
  重なりを引き続き検査します。1030 画素の 32 ビット深度面では、試験で
  1 行 4,128 バイトを受け付け、4,096 バイトを拒否しました。
- 変更対象は、ホストから大きな描画先の対応が通知され、ビデオメモリに独立して
  確保した非マルチサンプルの XRGB ウインドウ描画先です。初期化時に許可する上限と
  Glide 3 の転送バッファはともに 1280×1024 です。フリップ用の面、RGB565、
  旧ホストの制限、デスクトップの解像度は変えていません。

### 画面外とサイズ変更後の検査

`/edge` では、四隅に 4×4 ずつ別の色を書き込み、黒い隣接部を含めて
5×5 を 4 か所、計 100 画素読み戻します。縮めた後に `glViewport` を呼び、
変更前に作ったディスプレイリストとテクスチャを続けて使います。

1 CPU の通常版（ビルド 20、Windows 2000 SP4）で、MesaFX を使った `/desktop` と
`/edge` が PASS になりました。送信前の読み戻し、送信後の前面、GDI から見た画面を
照合しました。各モード 2 回ずつの Mac の表示も、明るい成分の期待値 255 のまま一致しました。
`/resize` の寸法変更前後も同様に照合しています。
これらは特定の WGL 呼び出しと描画内容を確認した結果です。複数スレッド間の共有や、
任意の OpenGL アプリへの対応を示すものではありません。

## 32 ビット表示と深度・ステンシル

`A:\RSGL.EXE /rgba` で、色の各成分 8 ビット、深度 24 ビット、ステンシル
8 ビットの表示を試せます。各解像度で、表示中の画面に直接描く場合と、
背面に描いてから切り替える場合を順に調べます。いずれも [6 種類の描画](../../Guest/Windows2000/OpenGL/check-rgba.inc)
を行います。

- 四角形の内側で深度を書き込み、ステンシル値を 1 増やします。
- 同じ深度で再び描き、深度比較に失敗した部分とステンシル比較に失敗した部分で別の演算を行います。
- 左右と上下の余白を変えた範囲で、赤とアルファ、ステンシルの下位 4 ビットを消去します。
- [WGL で関数を取得](https://learn.microsoft.com/en-us/windows/win32/api/wingdi/nf-wingdi-wglgetprocaddress)し、
  4 区画で合成後の RGBA を読み戻します。通常のアルファ合成に続いて
  [RGB とアルファに異なる演算を指定](https://registry.khronos.org/OpenGL/extensions/EXT/EXT_blend_equation_separate.txt)し、
  アルファの係数だけを変更した後、共通の係数に戻します。背景のアルファは 91、
  合成後は 4 区画で順に 89、6、91、120 です。
- RGBA8 の 2×2 テクスチャを最近傍で拡大します。
- RGB565 ではそのまま表せない 4 色の矩形と背景を表示します。

ゲストは毎回全画素の RGBA を比較し、さらに 4 点で深度とステンシルを確認します。
色 18,883,584 画素に、深度とステンシルを合わせた 144 点を加え、結果が
`0 / 18883728 differ` なら一致です。最終表示は Mac 側でも RGB を比較できます。

[ビルドスクリプト](../../Scripts/build-rs-mesafx) は元のアーカイブを保持し、
一時展開した MesaFX の WGL と画面作成処理を変更します。Glide 3 と表示ドライバが
ともに対応を返した場合だけ、従来の RGB565 の 2 形式に RGBA8 の 2 形式を加えます。
ボード名は変えず、[拡張一式を示す `PIXEXT`](glide-windows.md#glide-3-の-16-ビット画面での合成) の通知がない構成でも、
従来の個別照会で 32 ビット表示を利用できます。
[形式一覧の件数だけの照会と短い記述子のコピー](https://learn.microsoft.com/en-us/windows/win32/api/wingdi/nf-wingdi-describepixelformat)
も確認します。形式番号が範囲外なら設定を変えず、未対応の環境で
`/rgba` を指定すると `32/24/8 unavailable` と表示します。
その場合は引数なしで RGB565 を試せます。

署名済み通常版 `7e077dff` と 0.8.99 の組み合わせで、CPU と Metal の両方で
6 個のコンテキストを作成し、各 108 三角形を処理しました。ゲスト側の全比較と
Mac 側の最終表示 786,432 画素が一致し、拒否と再実行は 0 件です。
他の検証と並行した消音試験で、音声バッファ不足は CPU で 10 回、Metal で
9 回、破棄はともに 0 件でした。0.8.98 と旧 Mac 版ではそれぞれ
32 ビット非対応の表示後、従来の RGB565 の照合を最後まで行えました。

## テクスチャの鏡面反復

従来の Glide 3 DLL では `TEXMIRROR` が拡張一覧の先頭にあり、
[MesaFX の照会](https://github.com/sezero/MesaFX-6.2/blob/f991518038ee6181ba1c9e1df2e7c6b909bbcf25/src/mesa/drivers/glide/fxglidew.c#L234-L240)が名前の前後の空白も含めて探すために見落としていました。
[Glide 3 の H5 版](https://github.com/sezero/glide/blob/a07014523a3a927996ef3393e921175fdeb16592/glide3x/h5/glide3/src/diget.c#L859-L871)にならい、一覧の先頭と末尾に空白を付けました。
利用できる機能の判定は変わりません。システムの OpenGL の差し替えも不要です。

試験は [MesaFX が公開する拡張](https://github.com/sezero/MesaFX-6.2/blob/f991518038ee6181ba1c9e1df2e7c6b909bbcf25/src/mesa/drivers/glide/fxdd.c#L1911-L1913)の一覧から
[`GL_ARB_texture_mirrored_repeat`](https://registry.khronos.org/OpenGL/extensions/ARB/ARB_texture_mirrored_repeat.txt) を一語ずつ探します。
同じテクスチャを使い、[横だけ、縦だけ、両方](https://github.com/sezero/MesaFX-6.2/blob/f991518038ee6181ba1c9e1df2e7c6b909bbcf25/src/mesa/drivers/glide/fxddtex.c#L394-L416)の順に折り返した後、
通常の繰り返しに戻します。両方を折り返す場面では座標を −1 から 1 まで動かし、
負の範囲で反転することも確認します。

RS-GPU 0.8.83 と署名済み通常版 `6af0fc3e` では、CPU と Metal の両方で
各 54 画面、ゲスト内 28,325,376 画素と Mac の最終表示 786,432 画素が一致しました。
同じ DLL で Glide 3 の `/mirror`、`/palette`、`/gamma` も各 6 画面ずつ検査しました。
8 回の起動すべてで描画命令の拒否、再実行、音声のフレーム落ちは 0 件でした。
消音中の音声バッファ不足は 1 回の起動につき 10〜44 件ありました。

## 2 枚のテクスチャで別々のパレットを使う

`GL_ARB_multitexture` と `GL_EXT_paletted_texture` を確認してから、
2 枚の 8 ビットテクスチャに同じ色番号 37 を書きます。最初は黄色とマゼンタを
乗算して赤を出し、2 枚目のパレットだけをシアンに変えると緑、次に 1 枚目だけを
マゼンタに変えると青になります。両方を解除した後、元のテクスチャに戻します。

[MesaFX の設定](https://github.com/sezero/MesaFX-6.2/blob/f991518038ee6181ba1c9e1df2e7c6b909bbcf25/src/mesa/drivers/glide/fxglidew.c#L248)
に従い、試験プロセス内で `MESA_FX_POINTCAST=1` を指定します。
Windows 2000 の MSVCRT は環境のコピーを持つため、`SetEnvironmentVariableA` だけでは
[MesaFX の読み出し](https://learn.microsoft.com/en-us/cpp/c-runtime-library/reference/getenv-wgetenv?view=msvc-170)
に反映されませんでした。最初のコンテキストを作る前に同じランタイムで
[`_putenv`](https://learn.microsoft.com/en-us/cpp/c-runtime-library/reference/putenv-wputenv?view=msvc-170)
を呼び、値も読み返します。Windows の永続設定は変えません。

同じ試験プログラムと MesaFX で、テクスチャユニットを個別に指定できない旧 Glide 3 DLL では
最初の解像度で 3 画面分（921,600 画素）が不一致でした。パレットの個別転送に対応した
DLL（`8092dcfe`）では、RS-GPU 0.8.85 の CPU と Metal で、各 63 画面の
33,046,272 画素と最後の表示 786,432 画素が一致しました。

## 2048×2048 のテクスチャと 2 枚の同時利用

`A:\RSGL.EXE /large` は [Glide 3 の拡張](glide-windows.md#glide-3-でテクスチャメモリを共有する) を使います。
RS-GPU 0.8.101 以降と、対応する Mac 版が必要です。

- RGBA8 の 512×512、2048×512、512×2048、2048×2048 を順に描き、
  各画像の中央を `glTexSubImage2D` で書き換えます。
- 2048×2048 を 2 枚使うと、合計はちょうど 32 MiB です。
  別の 1 MiB の画像を残した状態でも繰り返し、同じ画像を 2 か所に割り当てる場合も調べます。
- 両方に縮小段を付けて容量を超える試験では、片方を上書きせず MesaFX で描きます。
  拡大と縮小の両方で最近点サンプリングを試し、赤と青の取り違えも検出します。
- 最後に、通常の小さなテクスチャで描いた画面に戻ります。

MesaFX が未知のボードに適用する [2 MiB ごとの区切り](https://github.com/sezero/MesaFX-6.2/blob/f991518038ee6181ba1c9e1df2e7c6b909bbcf25/src/mesa/drivers/glide/fxtexman.c#L144-L182) を、
大きい画像に対応し TEXUMA が有効なときに外します。
`grTexMaxAddress` は配置できる最終アドレスです。`GR_MEMORY_TMU` と照合し、最後の 8 バイトまで使います。
[同時に必要な空き領域](../../Guest/Windows2000/OpenGL/texuma.inc) は転送前に調べます。
[ソフトウェア側の最近点サンプリング](https://github.com/sezero/MesaFX-6.2/blob/f991518038ee6181ba1c9e1df2e7c6b909bbcf25/src/mesa/swrast/s_texture.c#L1259-L1350) も、
パック形式に応じて各成分を取り出します。

成功した場合は 3 解像度で 126 画面、ゲスト側 66,092,544 画素が一致します。
署名済み通常版 `b9b984df`、RS-GPU 0.8.101、MesaFX と Glide 3 の
`e5d57bdf` 時点のビルドで、`--glide-mesafx-large` を CPU と Metal で
1 回ずつ実行しました。各回で 126 回の画面切り替え、ゲストの 66,092,544 画素、
Mac 側の最終画面 786,432 画素が一致しました。最終 PNG もバイト単位で同一です。
いずれも 231 個の三角形で描画拒否、再実行ともに 0 件でした。
他の試験と並行した消音中の検査です。音声バッファの不足は CPU で 196 回、
Metal で 9 回あり、単独実行時の速度や音声の評価には使いません。

0.7.50 では `GL_MAX_TEXTURE_SIZE 2048` の確認で停止するのが正常です。
引数なしの試験はそのまま実行できます。

## 32 ビットの BGRA 画像

MesaFX は `GL_RGBA` のテクスチャを `GL_BGRA`、`GL_UNSIGNED_INT_8_8_8_8_REV` で
渡されると、[拡張一覧の TEXFMT にかかわらず ARGB8888 を選びます](https://github.com/sezero/MesaFX-6.2/blob/f991518038ee6181ba1c9e1df2e7c6b909bbcf25/src/mesa/drivers/glide/fxddtex.c#L1049-L1054)。
[Glide に渡す形式](https://github.com/sezero/MesaFX-6.2/blob/f991518038ee6181ba1c9e1df2e7c6b909bbcf25/src/mesa/drivers/glide/fxddtex.c#L1161-L1162)
を受け付けない場合、OpenGL のエラーが 0 のまま、画像が出ず背景だけが残ることがありました。

各解像度で 2×2 の画像を全画面に描き、アルファ値 127、128、129、255 のうち
128 を超えた画素だけを描く場合と、右列だけを更新する場合も照合します。
同じ試験プログラムと MesaFX で `4579cde2` の Glide 3 DLL を使うと、
640×480 の最初の 24 画面で 768,000 画素が一致しませんでした。
DLL を更新した後は、3 解像度で 72 画面、37,767,168 画素が一致しました。

## RGBA8 のアルファ値を保つ

`GL_RGBA8` に `GL_RGBA`、`GL_UNSIGNED_BYTE` で渡す場合、[MesaFX は TEXFMT の有無で
ARGB8888 と ARGB4444 を切り替えます](https://github.com/sezero/MesaFX-6.2/blob/f991518038ee6181ba1c9e1df2e7c6b909bbcf25/src/mesa/drivers/glide/fxddtex.c#L1062-L1068)。
例えばアルファ 128 は上位 4 ビットにすると 8 です。8 ビットに戻すと 136 になるので、
`GL_GREATER` で 128 を超えるか調べると判定が変わります。

Windows 2000 で MesaFX と試験用 EXE を固定し、Glide 3 DLL だけを切り替えました。
拡張の公開前は最初の 640×480 で 76,800 画素が不一致でした。25 画面目の
右下で、残るはずの青（`001f`）が黄（`ffe0`）に変わりました。
`TEXFMT` を公開すると、3 解像度で 81 画面、42,488,064 画素が一致しました。
署名済み通常版 `8ce6c296` でも RS-GPU 0.8.86 の Metal と 0.7.48 の CPU の両方で
同じ結果になり、Mac 側で読み戻した 786,432 画素も一致しました。

[FXT1 を Glide 3 で使う](glide-windows.md#glide-3-で-fxt1-を使う)場合も同じ拡張を調べます。
MesaFX は [Voodoo4 以降の場合に圧縮テクスチャの拡張を公開](https://github.com/sezero/MesaFX-6.2/blob/f991518038ee6181ba1c9e1df2e7c6b909bbcf25/src/mesa/drivers/glide/fxdd.c#L1864-L1871)
するため、RS では機種名の判定に加えて転送できる形式を直接問い合わせます。

## S3TC 圧縮テクスチャ

`TEXFMT` があり、Glide 3 DLL が [DXT1、DXT3、DXT5](glide-windows.md#glide-3-で-dxt15-を使う)
すべての 4×4 ブロックに TMU の 16 バイトを確保できるとき、
`GL_ARB_texture_compression` と
[`GL_EXT_texture_compression_s3tc`](https://registry.khronos.org/OpenGL/extensions/EXT/EXT_texture_compression_s3tc.txt)
を公開します。元の MesaFX の [S3TC 処理](https://github.com/sezero/MesaFX-6.2/blob/f991518038ee6181ba1c9e1df2e7c6b909bbcf25/src/mesa/main/texcompress_s3tc.c)
では格納時の圧縮とソフトウェアでの読み取りが空でした。RS の [圧縮・展開処理](../../Guest/Windows2000/OpenGL/s3tc.h)
を組み込み、入力した圧縮データもそのまま取り出せるようにしています。
RGB や RGBA から圧縮するときは色やアルファが近似値になります。

`A:\RSGL.EXE /s3tc` は 3 解像度で各 12 画面を追加し、RGB の DXT1、RGBA の DXT1、
DXT3、DXT5 を調べます。行や列を飛ばした転送、部分更新、1×1 の画像、縮小段の自動生成、
ブロック単位と画素単位の読み戻しを含みます。次の 2 画面は Mesa のソフトウェア描画を使います。

- 幅と高さの比が 8 対 1 を超えるときは、圧縮されたバイトを引き延ばすと色が壊れます。
- DXT1 の 3 色モードで 4 番目の値は、RGB では黒、RGBA では透明な黒です。
  この値を含む RGB の画像で、黒がアルファテストから消えないことを調べます。

署名済み通常版 `8b5fc8c0` で RS-GPU 0.8.90 と 0.8.88 は Metal、0.7.50 は CPU を使いました。
いずれも 3 解像度で 117 画面、ゲストの 61,371,648 画素と Mac の最終画面
786,432 画素が一致しました。描画命令は 99 回、三角形は 213 枚で、拒否と再実行は 0 回です。

## FXT1 圧縮テクスチャ

`TEXFMT` に対応し、Glide 3 DLL が FXT1 の 4×4 画像に 16 バイトを割り当てるときは、
`GL_ARB_texture_compression` と
[`GL_3DFX_texture_compression_FXT1`](https://registry.khronos.org/OpenGL/extensions/3DFX/3DFX_texture_compression_FXT1.txt)
を公開します。横 8、縦 4 画素が 1 ブロックです。幅が 4、高さが 8 の画像は
上下 2 ブロックに分かれるため、32 バイトを使います。
[圧縮](../../Guest/Windows2000/OpenGL/mesa_fxt1.h)には MesaFX の量子化処理を使い、
右端と下端で足りない分は端の画素を繰り返します。
[展開](../../Guest/Windows2000/Glide/fxt1block.h)は Glide 3 と同じ処理です。
`glCompressedTexSubImage2DARB` で FXT1 を更新するときは、縮小段全体を指定してください。

`A:\RSGL.EXE /fxt1` では 3 解像度で各 10 画面を追加します。CHROMA、HI、
ALPHA、MIXED の圧縮データと、RGB や RGBA から圧縮する場合を検査します。
4×8、4×1、1×1、16×1 の画像、転送元の行と列の指定、圧縮したままの読み戻し、
展開後の画素の読み戻しを含みます。

署名済み通常版 `8b5fc8c0` で RS-GPU 0.8.90 と 0.8.88 は Metal、0.7.50 は CPU を使いました。
いずれも 111 画面、ゲストの 58,224,384 画素と Mac の最終画面 786,432 画素が一致しました。
描画命令は 96 回、三角形は 207 枚で、拒否と再実行は 0 回です。

## YCbCr テクスチャ

Glide 3 が `TEXFMT` を持ち、UYVY の 4×4 に 32 バイトを割り当てる場合に
[`GL_MESA_ycbcr_texture`](https://registry.khronos.org/OpenGL/extensions/MESA/MESA_ycbcr_texture.txt)
を公開します。`GL_UNSIGNED_SHORT_8_8_MESA` と同じ順序で保持し、
`GL_UNSIGNED_SHORT_8_8_REV_MESA` やバイト交換の指定に合わせて入出力します。
[MesaFX の転送処理](https://github.com/sezero/MesaFX-6.2/blob/f991518038ee6181ba1c9e1df2e7c6b909bbcf25/src/mesa/main/texstore.c)
で、バイト交換時に行や画像のバイト数だけ 16 ビットのポインタを進めていた箇所も直しました。

[縮小処理](../../Guest/Windows2000/OpenGL/ycbcr.h)では輝度、Cb、Cr を別々に平均します。
幅 1 では次の画素にあるはずの Cr を読み出せないため、RS では 128 として描きます。
幅 1 の画像や、その幅まで縮小する画像は Mesa のソフトウェア描画で扱います。

`A:\RSGL.EXE /ycbcr` では各解像度で 8 画面を追加します。行の長さと開始位置を変えた転送、
部分更新、点サンプリング、線形補間、自動縮小、異なる形式での更新が拒否されることを調べます。
[試験プログラム](../../Guest/Windows2000/OpenGL/check-ycbcr.inc)は描画結果とは別に、
`glGetTexImage` で読み戻した 16 ビット値と、出力先の直後の値も調べます。

署名済み通常版 `8c44dee5` で RS-GPU 0.8.91 と 0.8.88 は Metal、0.7.50 は CPU を使いました。
3 通りとも 105 画面、ゲストの 55,077,120 画素と Mac の最終画面 786,432 画素が
期待値と一致しました。描画命令は 87 回、三角形は 189 枚で、拒否と再実行は 0 回です。

## テクスチャと頂点の色を合成する

`A:\RSGL.EXE /combine` では [Glide 3 の COMBINE](glide-windows.md#glide-3-の色とアルファの合成)
を使います。MesaFX が [GL_ARB_texture_env_combine](https://registry.khronos.org/OpenGL/extensions/ARB/ARB_texture_env_combine.txt)
と [GL_EXT_texture_env_combine](https://registry.khronos.org/OpenGL/extensions/EXT/EXT_texture_env_combine.txt)
の両方を知らせることを確認します。この試験では、通常の 27 画面に各解像度で
20 画面を加えます。以前の組み合わせでは引数なしで起動します。

[指定した版の MesaFX](https://github.com/sezero/MesaFX-6.2/blob/f991518038ee6181ba1c9e1df2e7c6b909bbcf25/src/mesa/drivers/glide/fxsetup.h)
のままでは、符号付き加算、減算、アルファの補間などで OpenGL のエラーが
記録されないまま異なる色を返しました。最初の 640×480 で追加 16 画面のうち
10 画面、3,072,000 画素に差がありました。

[ビルドスクリプト](../../Scripts/build-rs-mesafx)が照合済みアーカイブを
一時展開し、[変換処理](../../Guest/Windows2000/OpenGL/env_combine.h)を組み込みます。
色とアルファで別々に入力と演算を選び、反転する入力、テクスチャの段、倍率を反映します。
1 段では表現できない組み合わせは Mesa のソフトウェア描画に渡します。
例えば 2 倍にする前に反転が必要な減算では、乗算後に反転すると結果が変わります。
この切り替えと、その後の元の描画への復帰を 4 画面で追加検査します。

署名済み通常版 `298176bc` の Metal（RS-GPU 0.8.89）と CPU（0.7.50）で、
各 3 解像度、141 回の画面切り替え、ゲスト側 73,960,704 画素、
Mac 側 786,432 画素を照合しました。引数なしの試験も Metal で 0.8.89 と
0.8.88 を使い、いずれも 81 回、ゲスト側 42,488,064 画素、Mac 側 786,432 画素が
一致しました。描画拒否と再実行は全構成で 0 件です。

## 頂点ごとに霧の濃さを変える

`A:\RSGL.EXE /fog` は、同じ奥行きにある赤い面を 4 区画に分けて青い霧を掛けます。
[GL_EXT_fog_coord](https://registry.khronos.org/OpenGL/extensions/EXT/EXT_fog_coord.txt)
で指定した距離と、奥行きから求める距離を切り替えます。霧を有効にしたまま
同じ開始点 1、終了点 6 の直線で試してから、[指数型の 2 通り](https://learn.microsoft.com/en-us/windows/win32/opengl/glfog)
を密度 0.5 で試します。

| 設定 | 左から順に指定する距離 | RGB565 で読み戻す赤の値（0〜31） |
| --- | --- | --- |
| GL_LINEAR | 0、2、4、7 | 31、25、12、0 |
| 奥行きから GL_LINEAR | 全区画で 4 | 12、12、12、12 |
| GL_LINEAR に戻す | 0、2、4、7 | 31、25、12、0 |
| GL_EXP | 0、1、2、4 | 31、19、11、4 |
| GL_EXP2 | 0、1、2、6 | 31、24、11、0 |

[元の MesaFX](https://github.com/sezero/MesaFX-6.2/blob/f991518038ee6181ba1c9e1df2e7c6b909bbcf25/src/mesa/drivers/glide/fxdd.c#L1915-L1917)
はボード名から拡張の有無を判断します。RS-GPU では
[ビルド時](../../Scripts/build-rs-mesafx)に、Glide 3 が `FOGCOORD` を通知した場合に
限って拡張を有効にします。機能の判定だけを変更したときは、640×480 で
明示的に距離を指定した 4 画面の延べ 1,075,200 画素で色が異なりました。

切り替えのたびに Mesa の頂点処理で使う霧の設定を更新します。頂点から受け取る
値は元の色を残す割合 `f` です。Glide の[変換表](../../Guest/Windows2000/OpenGL/fog_factor.h)
で霧の色を使う割合 `1−f` に直します。奥行き用の表は保持し、切り替えて戻した
ときにも使います。[描画試験](../../Tests/RS/RS2D/XPDM/test-glide-depth.inc)
では 0 と 1 を含む 65,537 点で単調性と両端を確認し、補間後の霧の重みと
`255 × (1−f)` の差が 1.5 未満であることを検査します。

RS-GPU 0.8.123 と署名済みの通常版で、CPU と Metal のそれぞれで
640×480、800×600、1024×768 を試しました。各回で 96 回の画面切り替え、
ゲストで 50,356,224 画素、Mac の最終表示で 786,432 画素が一致しました。
検証用に Glide 3 の `COMBINE` の通知を外しても両方で同じ色になりました。
通常の 81 回の試験も CPU と Metal で通過し、全 6 回で描画の拒否と再実行は 0 件です。

## 透視投影で距離に応じた霧を描く

同じ距離でも、Glide の 64 項目の表を補間した色と [OpenGL の直線式](https://learn.microsoft.com/en-us/windows/win32/opengl/glfog) で求めた色には差があります。
赤い面、青い霧、開始 500、終了 1580 のとき、距離 1580 で RGB が `(9, 0, 245)` となり、赤が残っていました。

通常の透視投影では、視線方向の奥行き `−eye.z` はクリップ座標の W と一致します。
[MesaFX のビルド](../../Scripts/build-rs-mesafx)で、霧の距離に奥行きを使う `GL_LINEAR` と投影行列の最終行が `(0, 0, −1, 0)` の組み合わせだけ、開始点と終了点を Glide 3 に渡します。範囲は `0 ≤ 開始 < 終了 ≤ 65536` です。
RS-GPU は画素ごとに 1/W を補間し、逆数を取って距離を求めます。
Z の比較、書き込み、バイアスは従来どおり独立に行います。

動作には DDI 9 の 0.8.177 以降と対応する Mac 版、同じソースから作った `OPENGL32.DLL` と `GLIDE3X.DLL` が必要です。
この組み合わせが揃わない場合や、W バッファ、補助アルファ、独立したテクスチャ Q、上記以外の投影は従来の経路を使います。
明示的な霧の座標、指数型の霧、Glide ゲームから直接指定した表は変更していません。


### 同じ距離の面を比較する

[WGL の比較用フォルダ](#同じ-opengl-アプリで-windows-標準と-mesafx-を比べる)で `MESA\RUN.CMD /depthfog` と `/depthfogz` を実行します。
距離は 6〜1580 の 20 通り、霧は無効を含め 8 通りです。
Z ありでは同じ深さで緑を重ね、`GL_LESS` によって元の赤が残るかも検査します。
2 回目は上下を入れ替え、[霧のヒント](https://learn.microsoft.com/en-us/windows/win32/opengl/glhint)を `GL_FASTEST` から `GL_NICEST` に切り替えます。

Windows 2000 SP4 の 1024×768、32 ビット表示で、320×240 のウインドウを 2 回ずつ確認しました。
従来の表では 160 区画のうち 98 区画で直線式と差があり、色成分の差は最大 10 でした。
対応版では Z あり・なしを合わせた 307,200 画素で直線式と一致しました。
片方の DLL だけが旧版の場合と、Mac 版またはドライバだけが旧版の場合は表の結果を基準にします。

### 距離が連続して変わる面

`RSWGL.EXE /slopefog` と `/slopefogz` は、手前が 16、奥が 64 の斜面に 2 色のテクスチャを貼ります。
近い端から見た画面内の位置を 0 から 1 の `t` とすると、`1/W = (1−t)/16 + t/64` です。
模様の中央は `(t/64)/(1/W) = 0.5`、つまり左端が近い最初の画面では x = 256 です。
次の画面では描画先をいったん外し、同じコンテキストを戻して左右を反転します。

下から順に、単色、テクスチャ、投影の平行移動、元の投影に復帰、霧なし、霧を再度有効にした帯です。
3 本目では頂点の Z を 4 増やし、投影行列で 4 戻します。画面上の形は同じでも視点からの距離と W が異なるため、
この帯では従来の表を使うことを確認します。
Z あり・なしと左右反転の 4 画面で、模様の境界と全 307,200 画素の色が予測と一致しました。


### 保存した画面を照合する

各回の入れ替え後に撮った、拡大・切り取り前の画面全体を指定します。`z` 付きでも同じモードで検査します。

```sh
Scripts/check-rs-wgl first.png second.png --mode depthfog
Scripts/check-rs-wgl left.png right.png --mode slopefog
```

従来の表で描いた画面には `--fog-reference glide` を加えます。
`/depthfog` の Windows 標準 GDI Generic 1.1 を照合するときは `--fog-reference gdi` を使います。

## 減算と色の二乗

`A:\RSGL.EXE /blend` は青い背景に赤い四角形を重ねます。
`GL_EXT_blend_subtract` を使い、加算で紫、減算で赤、逆減算で青になることを確認します。
[`GL_NV_blend_square`](https://registry.khronos.org/OpenGL/extensions/NV/NV_blend_square.txt) では
入力色や描画先の色とその補数を係数に指定します。
例えば赤の強さが 128 の入力に入力色を掛けると、RGB565 の赤は 5 ビットで 8 になります。

RS の Glide 3 は画面を開く前に `PIXEXT` の対応を通知します。
MesaFX はボード名の判定に加え、[合成の対応を個別に照会](../../Scripts/build-rs-mesafx)して
`GL_NV_blend_square` を公開します。対応していない場合は通常の RGB565 表示を使えます。

640×480、800×600、1024×768 で通常の 27 画面に 8 画面ずつ加え、
合計 105 回の画面切り替えと 55,077,120 画素をゲストで調べます。
最後は通常と同じ四角形を表示して、Mac 側でも 786,432 画素を照合します。
DDI 9 版 0.8.125 の Windows 2000 では、署名済み通常版の CPU と Metal で全画素が一致し、
描画の拒否と再実行は 0 件でした。検証用コアと更新後の DLL を使い、
表示ドライバを 0.8.124 にすると、`/blend` は `GL_EXT_blend_subtract` の確認で終了し、
続けて `/rgba` と引数なしの試験を完走しました。

## 通常版で再現する

```sh
Scripts/test-rs-glide --sanitize --llvm-mingw "$llvm" --mesa "$mesa"

# --glide-mesafx "$mesa" の後ろに、合成は --glide-mesafx-combine、
# 圧縮画像は --glide-mesafx-s3tc または --glide-mesafx-fxt1 を加えます。
# YCbCr の読み書きと描画は --glide-mesafx-ycbcr を加えます。
# 32 ビットの全画面表示は --glide-mesafx-rgba を加えます。
# ウインドウ表示では --gpu-log "$work/gl-$renderer.log" を --glide-mesafx-window に置き換えます。
# 2048×2048 までの画像は --glide-mesafx-large を加えます。
# 霧の座標と奥行きを切り替えるには --glide-mesafx-fog を加えます。
# 画面の加算、減算、逆減算と色の二乗は --glide-mesafx-blend を加えます。
# 追加試験は一度に一つだけ選びます。
for renderer in metal cpu
do
    Scripts/test-rs-app-win2000 --clone-only --app "$app" --disk "$disk" --display rs-gpu \
        --pci --memory-mb 256 --cpu-multiplier 96 --issue --slice 4 \
        --audio-buffer-ms 100 --mode turbo --frames 27900 --fast-until 12900 \
        --glide-fd 16100 --llvm-mingw "$llvm" --glide-api 3 \
        --glide-mesafx "$mesa" --rsdx8-renderer "$renderer" \
        --final-png "$work/gl-$renderer.png" --gpu-log "$work/gl-$renderer.log"
done
```

最初の試験でソースの取り違えを検出し、別のパスで 2 回ビルドしたディスクの
全バイトと FAT12 から読み戻した内容を比べます。次の試験では起動ごとに
一時 HDD と読み取り専用 FD を作り、最後の画面を保持した状態で
Mac 側の 786,432 画素と、次の回数を照合します。描画の拒否や再実行も失敗とします。

| 構成 | 画面切り替え | 描画終了 | 描画命令 | ピクセルシェーダーを使った命令 | 三角形 |
| --- | ---: | ---: | ---: | ---: | ---: |
| COMBINE なし | 81 | 84 | 69 | 9 | 153 |
| COMBINE が利用可能 | 81 | 90 | 69 | 69 | 153 |
| COMBINE が利用可能で `/combine` を指定 | 141 | 150 | 117 | 117 | 249 |
| COMBINE なしで `/s3tc` を指定 | 117 | 120 | 99 | 9 | 213 |
| COMBINE が利用可能で `/s3tc` を指定 | 117 | 126 | 99 | 99 | 213 |
| COMBINE なしで `/fxt1` を指定 | 111 | 114 | 96 | 9 | 207 |
| COMBINE が利用可能で `/fxt1` を指定 | 111 | 120 | 96 | 96 | 207 |
| COMBINE なしで `/ycbcr` を指定 | 105 | 108 | 87 | 9 | 189 |
| COMBINE が利用可能で `/ycbcr` を指定 | 105 | 114 | 87 | 87 | 189 |
| COMBINE なしで `/fog` を指定 | 96 | 99 | 84 | 9 | 273 |
| COMBINE が利用可能で `/fog` を指定 | 96 | 105 | 84 | 84 | 273 |
| COMBINE なしで `/blend` を指定 | 105 | 108 | 93 | 9 | 201 |
| COMBINE が利用可能で `/blend` を指定 | 105 | 114 | 93 | 93 | 201 |
| 2048×2048 に対応して `/large` を指定 | 126 | 135 | 108 | 108 | 231 |
| `/rgba` を指定（直接描画 18 画面も含む） | 18 | 72 | 54 | 54 | 144 |

COMBINE が有効な場合、通常の試験でも各解像度で 2 回ずつ描画終了が増えます。
各解像度で `/combine` の 4 画面、`/s3tc` と `/ycbcr` の各 2 画面、`/fxt1` の 1 画面は、
Mesa が直接書き込むため描画命令数には含みません。
ログインが遅い構成では FD を使う時点と終了フレームを調整してください。

[ガンマ表の読み出し](glide-windows.md#表示のガンマ補正)を追加した Glide 3 DLL と
RS-GPU 0.8.81、署名済みの通常版 `4eaf85c4` でも確認しました。CPU と Metal の
両方で 3 個のコンテキストを作成し、42 回の画面切り替え、ゲストの 22,030,848 画素、
Mac の最終画面 786,432 画素が一致しました。読み出し関数そのものは
Glide 3 用の `RSGL3TST.EXE /gamma` で検査します。
