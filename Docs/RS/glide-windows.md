# Windows 2000 で Glide と Direct3D を切り替える

[RS の案内](README.md) · [RS-GPU の導入](rs-gpu.md) · [DOS 用 Glide](glide-at.md)

GTA2 v9.6 の Windows 版を、同じ HDD のまま 2 通りの描画で試せます。
ゲーム付属の Glide 描画モジュールからの呼び出しを、同じフォルダの
`GLIDE2X.DLL` が Direct3D 8 の HAL に渡します。Direct3D を選ぶとゲームの
Direct3D 描画モジュールが動きます。いずれも RS-GPU を使います。
PCI の Voodoo2、Windows のシステムフォルダへのコピー、Mac 側の専用設定は不要です。

## 準備

1. PC-98 用 Windows 2000 SP4、DirectX 8.1b、[RS-GPU 0.7.12 以降](rs-gpu.md)
   の入った HDD を用意します。Windows をシャットダウンして複製を作り、その複製を使います。
2. 以下のコマンドで PC-98 用のフロッピーイメージを作ります。
   `LLVM` は i686 を含む LLVM-MinGW の展開先です。出力には未使用の名前を指定します。
3. 通常版の NP2A-RS で複製を起動し、フロッピーを入れます。
   下の表から試す版を選び、対応するテストを実行します。
   640×480、800×600、1024×768 の順に表示が変わり、
   元の画面に戻って PASS と出ることを確認します。

| 対象 | アプリのフォルダに置くファイル | フロッピー上のテスト | 32 ビット x86 のエクスポート |
| --- | --- | --- | --- |
| 初期の Glide 2.1 | `GLIDE.DLL` | `RSGL21.EXE` | [glide.def](../../Guest/Windows2000/Glide/glide.def) |
| Glide 2（GTA2 など） | `GLIDE2X.DLL` | `RSGLTEST.EXE` | [glide2x.def](../../Guest/Windows2000/Glide/glide2x.def) |
| Glide 3 | `GLIDE3X.DLL` | `RSGL3TST.EXE` | [glide3x.def](../../Guest/Windows2000/Glide/glide3x.def) |

テクスチャの大きさや縦横比の指定方法、一部の関数の引数が異なります。
DLL の改名や Windows のシステムフォルダへのコピーは避けてください。

```sh
Scripts/test-rs-glide --sanitize --llvm-mingw "$LLVM"
Scripts/build-rs-glide --llvm-mingw "$LLVM" --output out/rs-glide.hdm
```

ゲームや Windows、DirectX、3dfx 製のライブラリは同梱しません。
互換 DLL は [Glide の公開 API](https://github.com/sezero/glide/tree/a07014523a3a927996ef3393e921175fdeb16592)
を参照した独自実装です。ビルドに 3dfx の SDK は不要です。

## 初期の Windows 用 Glide 2.1

RS-GPU 0.7.24 または 0.8.35 以降を使います。
この版の `grSstOpen` はウィンドウのハンドルを受け取りません。
アプリにアクティブなウィンドウがないときだけ DLL が用意します。
画面を閉じるときは DLL が作成したウィンドウだけを破棄します。

[旧 API の説明](https://www.gamers.org/dEngine/xf3D/glide/glideref.htm)と
[2.3 への移行資料](https://www.gamers.org/dEngine/xf3D/glide/gpguide.htm)
をもとに、画面メモリの行間隔を解像度にかかわらず 1,024 画素に固定しました。
`grLfbBegin` から `grLfbEnd` まで、同じ値を連続して書いた場合も
書き込みごとに色を合成します。バイパス時はクリップや書き込みマスクを無視します。
対応する Mac 版と RS-GPU 0.7.26 または 0.8.37 以降では、`grLfbGetReadPtr`
で得たポインタから、同じ区間で書き込んだ結果をすぐに読み取れます。
書き込みが 32 ビットでも読み取りは 16 ビットです。色は合成後の RGB565、
補助面は書き込みを通過した深度です。3 枚構成で 3 枚目を読む場合は
背面への書き込みでその値が変わりません。
読み取り用の領域を確保できない場合と以前の組み合わせでは、
区間の開始時と読み取りポインタの再取得時に内容を更新します。
その場合も `guFbReadRegion` で現在の内容を取得できます。
ポインタは画面を開き直したときやデバイスのリセット後に取得し直してください。

`RSGL21.EXE` は各解像度で 2 枚と 3 枚のバッファを使います。
2 枚では補助面の深度、3 枚ではもう一方の背面の色を読みます。
前面と背面の色、上下の原点、負の行間隔、繰り返しの半透明合成を合わせ、
6 画面で 104,448 画素を検査します。通常版の自動試験は
`--glide-fd 13900 --glide-api 21` で最後の画面の 8,192 画素も照合します。
共通のファイル読み込み試験 `/3df` も選べます。追加試験は一度に 1 つ実行します。

対応する Mac 版と RS-GPU 0.7.25 または 0.8.36 以降では、`A:\RSGL21 /modes`
または `--glide-api 21 --glide-modes` で [全 14 解像度](rs-gpu.md#ゲーム用の全画面モード)を検査します。
行間隔は 320×200 でも 1,024 画素です。2 枚と 3 枚の計 28 画面で 487,424 画素を調べます。

`A:\RSGL21 /read` または `--glide-api 21 --glide-read` は、読み取りポインタを保持し、
書き込みの途中で色や深度を確認します。6 画面で 141,318 画素を照合します。
黒い画素が書き込み範囲外で棄却されること、青の上に半透明の赤を 2 回書くと
`001f → 800f → c007` と変化することも検査します。
読み取り用と書き込み用の範囲はそれぞれ映像メモリ内で確保します。
[188 バイトの命令](../../Sources/NP2Core/rs/nd2_lfb.h)の行間隔の欄を
新しい 2 種類の命令のみ読み取り領域の位置に使います。
通常の命令と同様、画面、書き込み領域、色、深度と重なる指定を
転送時と状態復元時の両方で検査します。

対応するドライバでは [表示時の平滑化](#glide-21-と-3-の表示時の平滑化) も指定できます。
パススルーは Windows への表示の引き渡しと復帰で近似します。
独立した VGA 画面の保持、独立した補助アルファ面、詳細度による 2 枚のテクスチャの
合成には対応していません。初期版の検証は自作のテストによるものです。

## 点、線、三角形の輪郭のアンチエイリアス

[Glide 2 のプログラミングガイド](https://www.gamers.org/dEngine/xf3D/glide/glidepgm.htm)
と [Glide 3 のリファレンス](https://www.3dfxglide.com/download/GL3REF.PDF#page=9)
に沿って、アプリ専用 DLL で頂点のアルファ値を外側に向けて下げる
[輪郭の描画](../../Guest/Windows2000/Glide/ordered.inc)を試せます。
ゲーム側の色とアルファの計算、アルファテスト、ブレンドの設定を使います。
輪郭が不透明になる場合は、頂点のアルファ値が描画に使われているかを確認してください。

- Glide 2.1 と 2.x は `grAADrawPoint`、`grAADrawLine`、`grAADrawTriangle`、
  `grAADrawPolygon`、`grAADrawPolygonVertexList`、`guAADrawTriangleWithClip` に対応します。
  凸多角形を三角形に分けるとき、内部の対角線はなめらかにしません。
- Glide 3 は `grEnable(GR_AA_ORDERED)` と `grDisable(GR_AA_ORDERED)` で点、線、独立した三角形の
  輪郭の描画を切り替えます。[元の配列処理](https://sources.debian.org/src/glide/2002.04.10ds1-12/glide3x/h3/glide3/src/distrip.c)
  と同様、ストリップ、ファン、多角形には適用しません。
  点、線、三角形を個別に選ぶ [OpenGL 用の設定](https://github.com/sezero/glide/blob/a07014523a3a927996ef3393e921175fdeb16592/glide3x/cvg/glide3/src/distate.c#L966-L981)
  も保存、復元できます。OpenGL ドライバ自体は含みません。
- 3 種類とも `grAADrawTriangle` の引数で辺 AB、BC、CA を個別に指定できます。
  三角形の外側の細い帯は深度を比較し、深度への書き込みを止めます。
  クリップによって新たにできた辺や、描画を省いた裏面には帯を追加しません。

[検査プログラム](../../Guest/Windows2000/Glide/check-ordered.inc)は、両端の透明度が異なる横線と縦線、
平滑化する辺の選択、深度への書き込みの復元を 640、800、1024 ドット幅で調べます。
各幅で 64×32 の RGB565 と深度の値を比較します。実機との画素単位の照合は未実施です。

| Windows 2000 | 通常版の追加オプション | Windows 内で照合した色と深度 |
| --- | --- | ---: |
| `A:\RSGL21 /aa` | `--glide-api 21 --glide-aa` | 116,736 点 |
| `A:\RSGLTEST /aa` | `--glide-api 2 --glide-aa` | 258,048 点 |
| `A:\RSGL3TST /aa` | `--glide-api 3 --glide-aa` | 258,048 点 |

RS-GPU 0.8.57 と署名した通常版で、3 種類をそれぞれ Metal と CPU で実行しました。
表の点数には従来の試験も含みます。各実行で輪郭の色 6,144 点と深度 6,144 点を含む
Windows 内の照合がすべて一致し、Mac の最終表示でも 2.1 は 8,192 画素、
2.x と 3 は各 40,960 画素が一致しました。Metal はそれぞれ 150、642、642 面を処理し、
6 回とも描画の拒否や CPU への再実行は 0 件でした。

## RGB565 への変換時のディザ

Glide 2.1、2.x、3 の各 DLL で、画面を開くと `grDitherMode` の初期値が 4×4 になります。
[Glide 2.4 のリファレンス](https://www.bitsavers.org/components/3dfx/Glide_Reference_Manual_2.4_199707.pdf#page=41)と
[Glide 3.0 のリファレンス](https://www.bitsavers.org/components/3dfx/Glide_Reference_Manual_3.0_199806.pdf#page=113)
の指定に合わせました。無効、2×2、4×4 を切り替えられます。
[ミップレベルのディザ](#ミップレベルの補正とディザ)と表示時の平滑化は別々に設定できます。

対応する本体と RS-GPU 0.7.34（DDI 8）または 0.8.61（DDI 9）以降が必要です。
本体が `ND2_GLIDE_DITHER` を返し、表示ドライバが専用の照会に応答した場合に、
DLL は深度バイアスの拡張値に行列の指定を含めます。ドライバは変換済み頂点の
RGB565 描画に限り、その指定を取り出します。通常の Direct3D の `DITHERENABLE` は
真偽値として扱います。古い組み合わせでは 2×2 と 4×4 はともに通常のディザになります。

CPU と Metal、ピクセル処理を通る画面メモリ書き込みでは、RGB565 にする前に
画面座標からしきい値を選びます。4×4 で半透明に重ねるときは、背景の量子化誤差を
合成前に補正します。[Voodoo2 の仕様書](https://dosdays.co.uk/media/3dfx/voodoo2.pdf#page=49)の
`fbzMode` ビット 19 と、MAME の[しきい値](https://github.com/mamedev/mame/blob/master/src/devices/video/voodoo_render.cpp)
および[色の変換式](https://github.com/mamedev/mame/blob/master/src/devices/video/voodoo_render.h)を参照しました。
色の書き込みを禁止したときは背景に再度ディザをかけません。
実機との全画素比較、すべての合成係数と霧の組み合わせの一致は未確認です。

| Windows 2000 内 | 通常版の検査指定 | 従来の検査を含む画素数 |
| --- | --- | ---: |
| `A:\RSGL21 /dither` | `--glide-api 21 --glide-dither` | 110,592 |
| `A:\RSGLTEST /dither` | `--glide-api 2 --glide-dither` | 251,904 |
| `A:\RSGL3TST /dither` | `--glide-api 3 --glide-dither` | 251,904 |

各試験で 640×480、800×600、1024×768 を順に開き、幅 64、高さ 32 の範囲を読み戻します。
RGB(85,115,201) を使うと 2×2 の四つの位置で異なる値になるため、配置の誤りも検出できます。
各 6,144 画素で初期値、明示指定、無効化、状態の保存と復元、書き込み禁止、
半透明の黒との合成を検査します。ほかの試験は切り捨てた値と比較できるようディザを無効にします。

Windows 2000 SP4 の RS-GPU 0.8.61 で、署名済み通常版の CPU と Metal を別々に起動し、
いずれも 3 世代分のゲスト読み戻し 614,400 画素、表示画像の 90,112 画素が一致しました。
各経路で 366 回の描画、1,182 三角形を処理し、拒否と再実行はありませんでした。
0.7.34 でも検証用コアの Metal で 3 世代すべてのゲスト読み戻しが一致しました。
実機 Voodoo のアナログ出力との比較は未実施です。

## Glide 2.1 と 3 の表示時の平滑化

RS-GPU 0.7.30（DDI 8）または 0.8.50（DDI 9）以降と対応する Mac 版、アプリ専用 DLL を使います。
[Glide 2.1](https://www.gamers.org/dEngine/xf3D/glide/glidepgm.htm) は `grSstOpen` の第 5 引数に
`GR_SMOOTHING_ENABLE` を指定します。[Glide 3](https://www.bitsavers.org/components/3dfx/Glide_Reference_Manual_3.0_199806.pdf#page=73)
は `grEnable(GR_VIDEO_SMOOTHING)` と `grDisable(GR_VIDEO_SMOOTHING)` で切り替えます。
Glide 3 の `grGlideGetState` と `grGlideSetState` でも復元できます。
`grEnable` と `grDisable` は表示の平滑化、ミップマップのディザ許可、点・線・三角形の輪郭の処理に対応します。
これら以外の動作モードには未対応のものがあります。

[3dfx の初期化コード](https://sources.debian.org/src/glide/2002.04.10ds1-12/glide2x/sst1/init/initvg/video.c)
にある赤 8、緑 4、青 8 のしきい値を RGB565 の各成分の 1 段と解釈し、
[横 4 画素を平均する方式](https://alt.3dcenter.org/artikel/voodoo5-6000/index4.php)を近似しました。
注目する画素の左 1、右 2 までを使い、行端では端の画素を繰り返します。
差が 1 段を超えた成分は境界の先も含めて注目画素の値で置き換え、8 ビットに展開した成分の平均を四捨五入します。
[Mac の表示処理](../../Sources/NP2Core/rs/nd2_cursor.h)で平均を求めた後にガンマ補正を行います。
実機の左右の位置関係や丸め方は未確認です。

ゲームから読み出す画像、GTA2 の Glide 2、Windows のデスクトップには影響しません。
本体と表示ドライバの一方だけが新版のときは従来の RGB565 表示を使います。
平滑化を有効にしたまま Mac で保存した状態は、対応する本体で復元してください。
平滑化を使っていない場合の保存形式は変わりません。

| Windows 2000 のコマンド | Mac の追加オプション | ゲストの読み戻し | Mac の表示 |
| --- | --- | ---: | ---: |
| `A:\RSGL21 /smooth` | `--glide-api 21 --glide-smooth` | 202,752 画素 | 16,384 画素 |
| `A:\RSGL3TST /smooth` | `--glide-api 3 --glide-smooth` | 344,064 画素 | 49,152 画素 |

各 6 画面で色の異なる隣接画素を背面に書き、入れ替えの前後に元の値を読み出します。
Mac 側では 1 画素おきに色を変えた帯が中間色になり、帯の境界を越えて色が混ざらないことを
[表示の検査](../../Scripts/test-rs-app-win2000)で確認します。

署名済み通常版で DDI 8 と 9、Metal と CPU、Glide 2.1 と 3 を組み合わせた 8 通りで、上表の全画素が一致しました。
描画命令の拒否、エラー後の CPU 再描画、表示フレームの欠落はすべて 0 です。
通常速度の区間で無音時に記録した音声バッファの不足は、DDI 8 の Metal で 1 回と 2 回、CPU で 2 回と 0 回、
DDI 9 の Metal で 1 回と 1 回、CPU で 1 回と 5 回でした。いずれも Glide 2.1、3 の順です。
音声出力はミュートしているので、ここで音の聞こえ方は確認していません。

## GTA2 を動かす

手持ちのゲームをインストールし、GTA2 Manager で **Full Screen**、**640×480**、
**Frame Rate Limiter 有効**、**Play Movie 無効** を選んで保存し、Manager を閉じます。
`GTA2.EXE` と同じフォルダにフロッピーの `GLIDE2X.DLL` と `RSGTA2.EXE` だけをコピーします。
同名のファイルがある場合は先に退避してください。

| RSGTA2.EXE の選択 | コマンドライン | ゲーム側で使うファイル |
| --- | --- | --- |
| はい | `RSGTA2.EXE /glide` | `DMAGlide.dll` と `3dfx.dll` |
| いいえ | `RSGTA2.EXE /d3d` | `DMAVideo.dll` と `D3DDLL.dll` |
| キャンセル | 引数なしで起動しキャンセル | 変更なし |

Manager に Glide が表示されなくても、上記のファイルが揃っていればランチャーで選べます。
タイトルで PLAY、次に START PLAY IN AREA を選び、各画面で Enter を押します。
終了は Esc、Enter でプレイを終え、BACK TO MAIN MENU から QUIT を選びます。
640×480 と 800×600 で両方の描画方式のプレイ画面まで確認しました。
1024×768 を選んでも、この構成では Glide でゲームが 640×480 を使用する場合があります。

ランチャーは `HKLM\SOFTWARE\DMA Design Ltd\GTA2\Screen` の文字列
`videoname` と `rendername` を一時的に変更するため、書き込み権限が必要です。
ゲーム終了時に変更前の値を復元します。ほかの値に変更された項目は復元を中止して知らせます。
実行中は Manager で設定を変更せず、ランチャーを強制終了しないでください。
停電などで設定が戻らなかった場合は Manager で Direct3D を選んで保存し直してください。
取り外すときはゲーム終了後、追加した 2 ファイルを削除し、退避したファイルがあれば戻します。

### Windows 2000 のタイマーと音源

RS-GPU を使う場合は [RS-Mix](windows2000-mix.md) を複製に追加できます。
Windows 2000 の DirectSound から複数の音を別々の速度で再生し、Mac 側で合成します。
従来の Mate-X PCM を残したまま、コントロール パネルで再生先を切り替えられます。
RS-Mix を導入しない場合は、以下の構成を引き続き使えます。

ランチャーはゲームの起動直前に [timeBeginPeriod](https://learn.microsoft.com/en-us/windows/win32/api/timeapi/nf-timeapi-timebeginperiod)
で 1 ms の分解能を要求します。Windows 2000 ではゲスト全体に影響します。
要求が成功した場合だけ、ゲームの終了を待ってから `timeEndPeriod(1)` を呼びます。
起動や待機に失敗した場合も要求を解除します。タイマーの設定に失敗してもゲームは起動します。

Mate-X PCM（WDM）を導入した検証用の Windows 2000 で、ゲームの制限を有効にし、
同じ保存地点からタイマーの分解能だけを変えました。ゲスト内の約 63 秒間で画面の更新は
1,355 回（21.34 fps）から 1,925 回（30.30 fps）になりました。
表示の間隔が約 47 ms から約 33 ms に変わります。PC-9801-86 用の WDM ドライバを
使った別の環境では、同じ指定をしても一時停止が残りました。
音源を変更するときは Windows を終了してから HDD を複製し、
切り替え先のドライバを導入します。両方のドライバを同時に動かすとポートが競合します。

通常版の Mac 側 `6301fe2`、RS-GPU 0.8.1、DirectX 9.0c、256 MB、2 CPU、
倍率 96、WSS、音声バッファ 100 ms で、タイトルから市街地、終了後のデスクトップまで確認しました。
同じ入力を使い、徒歩を含むゲスト内の約 130 秒間を
`Scripts/report-rs-gpu "$LOG" --core-range 16270 24090 --delivery` で集計しました。

| 経路 | Mac での平均更新 | ゲスト内の平均更新 | 最長の間隔 | Metal 完了 |
| --- | ---: | ---: | ---: | ---: |
| Direct3D | 28.45 fps | 30.27 fps | 115 ms | 3,937 |
| Glide 2 | 28.38 fps | 30.28 fps | 86 ms | 3,939 |

両方で拒否、再実行、未完了は 0 件です。Metal 完了は描画の完了回数で、
Mac の画面に表示された回数は測っていません。一部の時間帯はほかの検証と重なります。
消音状態で音声の供給不足を記録しており、音の途切れがないことは確認できていません。

### RS-Mix を併用した走行試験

RS-GPU 0.8.29、DirectX 9.0c、RS-Mix 0.1.0.2 の検証用ディスクで、タイトルから
市街地での徒歩と走行を経て、終了後にデスクトップへ戻るまでを通常版で試しました。
メモリ 256 MB、2 CPU、倍率 52、WSS、音声バッファ 100 ms を指定しています。
上と同じコア実行範囲で約 130 秒ずつの結果です。

| 経路 | 平均更新 | 表示間隔の 99 パーセンタイル | 最長の間隔 | Metal 完了 |
| --- | ---: | ---: | ---: | ---: |
| Direct3D | 30.17 fps | 50.89 ms | 67.97 ms | 3,911 / 3,911 |
| Glide 2 | 28.13 fps | 52.67 ms | 74.64 ms | 3,646 / 3,646 |

各 1 回の計測で、Mac のウインドウに実際に表示された回数は含めていません。
両方で描画の拒否と再実行、走行中の音声の供給不足は 0 件です。
消音での検証で、起動時には Direct3D で 17 回、Glide 2 で 20 回、
Glide 2 の終了時にも 2 回、音声の供給不足がありました。

#### RS-GPU 0.8.35 での再確認

同じ CPU、音声とメモリの設定で、通常版を 1 台ずつ起動しました。
タイトルの後に同じキー操作を送り、上と同じ区間で計測した Mac の実時間です。
ほかの車の動きなどで、移動先や 1 枚に描く物体の数は変わります。

| 経路 | 平均更新 | 更新間隔の 99 パーセンタイル | 最長の間隔 | 表示処理の完了 |
| --- | ---: | ---: | ---: | ---: |
| Direct3D | 30.12 fps | 50.66 ms | 69.20 ms | 3,904 / 3,904 |
| Glide 2 | 28.65 fps | 51.57 ms | 68.87 ms | 3,714 / 3,714 |

いずれも約 130 秒、ウインドウを出さない検証です。描画拒否と再実行は 0 件で、
ゲーム終了後にデスクトップへ戻りました。消音で音声の供給不足を数えると
起動中に Direct3D で 20 回、Glide 2 で 9 回、走行中と終了時はどちらも 0 回でした。

#### RS-GPU 0.8.39 と Glide の画像切り替え

Mac 側 `1b54bd57` と同じ実装を使い、上と同じ設定と操作で通常版を再確認しました。
Windows 内でゲーム用の `GLIDE2X.DLL` がビルドしたものと一致することも確認しています。

| 経路 | 平均更新 | 更新間隔の 99 パーセンタイル | 最長の間隔 | 表示処理の完了 |
| --- | ---: | ---: | ---: | ---: |
| Direct3D | 30.21 fps | 50.98 ms | 73.92 ms | 3,916 / 3,916 |
| Glide 2 | 29.61 fps | 50.32 ms | 66.17 ms | 3,839 / 3,839 |

それぞれ約 130 秒を 1 回ずつ、ウインドウを出さずに測りました。描画拒否、再実行、
提出漏れ、処理失敗と未完了は 0 件です。消音計測の音声バッファ不足は起動時に
Direct3D で 15 回、Glide 2 で 11 回、走行中と終了時は両方とも 0 回でした。
どちらもゲーム終了後にデスクトップへ戻りました。交通状況や移動先による差を含みます。

#### RS-GPU 0.8.42 の通常版

同じ WSS、CPU 倍率 52、ゲーム内の速度制限ありで、テスト用の複製を 1 回ずつ起動しました。
各回、開始後約 130 秒の走行を計測し、ゲーム終了後にデスクトップへ戻りました。

| 経路 | 平均更新 | 更新間隔の 99 パーセンタイル | 最長の間隔 | 描画 | 表示処理の完了 / 送信 |
| --- | ---: | ---: | ---: | ---: | ---: |
| Direct3D | 30.02 fps | 50.26 ms | 66.01 ms | 3,891 | 3,890 / 3,890 |
| Glide 2 | 29.30 fps | 51.37 ms | 66.33 ms | 3,798 | 3,798 / 3,798 |

Direct3D で 4,154 枚目の送信記録がなく、前後の完了間隔は 60.80 ms でした。
描画拒否と再実行は両経路とも 0 件です。消音で測った音声バッファ不足は起動中に
Direct3D で 11 回、Glide 2 で 6 回、走行中と終了時は 0 回でした。
ウィンドウを出さずに計測したため、実際にモニターに表示された枚数は不明です。

#### RS-GPU 0.8.45 の通常版

同じ設定と入力で各経路を 1 回ずつ起動し、約 130 秒の走行と終了後のデスクトップを確認しました。
Glide 2 はゲームと同じディレクトリに置いた、画素ごとの霧に対応する DLL を使用しました。

| 経路 | 平均更新 | 更新間隔の 99 パーセンタイル | 最長の間隔 | 描画 | 表示処理の完了 / 送信 |
| --- | ---: | ---: | ---: | ---: | ---: |
| Direct3D | 30.04 fps | 50.59 ms | 67.42 ms | 3,894 | 3,894 / 3,894 |
| Glide 2 | 29.20 fps | 52.26 ms | 70.68 ms | 3,785 | 3,785 / 3,785 |

両経路とも走行中の描画拒否、再実行、未送信、送信失敗は 0 件でした。ウィンドウを表示せず、
Mac が表示処理を完了した枚数を数えました。消音試験での音声バッファ不足は起動時に
Direct3D で 16 回、Glide 2 で 12 回、走行中と終了時は 0 回でした。

#### RS-GPU 0.8.50 の通常版

署名済みの通常版で各経路を 1 回ずつ起動し、徒歩、乗車、方向転換、降車、終了後のデスクトップを確認しました。
WSS と RS-Mix を使い、CPU は 2 個、倍率は 52、Auto、音声バッファは 100 ms です。
同じタイミングで同じ操作を行っても車や通行人の位置は変わります。

| 約 130 秒の区間 | 平均更新 | 更新間隔の 99 パーセンタイル | 最長の間隔 | 描画 | 表示処理の完了 / 送信 |
| --- | ---: | ---: | ---: | ---: | ---: |
| Direct3D | 29.98 fps | 51.69 ms | 74.22 ms | 3,886 | 3,886 / 3,886 |
| Glide 2 | 28.84 fps | 53.11 ms | 103.58 ms | 3,739 | 3,739 / 3,739 |

両経路とも走行中の描画拒否、再実行、未送信、送信失敗は 0 件でした。モニターへの表示回数は測っていません。
Glide 2 で最も長く待った区間はゲスト側でも 99.76 ms が経過し、GPU 実行時間の合計は 0.54 ms でした。
消音試験の音声バッファ不足は起動時に Direct3D で 13 件、Glide 2 で 23 件、走行中と終了時は 0 件でした。

#### RS-GPU 0.8.57 の通常版

署名済み通常版と Windows 2000 SP4 の検証用複製で、合計 54 枚の画像を確認しました。
Glide 2 と Direct3D の両方で、メニューからゲームに進み、徒歩、乗車、方向転換、終了後の
デスクトップまで操作できました。操作は同じ時刻に入力しています。走行経路や車の位置は異なります。
WSS と RS-Mix、2 CPU、倍率 52、Auto、音声バッファ 100 ms の設定です。

| 約 130 秒の区間 | 平均更新 | 更新間隔の 99 パーセンタイル | 最長の間隔 | 表示処理の完了 / 描画 |
| --- | ---: | ---: | ---: | ---: |
| Direct3D | 30.18 fps | 50.31 ms | 69.03 ms | 3,912 / 3,912 |
| Glide 2 | 28.38 fps | 52.32 ms | 72.56 ms | 3,679 / 3,679 |

両方の区間で、描画の拒否、再実行、送信前の置き換え、送信後の失敗は 0 件でした。
ウインドウを開かずに消音で計測しました。モニターへの表示時刻と実際の聞こえ方は未確認です。
音声バッファ不足は起動時に Direct3D が 13 件、Glide 2 が 9 件で、走行中と終了時はどちらも 0 件です。

起動操作の 1,290 フレーム後に撮った Direct3D の画像は黒一色でした。最初の描画を伴う表示要求は
1,291 フレーム後に記録されています。1,480 フレーム後の画像ではメニューを確認できました。
Glide 2 は 1,209 フレーム後から表示要求が始まり、1,290 フレーム後の画像にメニューが写りました。起動を判定する際は、画像を撮った時点と初回の表示要求の順序も確認してください。

#### RS-GPU 0.8.59 の通常版

同じ WSS、RS-Mix、2 CPU、倍率 52、Auto の設定で各 27 場面を確認しました。
どちらもメニュー、徒歩、乗車、方向転換を経てデスクトップに戻りました。

| 約 130 秒の区間 | 平均更新 | 更新間隔の 99 パーセンタイル | 最長の間隔 | 表示処理の完了 / 描画 |
| --- | ---: | ---: | ---: | ---: |
| Direct3D | 30.15 fps | 50.96 ms | 67.90 ms | 3,906 / 3,908 |
| Glide 2 | 27.61 fps | 54.78 ms | 69.59 ms | 3,580 / 3,580 |

Direct3D では送信前に 2 枚が置き換わりました。両方とも送った分はすべて完了し、
描画拒否と再実行は 0 件でした。消音で測った音声バッファ不足は起動時に Direct3D が 15 件、
Glide 2 が 14 件、走行中と終了時はどちらも 0 件です。実際の音とモニターへの表示は未確認です。

#### RS-GPU 0.8.61 の通常版

GTA2 のフォルダ内の `GLIDE2X.DLL` をディザ対応版に更新し、同じ条件で各 27 場面を確認しました。
両方ともメニューから徒歩、乗車、方向転換を経てゲームを終了し、デスクトップに戻りました。

| 約 130 秒の区間 | 平均更新 | 更新間隔の 99 パーセンタイル | 最長の間隔 | 表示処理の完了 / 描画 |
| --- | ---: | ---: | ---: | ---: |
| Direct3D | 30.11 fps | 50.41 ms | 66.63 ms | 3,904 / 3,904 |
| Glide 2 | 29.15 fps | 52.59 ms | 73.27 ms | 3,778 / 3,778 |

描画の拒否、再実行、送信前の置き換え、送信後の失敗は 0 件でした。消音で測った音声バッファ不足は
起動時に Direct3D が 17 件、Glide 2 が 20 件、走行中と終了時はどちらも 0 件です。
実際の音とモニターへの表示は未確認です。これらは各 1 回の結果で、速度差の原因は特定していません。

### 徒歩と乗車の再現性

Windows 2000 の複製で、徒歩、乗車直後、走行中、交通量の多い区間の 4 か所から
同じ入力で再開しました。各区間の開始点は、起動後の操作を始めてから 2,470、
3,420、4,190、5,510 回目のコア実行です。Mac 側は `6bbb4e0` のコアを使用しました。
描画を同期させた検証用の実行で、同じ経路の CPU 描画と Metal 描画を比較しました。

| 経路 | 4 区間の表示回数 | 一致した画像 | 一致した PCM の CRC32 |
| --- | ---: | ---: | ---: |
| Direct3D | 410 | 24/24 | 24/24 |
| Glide 2（クロマキー対応版） | 406 | 24/24 | 24/24 |
| Glide 2（2 TMU 対応版） | 407 | 24/24 | 24/24 |

各開始点から 11、63、102、139、189、204 回後の 640×480 の PNG がバイト単位で一致しました。
プレイする経路を変えるとゲストの進行も変わります。Direct3D と Glide の絵を相互に比較する試験や、
Mac の音声出力が実時間に間に合うかの測定は別に行う必要があります。

## 互換範囲とテスト

いずれも部分実装です。1 画面、同時に 1 個のコンテキストを扱います。
全画面 RGB565、最大 2 個のテクスチャユニット（各 4 MiB）、前面・背面バッファの読み書き、
点・線・三角形、頂点色、クリップ、色合成、アルファテスト、パレットと部分転送を扱います。
同一メモリ領域への上書き時は、変更前の描画を先に確定し、重なるキャッシュを無効にします。

Glide 3 では `grVertexLayout` で頂点内の各属性のバイト位置を設定できます。
ポインタの配列と一定間隔で並ぶ頂点、三角形ストリップとファンの継続に対応します。
ウィンドウ座標とクリップ座標を切り替えられます。後者では同次座標で
クリップし、ビューポートに写します。テストは配列の分割、レイアウトの保存・復元、
浮動小数点色とパック色、大きな三角形のクリップも検査します。
GTA2 でプレイを確認したのは Glide 2 です。

実機の W バッファとフォグは近似です。
3 個目のテクスチャユニットには対応していません。
実装した API のすべての組み合わせについて互換性を保証するものではありません。

以下の 0.8 系の版番号は DDI 9 版を指します。DDI 8 版も **0.7.19** から、
対応する Mac 版で前面描画、走査位置の取得、ガンマ補正、画素ごとの奥行き、
2 個の TMU、ミップレベルのディザ、鏡面反復、クロマキーを使用できます。
[ピクセルシェーダーの作成命令](https://learn.microsoft.com/en-us/windows-hardware/drivers/display/direct3d-shader-codes)
は両版で共通です。[Mac 側が 1.4 の試験命令を受理したとき](../../Tests/RS/RS2D/XPDM/ddraw.inc)に
2 個目の TMU を有効にします。ガンマ補正には Windows 2000 の
[DrvIcmSetDeviceGammaRamp](https://learn.microsoft.com/en-us/windows/win32/api/winddi/nf-winddi-drvicmsetdevicegammaramp)
を使います。各機能を利用できるかは DLL が起動時に問い合わせます。
0.8 系の導入後に 0.7 系を試す際は、更新前の HDD 複製に戻してください。

Windows 2000 の複製で DirectX 8.1（4.08.01.0901）と 0.7.19 の組み合わせを
DirectX 9.0c と 0.8.26 の組み合わせと照合しました。両 DLL の `/front`、`/gamma`、
`/lod`、Glide 2 の `/depth`、`/scanout`、`/pair`、Glide 3 の `/mirror` の
10 本の結果ダイアログが一致しました。どちらも Metal で 6,360 枚の三角形を処理し、
描画の拒否と再実行は 0 件です。

### 表示中の画面への描画

対応する Mac 版と RS-GPU 0.7.19 または 0.8.26 以降を使います。
[Glide 2 の描画先の指定](https://github.com/sezero/glide/blob/a07014523a3a927996ef3393e921175fdeb16592/glide2x/cvg/glide/src/gglide.c#L1847-L1895)
に合わせ、Glide 2 と 3 の `grRenderBuffer` が前面と背面を選択します。
`grLfbLock`、`grLfbReadRegion`、`grLfbWriteRegion` の指定は描画先から独立しています。
たとえば前面に文字を重ねながら、次に表示する背面の内容を読み取れます。

[DLL](../../Guest/Windows2000/Glide/scanout.inc) が対応を確認してから
[表示ドライバ](../../Tests/RS/RS2D/XPDM/ddraw.inc) にページの役割だけを切り替えるよう依頼します。
この交換で走査位置、表示中のページ、垂直同期の間隔は変わりません。
[Mac 側](../../Sources/NP2Core/rs/voodoo2/transfer.h) は専用の転送命令で、
位置、寸法、行のバイト数が現在の RGB565 画面に一致するときだけ前面の読み書きを受け付けます。
深度は引き続き画面外に置きます。旧版の組み合わせでは前面ロックは失敗し、背面を使えます。

[試験](../../Guest/Windows2000/Glide/check-front.inc) は
`A:\RSGLTEST.EXE /front` と `A:\RSGL3TST.EXE /front` で実行できます。
前面と背面を別々の色で塗り、状態を復元し、両ページを 2 回切り替えます。
最後の白いタイルはページを切り替えずに描きます。3 解像度の合計は各 393,216 画素です。
通常版では `--glide-front` で Mac 側に表示された 49,152 画素も調べます。

### 3 枚のカラーバッファ

RS-GPU 0.7.24 または 0.8.35 以降と、新しい Glide 2 または 3 の DLL を使います。
`grSstWinOpen` で色を 3 枚にすると、前面 1 枚と背面 2 枚が順に入れ替わります。
奥行きは 3 枚で共有します。Glide 3 の `grQueryResolutions` は、ドライバに
3 枚の対応を確認した場合だけ 3 枚の組み合わせを列挙します。従来のドライバで
3 枚を要求した場合は、旧 DLL と同じく 2 枚で動作します。

Glide 3 は [解像度の番号](https://github.com/sezero/glide/blob/a07014523a3a927996ef3393e921175fdeb16592/glide3x/cvg/incsrc/sst1vid.h#L85-L101)に対応する
16 ビットモードが Direct3D 8 にあるかを調べます。全 14 解像度が使える場合、
色 2〜3 枚と補助面 0〜1 枚を組み合わせると 56 通りです。
従来の 3 解像度で色 3 枚に対応する環境では 12 通りです。

[前面を選択する処理](../../Guest/Windows2000/Glide/scanout.inc) は
Direct3D 8 の描画先を 2 回進めます。途中の背面を表示せず、前面に書いた色は
2 回の `grBufferSwap` 後に再び描画先から読めます。`grSstStatus` には実際に
表示しているページ番号 0〜2 を返します。表示待ちの要求は同時に 1 件までです。

`A:\RSGLTEST /triple` と `A:\RSGL3TST /triple` は各解像度で 6 回、
背面を別の色で塗って前面に白いタイルを描き、間隔を 0、1、2 と変えて確認します。
各 API で通常描画を含む 24 フレーム、786,432 画素を照合します。
通常版の `--glide-triple` はこれに加えて Mac で表示した最後の 40,960 画素と
三角形 540 枚の処理を調べます。

### フレームバッファへの部分書き込み

`grLfbLock` と `grLfbWriteRegion` は 565、555、1555、888、8888 形式の書き込みに
対応します。[Glide 3 の仕様](https://www.3dfxglide.com/download/GL3REF.PDF#page=113)に
従い、888 も 1 画素 4 バイトを使います。色の読み取りロックは指定した書き込み形式を無視し、
常に 16 ビットの RGB565 を返します。行の長さと原点はロック時の戻り値を使ってください。

[3dfx の LFB 制御](https://github.com/sezero/glide/blob/a07014523a3a927996ef3393e921175fdeb16592/glide2x/cvg/glide/src/glfb.c#L583-L663)
に合わせ、`grLfbWriteColorFormat` は頂点色とは独立して ARGB、ABGR、RGBA、BGRA を選びます。
`grLfbWriteColorSwizzle` は 32 ビット単位でバイト順と上位・下位ワードを入れ替えます。
16 ビットの書き込みでは隣り合う 2 画素の位置も変わります。
画素の展開順は [MAME の Voodoo 実装](https://github.com/mamedev/mame/blob/master/src/devices/video/voodoo.cpp)
とも照合しました。以下はピクセルパイプラインを無効にした場合の動作です。

555 と 1555 では緑が 5 ビットに減ります。以前はロックを解除するたびに画面全体を変換し、
描いていない場所の緑まで 1 段変わる場合がありました。
[変換処理](../../Guest/Windows2000/Glide/lfb.h)はロック時の表現から変化のない画素を
元の RGB565 のまま残します。同じ値で上書きした場合と書かなかった場合は区別できません。
[単体試験](../../Tests/RS/Voodoo2/Glide/lfb.c)で全 65,536 色を照合します。

左上原点の標準 RGB565 はビデオメモリを直接参照します。形式や並びを変える場合は、
ゲストの RAM に 1 行ずつ読み込み、現在の設定に対応する変換表を使います。
ロック解除時に変更のない行は書き戻しません。転送の最後に 1 画素だけ残った場合も、
隣の画素や行末の余白には触れません。
ゲストの `/lfb` と通常版の `--glide-lfb` では、上下の原点、負の行間隔、奇数幅、
バイト境界のずれ、描画状態の保存と復元を含めて 3 解像度で計 294,912 画素を検査します。

同じ Windows 2000 の保存状態から 6 回目の画面切り替えまでに使ったエミュレーション
スレッドの CPU 時間は、Glide 2 で 8.00 秒から 1.88 秒、Glide 3 で 7.88 秒から
1.87 秒になりました。これは画面の読み書きを繰り返す試験で、ゲームの速度とは異なります。
通常版の別試験でも、Metal と CPU の両方で最終表示の 49,152 画素が一致しました。

### 補助バッファと色・深度の同時書き込み

Glide 2 と 3 で `grSstWinOpen` の補助バッファを 1 にし、
[ロック可能な D16](windows2000-dx9.md#0720と0831の深度バッファの読み書き) に対応した
Mac 版と RS-GPU 0.7.20 または 0.8.31 以降を使います。
`GR_BUFFER_AUXBUFFER` の読み書きには ZA16 を使います。表示中のページと背面で
深度を共有します。色を指定するロックとは独立して、上下の原点を選べます。
従来の D16 だけを持つドライバでは、これまでの描画を維持し、深度の直接転送を断ります。

色と深度をまとめる 565_DEPTH、555_DEPTH、1555_DEPTH は 1 画素 4 バイトです。
[Glide 2 のテスト](https://github.com/sezero/glide/blob/a07014523a3a927996ef3393e921175fdeb16592/glide2x/cvg/glide/tests/test12.c#L243-L256)と
[Glide 3 のテスト](https://github.com/sezero/glide/blob/a07014523a3a927996ef3393e921175fdeb16592/glide3x/cvg/glide3/tests/test26.c#L290-L305)に合わせ、
上位 16 ビットを深度、下位 16 ビットを色として扱います。
[Glide 3 のリファレンス](https://www.3dfxglide.com/download/GL3REF.PDF#page=112)では上下が逆ですが、
[MAME の画素展開](https://github.com/mamedev/mame/blob/master/src/devices/video/voodoo.cpp#L1819-L1877)もテストと同じです。
ワードとバイトの入れ替えは分解前に 1 回だけ適用します。
色と深度の両方を取得してから処理し、深度だけの変更では緑の下位ビットを保存します。

`A:\RSGLTEST /aux16` と `A:\RSGL3TST /aux16` は、負の行間隔や奇数番地の転送、
原点の切り替えとロックの入れ子を検査します。その後、書き込んだ深度で三角形を隠し、
全て隠れる列、交互に隠れる列、全て通る列を比較します。
3 解像度、計 6 画面で 49,152 点の深度と 294,912 画素の色を確認します。
通常版の `--glide-aux16` では Mac 側でも最後の 49,152 画素を比較します。
通常版で 0.7.20 と CPU 描画、0.8.31 と Metal 描画を組み合わせ、Glide 2 と 3 を
それぞれ試しました。全 4 通りで 540 面を処理し、深度、色、最終表示が一致しました。
描画拒否と再実行は 0 件です。0.8.30 では深度付きの最初の書き込みで終了し、
続く `/lfb` と `/depth` が両方とも完走しました。

この試験で、描画直後に Windows が `REP MOVSD` でビデオメモリから RAM に転送すると、
Metal の結果が反映される前の行を読めることが分かりました。
[RS のページ転送](../../Patches/NP2kai/0125-rs-nd2-movsd.patch)では、通常のビデオメモリの
読み取りと同様、未完了の書き戻しがあればコピー前に完了させます。

### ピクセルパイプラインを通す書き込み

対応する Mac 版と RS-GPU 0.7.21 または 0.8.32 以降で、Glide 2 と 3 の
`grLfbLock` の書き込み時と Glide 3 の `grLfbWriteRegion` で `pixelPipeline` を
有効にできます。Glide 3 では `grGet(GR_LFB_PIXEL_PIPE, …)` で照会します。
以前の Mac 版やドライバの場合は利用不可となり、通常の直接書き込みは引き続き使えます。

[3dfx の設定処理](https://github.com/sezero/glide/blob/a07014523a3a927996ef3393e921175fdeb16592/glide2x/cvg/glide/src/glfb.c#L282-L357)
に合わせて、書き込み形式に含まれないアルファと深度は `grLfbConstantAlpha` と
`grLfbConstantDepth` で補います。三角形の深度バイアスは適用しません。
クリップ、深度比較、色抜き、アルファテスト、霧、合成、ディザを通し、
色と深度の書き込み許可を別々に適用します。霧や特殊な合成係数については実機との比較が必要です。

[Windows 側](../../Guest/Windows2000/Glide/linear.inc)はロック中だけ動的テクスチャを確保し、
その先頭と描画先をビデオメモリ内の位置で伝えます。Mac 側では、
[書き込みのたびに](../../Sources/NP2Core/rs/nd2_lfb_store.h)
その時点の色と深度を使います。例えば青地にアルファ 128 の赤を重ねると、RGB565 の
結果は 1 回目が `800f`、2 回目が `c007` です。途中で保存して再開した場合も同じです。
画面切り替えの待機中や作業領域が表示ページに重なる場合はロックできません。

[試験](../../Guest/Windows2000/Glide/check-pipe.inc)は `A:\RSGLTEST.EXE /pipe` と
`A:\RSGL3TST.EXE /pipe` で行います。3 解像度で 2 回ずつ、同一画素の重ね書き、
上下の原点、色抜き、アルファ値の境界、クリップ、色と深度の同時書き込み、
個別の書き込み制限を検査します。各 294,912 画素と深度 49,152 点を読み戻し、
通常版の `--glide-pipe` では最終表示の 49,152 画素も照合します。
通常版で 0.7.21 と CPU 描画、0.8.32 と Metal 描画を使い、Glide 2 と 3 の計 4 通りで
各 504 面の描画と上記の照合が完了しました。拒否と再実行は 0 件です。
別途 Glide 3 で最初の合成の直後に Windows 2000 の状態を保存しました。
新しいプロセスで再開したときと中断なしで実行したときの最終画面は一致しました。

### 走査位置と画面の切り替え

対応する Mac 版と RS-GPU 0.7.19 または [RS-GPU 0.8.24](windows2000-dx9.md#0824のglide用走査位置と切り替え間隔) 以降では、
`grBufferSwap(0)` が垂直帰線を待たずに表示先を切り替えます。1 は次の帰線、
2 以上は前回の同期した切り替えから指定した周期数の経過を待ちます。
[Glide 2 の指定範囲](https://github.com/sezero/glide/blob/a07014523a3a927996ef3393e921175fdeb16592/glide2x/cvg/glide/src/gglide.c#L743-L790)
は 0〜255 です。範囲外の要求は受け付けません。

- Glide 2 の `grSstVideoLine`、`grSstVRetraceOn` は仮想画面の行番号と帰線の有無を返します。
  `grSstStatus` の第 6 ビットは帰線中に 0 になり、ほかに表示中のページ、
  処理中のフラグと切り替え待ちの枚数を返します。FIFO の空きは固定値です。
  `grBufferNumPending` は背面バッファが 1 枚なので 0 または 1 です。
- Glide 3 の `grGet` で処理中のフラグと切り替え待ちの枚数を取得できます。
  [GR_VIDEO_POSITION](https://github.com/sezero/glide/blob/a07014523a3a927996ef3393e921175fdeb16592/glide3x/cvg/glide3/src/diget.c#L680-L691)
  は行、列の順に、帰線期間を含めた位置を 32 ビット整数 2 個で返します。
- `grSstIdle` と `grFinish` は描画を送り出し、選択中のページを読み出せるまで待ちます。
  古いドライバと組み合わせた場合、間隔の設定と水平位置の取得はできません。
  行番号と帰線の有無には Direct3D 8 が返す値を使います。

[DLL](../../Guest/Windows2000/Glide/scanout.inc) は読み取り専用の `ExtEscape` で対応を確認します。
1 以外の間隔は、同じ描画コンテキストの次の表示 1 回に限る合図として送ります。
表示が再試行になったときは成功するまで保持し、奥行きやステートブロックには残しません。
表示間隔はゲスト内の 60 Hz が基準です。Mac の画面のリフレッシュレートとは独立です。

`A:\RSGLTEST.EXE /scanout` と `A:\RSGL3TST.EXE /scanout` で 3 解像度の走査位置を検査します。
640×480 では同期の基準となる表示 1 回と、同じ間隔の表示 12 回を 1 組にして、
間隔を 1、2、3、4、0、1 と変えます。Mac 側の通常版の試験では
`--glide-scanout` を指定します。走査の検査後に従来の三角形と画素の照合も行います。

### 表示のガンマ補正

対応する Mac 版と [RS-GPU 0.8.17](windows2000-dx9.md#0817のフルスクリーンガンマ) 以降で使えます。
Glide 2 の `grGammaCorrectionValue` は全色に同じ係数を指定します。
Glide 3 の `guGammaCorrectionRGB` は RGB 別に係数を指定し、`grLoadGammaTable` は
先頭から指定した数の値を置き換えます。範囲外の33個目以降は読みません。
テーブルの長さと精度は `grGet` で取得できます。

[Glide 3 の仕様](https://www.3dfxglide.com/download/GL3REF.PDF#page=121) と Voodoo2 の初期化処理を参考に、
各色32点を8ビットで保持し、白の端点まで線形に補間します。最後の区間は248から255までの7段階で近似します。
係数1では全階調が元に戻ります。Direct3D 8 のフルスクリーンガンマを使い、終了時は保存した表を戻します。
RS-GPU の応答とフルスクリーンガンマの両方を確認できないときは変更しません。

`A:\RSGLTEST.EXE /gamma` と `A:\RSGL3TST.EXE /gamma` では GDI で適用後の値を読み、
色補正前の RGB565 が背面バッファに残ることを6画面、245,760画素で調べます。
Mac 側の `--glide-gamma` 試験では補正と補間を独立に計算し、表示された40,960画素の各色を8ビットで比較します。

### 画素ごとの奥行き

RS-GPU 0.8.14 以降と対応する Mac 版では、Glide 2 と 3 の両方で
奥行き用の 1/W をテクスチャの座標とは別に補間します。
例えば 1/W が 1/8 から 1 まで変化する三角形では、辺の中点の値は 9/16 です。
これを [Voodoo2 の W 形式](voodoo2.md#wバッファでの奥行き)に変換すると 3584 です。
従来の頂点での変換では中点が 6144 になり、手前にあるはずの面が隠れる場合がありました。

| `grDepthBufferMode` | 比較に使う値 | 通過時に書き込める値 |
| --- | --- | --- |
| 1 / 2 | 補間後の Z / W に符号付きの `grDepthBiasLevel` を加え、0～65535 に収めた値 | 左と同じ |
| 3 / 4 | `grDepthBiasLevel` の下位 16 ビットを符号なしで読んだ値 | バイアスを加えない Z / W |

DLL は補助面を開いたときに表示ドライバへ [ExtEscape](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/winddi/nf-winddi-drvescape)
で問い合わせます。Mac 側も対応を返したときに限り、変換済み頂点と D16 の組み合わせで
描画ごとにモードと比較値を渡します。別の描画やプロセスに設定を残しません。
古い表示ドライバや本体では頂点での換算を続けます。その場合は固定値での比較に対応しません。
補間には浮動小数点数を使うため、実機の固定小数点演算とは境界で差が出る可能性があります。

### 距離に応じた霧

Glide 2 と 3 の両方で `guFogGenerateLinear`、`guFogGenerateExp`、`guFogGenerateExp2` と
`guFogTableIndexToW` を使えます。[64 個の距離](https://www.3dfxglide.com/download/GL3REF.PDF#page=199)は
等間隔ではありません。例えば添字 0、4、8、60 では W が 1、2、4、32,768 になります。
[指数型と指数二乗型](../../Guest/Windows2000/Glide/fog.h)では
密度と W の積を x として、それぞれ 1 − exp(−x)、1 − exp(−x²) を求めます。
[公開実装](https://github.com/sezero/glide/blob/a07014523a3a927996ef3393e921175fdeb16592/glide2x/cvg/glide/src/gu.c#L213-L295)と同様に
最後の距離で 255 になるように調整し、端数を切り捨てます。密度 0 の場合は全要素を 0 にします。

対応する Mac 版と RS-GPU 0.7.28 または 0.8.44 以降で、3 種類の Glide DLL が
[画素ごとの霧](https://www.bitsavers.org/components/3dfx/Voodoo1_SST-1_Spec_r1.61_199912.pdf#page=38)
に対応します。三角形の頂点から画素の位置での 1/W を求め、16 ビットの W に換算します。
上位 6 ビットで表の位置を決め、次の 8 ビットで隣の値と補間します。深度比較や
テクスチャ座標の補正に使う値とは独立しています。Glide 3 の明示的な霧の座標も使えます。
アルファ値や Z を使う場合は、補間した値から 8 ビットの濃さを求めます。
[複数回の描画を重ねる場合](https://www.bitsavers.org/components/3dfx/Glide_Reference_Manual_2.4_199707.pdf#page=51)は、
`GR_FOG_ADD2` で元の色を減衰させた分だけを、`GR_FOG_MULT2` で霧の色の分だけを出力します。
画面メモリへの直接書き込みでも、ピクセル処理を有効にすると同じ合成式を使います。

[DLL](../../Guest/Windows2000/Glide/draw.inc) は表示ドライバへの問い合わせに成功した場合だけ、
三角形で未使用の点サイズ欄に霧の座標を入れます。表は頂点シェーダー定数 80〜87 に
2 バイトずつ格納します。[ドライバ](../../Tests/RS/RS2D/XPDM/commands8.inc) が描画時に
64 バイトへ戻し、[Mac 側](../../Sources/NP2Core/rs/voodoo2/queue8.h) が描画ごとに複製します。
以前の Mac 版や表示ドライバでは従来どおり頂点で表を引きます。実機とは補間精度に差があり、
隣接値の差が大きい表や減少する表には、アプリが渡した値をそのまま使います。

[Mac の試験](../../Tests/RS/Voodoo2/Glide/layout.c)では 185 通りの正の密度で 2 種類の指数型を
標準数学ライブラリと照合します。Windows 2000 では青い面に赤い霧を掛け、
重み 161 と 109 の 2 色を確認します。Glide 3 では同じ距離になるようクリップ座標の W を変え、
頂点色の形式も切り替えます。試験用の EXE と DLL は同じビルドのものを使ってください。

Windows 2000 では `A:\RSGLTEST.EXE /fog`、`A:\RSGL3TST.EXE /fog`、
`A:\RSGL21.EXE /fog` で検査します。通常版の試験は `--glide-api` に 2、3、21 の
いずれかを指定し `--glide-fog` を付けます。2 と 3 は各 6 画面、393,216 画素です。
追加の 24 区画では 16 段階の距離、切り抜き、2 個の TMU、表の切り替えと状態復元を確認します。
アルファ値と Z の区画は上半分を三角形、下半分を直接書き込みで描きます。
初期版は赤い面に青の霧を掛けて前面と背面を確認し、6 画面、104,448 画素を照合します。

### 3df ファイルからの読み込み

初期版を含む 3 種類の DLL で [3df ファイルの読み込み手順](https://www.bitsavers.org/components/3dfx/Glide_Programming_Guide_3.0_199806.pdf#page=137)
を使えます。`gu3dfGetInfo` が返す大きさは、最小の段まで詰めた画像のバイト数です。
TMU に確保する大きさやパレットの分は含みません。呼び出し側で画像用のメモリを確保し、
`gu3dfLoad` で画像と変換表を読み込みます。Glide 3 では LOD と縦横比を対数で返します。

[3dfx の書き出し処理](https://github.com/sezero/glide/blob/a07014523a3a927996ef3393e921175fdeb16592/swlibs/texus/lib/write.c#L172-L255)
に合わせて、4 行のヘッダーに続く 16 ビットの色、NCC 表の係数、32 ビットのパレットを
ビッグエンディアンとして読みます。画像内の CR、LF、0x1A はそのまま扱います。
対象は v1 系の最長辺 256 以下、縦横比 1:8 から 8:1 の 13 形式です。
Windows 内でファイルを読み、画像の長さと形式を再確認してからアプリのメモリに移します。
画像や表が短い場合、問い合わせ時から形式や大きさが変わった場合は失敗を返します。

`/3df` ではテスト用 EXE と同じ場所にある `RS*.3DF` 5 個を使います。
試験ディスクの作成時に生成する小さな画像で、ゲームには不要です。
`RSGLTEST` と `RSGL3TST` は RGB565 の横長画像、最小の 1×1、縦長の P8、
AP88、YIQ、AYIQ を描画し、各 294,912 画素を照合します。`RSGL21` は
5 個を読み込み、RGB565 の最初の画素を描画に使い、計 104,448 画素を調べます。
Mac 側は `--glide-3df` と `--glide-api` で指定します。

### Glide 2 のテクスチャ管理

`GLIDE.DLL` と `GLIDE2X.DLL` では [guTex 系の関数](https://www.gamers.org/dEngine/xf3D/glide/glideref.htm)
で画像を番号で管理できます。`guTexAllocateMemory` が返す番号は 0 から始まり、失敗時は
`0xffffffff` です。[割り当ての規則](https://github.com/sezero/glide/blob/a07014523a3a927996ef3393e921175fdeb16592/glide2x/cvg/glide/src/digutex.c#L74-L228)
に合わせ、TMU ごとに 4 MiB のメモリを管理し、1 枚の画像が 2 MiB の境界をまたがないようにします。
番号はボード全体で 1,024 個までです。`guTexMemQueryAvail` は残りのバイト数を返します。

`guTexDownloadMipMap` は画像と必要な NCC 表をコピーします。パレットは `grTexDownloadTable`
で指定します。`guTexDownloadMipMapLevel` は 1 段ずつ転送し、読み取り位置をその段の画像の直後に
進めます。偶数段と奇数段を別々に転送する場合も、アプリのメモリでは全段が隙間なく並びます。
`guTexChangeAttributes` では −1 の項目を維持し、最初の割り当てに収まらない変更を拒否します。

`guTexGetMipMapInfo` で 196 バイトの情報を参照できます。`guTexSource` で選択した番号は
`guTexGetCurrentMipMap` で取得できます。`grGlideGetState` は選択した番号と描画設定を保存します。
`guTexMemReset` 後に描画設定を戻しても、解放した割り当ては復活しません。
直接アドレスを指定する `grTexSource` と併用するときは、使用中のアドレスが重ならないようにします。

`RSGL21` と `RSGLTEST` の `/3df` では、RGB565 の 4×2、2×1、1×1 を別々に転送して
読み取り位置を調べます。さらに全段を黒で初期化し、先頭の段だけを更新して描画結果を調べます。
[Mac 側の試験](../../Tests/RS/Voodoo2/Glide/texmem.c)は 11,466 通りの割り当てと、
対象の段がない 819 通り、2 個の TMU、メモリと番号の上限を検査します。

### テクスチャを 4 か所に分けて置く

初期版、Glide 2、Glide 3 で `grTexMultibase` と `grTexMultibaseAddress` を使えます。
[Glide 2.4 の資料](https://www.bitsavers.org/components/3dfx/Glide_Reference_Manual_2.4_199707.pdf#page=106)
と [Glide 3 の資料](https://www.bitsavers.org/components/3dfx/Glide_Programming_Guide_3.0_199806.pdf#page=132)
に従い、最長辺が 256、128、64、32 以下の 4 組に分けます。
範囲の番号は Glide 2 では 0、1、2、3、Glide 3 では 3、2、1、0 の順です。

各組を `grTexDownloadMipMap` などで個別に転送し、組ごとの先頭を設定します。
先頭は 8 バイト境界とし、各組が 2 MiB 境界をまたがないようにします。
`grTexSource` が書き換える先頭は 256 の組だけです。残りは分割を無効にしても保持します。
偶数段または奇数段だけを使うときは、その段を含む組だけが必要です。
連続配置に戻したときに画像全体が収まらない場合は、アドレスの変更か再度の分割まで読み出しません。
`grGlideGetState` と `grGlideSetState` は、この切り替え途中の状態も保存・復元します。

`A:\RSGLTEST.EXE /multibase` と `A:\RSGL3TST.EXE /multibase` は、
アドレス 0 とバンクの末尾、部分更新、状態復元、2 個の TMU の独立性を調べます。
各 6 画面で 393,216 画素を照合します。Mac 側の通常版試験には `--glide-multibase` を使います。
初期版では `RSGL21.EXE` のアルファ判定で 1×1 の画像の格納先を切り替えます。
[単体試験](../../Tests/RS/Voodoo2/Glide/multibase.c)は 11,466 通りの配置、30,030 段のアドレス、
1,048,576 通りのレジスタの保存・復元を検査します。

### Glide 2 の合成関数と平面ポリゴン

`GLIDE.DLL` と `GLIDE2X.DLL` は [色とアルファの指定](https://github.com/sezero/glide/blob/a07014523a3a927996ef3393e921175fdeb16592/glide2x/cvg/glide/src/gu.c#L56-L186)
に `guColorCombineFunction` と `guAlphaSource` を使えます。
`grConstantColorValue4` で指定した RGB は `ITRGB_DELTA0` と
`TEXTURE_TIMES_ITRGB_DELTA0` で頂点色の代わりに使います。
[RGB の傾きをゼロにする処理](https://github.com/sezero/glide/blob/a07014523a3a927996ef3393e921175fdeb16592/glide2x/cvg/glide/src/gdraw.c#L1098-L1126)
に合わせて、アルファと `grConstantColorValue` の値は独立に扱います。
この RGB とモードは `grGlideGetState` で保存でき、以前に保存した状態からも復元できます。

`grTexCombineFunction` と `guTexCombineFunction` は同じ設定を使います。
2 個の TMU での加減算、乗算、通過、単色、片方の画像を使う設定を検査しています。
細部強調と LOD 小数部での合成は、下記の RS-GPU 0.7.27 または 0.8.39 以降で使えます。
`grDrawPlanarPolygon`、`grDrawPlanarPolygonVertexList`、
`guDrawPolygonVertexListWithClip` は凸多角形を三角形に分けて切り抜きます。

`A:\RSGLTEST.EXE /legacy` は 17 種類の色合成、7 種類のテクスチャ合成、
4 種類のアルファ指定、状態復元と半分だけ見える四角形を含む 6 画面で
442,368 画素を検査します。Mac 側の `--glide-legacy` は最後の 73,728 画素を照合します。

### フレームバッファの色合成

[`grColorCombine` と `grAlphaCombine` の式](https://www.bitsavers.org/components/3dfx/Glide_Reference_Manual_2.4_199707.pdf#page=29)を
[共通のコード](../../Guest/Windows2000/Glide/combine.h)で扱います。RGB とアルファは別々に入力元を選びます。
例えば、緑の頂点色とマゼンタのテクスチャを一定のアルファ値 128 で混ぜるとき、
緑成分の途中の計算は負になります。ここで 0 に丸めると緑が残りすぎます。
1 段で計算できる場合は Direct3D 8 の固定機能を使い、
符号を保った差の積和などには[ピクセルシェーダー 1.1](../../Guest/Windows2000/Glide/program.h)を使います。
深度をアルファ入力に指定した場合は頂点の Z の上位 8 ビットを補間します。
元のチップの固定小数点演算や、画素ごとに補間した Z の切り捨てとは差が出る場合があります。

`Scripts/test-rs-glide --sanitize` は 228,096 通りの入力で DLL の生成した命令を
RS-GPU のデコーダーと画素演算に通し、別に計算した式の値と比べます。
うち固定機能を使える 69,883 通りは 1 段の演算とも比較します。
必要な属性だけを頂点から読むため、例えばアルファテストもブレンドも使わない場合でも
RGB が頂点のアルファを参照すれば、その入力は残します。

### 2 枚のテクスチャを使う描画

RS-GPU 0.8.3 以降でピクセルシェーダー 1.4 を使える場合は 2 個の TMU を報告します。
それ以前の環境では従来どおり 1 個です。2 個のときは
[`grTexCombine`](https://www.bitsavers.org/components/3dfx/Glide_Reference_Manual_2.4_199707.pdf#page=90)
を TMU 1、TMU 0 の順で計算してからフレームバッファの色合成に進みます。
TMU ごとにテクスチャのアドレス空間、フィルター、折り返し、パレットとキャッシュを分けています。
Glide 3 のパレット更新は両方に適用します。係数は定数、テクスチャの色、
自身と前段のアルファ、およびそれぞれの反転に対応します。
RS-GPU 0.7.27 または 0.8.39 以降では、LOD の小数部とディテール係数も使えます。
それ以前はこの 2 種類の係数を 0 として扱います。実機の各段の丸めは再現していません。

Glide 2 は [`grHints`](https://www.bitsavers.org/components/3dfx/Glide_Reference_Manual_2.4_199707.pdf#page=59)、
Glide 3 は `grVertexLayout` で S、T、逆数 W を個別に指定できます。
TMU 1 を使うときは各組を独立に補間し、
[`texld` の射影除算](https://learn.microsoft.com/en-us/windows/win32/direct3dhlsl/texld---ps-1-4)を使います。
TMU 0 の単純な読み出しだけで済む場合は従来の頂点形式を維持します。

[合成処理](../../Guest/Windows2000/Glide/tmupipe.h)は RGB とアルファの独立な命令を同時に実行します。
テクスチャの色をキーにする場合は、前段の 8 命令枠のうち最大 3 枠で RGB を計算し、
残りの 5 枠で一致を判定します。後段に引き継がれないアルファは必要な場合に再取得します。
[ネイティブ試験](../../Tests/RS/Voodoo2/Glide/test-textures.inc)では 513,664 通りを比較します。

### テクスチャのアルファによる照明の切り替え

Glide 2.1、2、3 の `grAlphaControlsITRGBLighting` はピクセルシェーダー 1.4 を使います。
[Voodoo2 の fbzColorPath](https://www.bitsavers.org/components/3dfx/Voodoo2_Spec_r1.16_199912.pdf#page=37)
に従い、テクスチャの合成と反転を終えたアルファの最上位ビットを見ます。
0〜127 なら頂点色、128〜255 なら固定色を RGB のローカル入力に使います。
アルファテストの入力とクロマキーの色の選択は変えません。
濃度を浮動小数点で計算したときは 0.5 以上で固定色を選びます。

`RSGL21.EXE` はアルファ 127 と 128、反転、無効化、保存状態からの復元を検査します。
`RSGLTEST /pair` と `RSGL3TST /pair` は 2 個の TMU を使い、
頂点色のクロマキーと照明の切り替えを同時に検査します。

### YIQ と AYIQ の圧縮テクスチャ

Glide 2.1、2、3 で YIQ 4:2:2 と AYIQ 8:4:2:2 を扱います。
ここでの 4:2:2 はテクセルの 8 ビットを輝度 4 ビット、色差 2 ビットずつに分ける形式です。
[Voodoo2 の NCC 変換表](https://www.bitsavers.org/components/3dfx/Voodoo2_Spec_r1.16_199912.pdf#page=85)
は各色の輝度に符号付き 9 ビットの色差を 2 回加えてから 0〜255 に制限します。
AYIQ はさらに上位 8 ビットをアルファに使います。

[DLL の変換処理](../../Guest/Windows2000/Glide/ncc.h) は
[GuNccTable](https://github.com/sezero/glide/blob/a07014523a3a927996ef3393e921175fdeb16592/glide2x/cvg/glide/src/glide.h#L654-L660)
の末尾 12 ワードから 256 色を求めます。Glide 2.1 と 2 は TMU ごとに、3 は両方に同じ表を指定します。
表の切り替えでは展開済みの画像を再利用できます。表を書き換えたときは、変更前の描画を先に確定し、
その表に依存する画像を次に使うときに展開し直します。状態の保存・復元はどちらの表を使うかを記録します。
表の内容はテクスチャと同じく TMU に残ります。

通常版では `--glide-api 2 --glide-ncc` または `--glide-api 3 --glide-ncc` で、
ゲストからは `A:\RSGLTEST /ncc` または `A:\RSGL3TST /ncc` で試せます。
[試験](../../Guest/Windows2000/Glide/check-ncc.inc)では、同じアドレスでの切り替え、
変換表の一部だけの更新、透明度 127 と 128、2 個の TMU の加算を含めて各 294,912 画素を調べます。

### Glide 3 の 6 ビットパレット

[PALETTE6666](https://www.bitsavers.org/components/3dfx/Glide_Programming_Guide_3.0_199806.pdf#page=167)
は通常の P8 テクスチャに半透明の色を使う拡張です。
`grTexDownloadTable` と `grTexDownloadTablePartial` の種類に
`GR_TEXTABLE_PALETTE_6666_EXT` を指定します。各色と透明度の上位 6 ビットを
[1 項目 24 ビットで保持](../../Guest/Windows2000/Glide/palette.h)します。
部分更新で表の種類を変えた場合も、変更しなかった項目は同じ 24 ビットを
新しい形式で読みます。通常の 8 ビット RGB パレットを使うと P8 の色は不透明になります。

`A:\RSGL3TST /palette` または `--glide-api 3 --glide-palette` で
透明度と色の展開、部分更新、両方の TMU での切り替えを確認できます。
3 解像度と 2 回の描画で 294,912 画素です。

### ミップレベルの補正とディザ

Glide 3 では `grEnable(GR_ALLOW_MIPMAP_DITHER)` でディザを許可してから `grTexMipMapMode` を呼びます。
許可していないときの `GR_MIPMAP_NEAREST_DITHER` は `GR_MIPMAP_NEAREST` と同じ動作です。
許可の切り替えだけでは現在のフィルターは変わりません。Glide 2 では直接指定できます。

Glide 2・3 の [`grTexLodBiasValue`](https://www.bitsavers.org/components/3dfx/Glide_Reference_Manual_2.4_199707.pdf#page=101)
は TMU ごとに −8～+7.75 の範囲で 1/4 段単位の補正を設定します。
設定はフィルターを切り替えても保持され、`grGlideGetState` と `grGlideSetState` で保存・復元できます。
両 DLL と RS-GPU 0.8.19 以降、対応する Mac 版の組み合わせで次の処理が有効になります。

| `grTexMipMapMode` の指定 | 選択方法 |
| --- | --- |
| `GR_MIPMAP_DISABLE` | 最も大きい画像を選びます。 |
| `GR_MIPMAP_NEAREST` | 補正した LOD の小数部を切り捨てます。 |
| `GR_MIPMAP_NEAREST_DITHER` | 画面座標から求めた 4×4 のしきい値を加えてから切り捨てます。 |

表の後ろ2つは `lodBlend` が偽の場合です。真の場合は Direct3D 8 の三線形補間を使います。
ディザを加える順序は [MAME の Voodoo 描画処理](https://github.com/mamedev/mame/blob/master/src/devices/video/voodoo_render.cpp)
とも照合しました。RS-GPU 0.8.18 では補正と通常のミップ選択を使い、ディザを省きます。
補正機能を持たないドライバには専用の指定を送りません。

`A:\RSGLTEST.EXE /lod` と `A:\RSGL3TST.EXE /lod` では、それぞれ 3 解像度で 294,912 画素を検査します。
Mac 側の `--glide-lod` では座標の偶奇から独立に算出した 49,152 画素と比較します。
最後の区画では TMU 0 の白い 1×1 画像と、TMU 1 のディザで選んだ赤または緑を乗算します。

### 細部の強調と2個のTMUでの合成

対応する Mac 版と RS-GPU 0.7.27 または 0.8.39 以降で
[`grTexDetailControl`](https://www.gamers.org/dEngine/xf3D/glide/glideref.htm)、
`DETAIL_FACTOR`、`LOD_FRACTION` とそれぞれの補数を使えます。
2 個のテクスチャユニット（TMU）で座標と遠近補正を独立に扱います。

- 細部強調では、最長辺が 256 の画像を基準にした LOD を使います。
  関数仕様に合わせてサンプラーの補正を加える前に差を取り、負なら 0 にします。
  指定した 2 のべき乗を掛け、8 ビットの上限で止めます。
  [Voodoo2 の tDetail の説明](https://www.bitsavers.org/components/3dfx/Voodoo2_Spec_r1.16_199912.pdf#page=84)
  の式には `max` とあります。ここでは `detailMax` を最大値とする関数仕様を採用しました。
- 縮小画像の合成では、補正、ディザ、上下限を適用した後の小数部を 8 ビットで取り出します。
  三線形補間では絶対 LOD の偶奇で重みが入れ替わります。別々の TMU に偶数段と奇数段を
  転送した場合は、各 TMU が実際に持つ段を参照します。全段を同じ TMU に転送して
  [2 回に分ける方法](https://github.com/sezero/glide/blob/a07014523a3a927996ef3393e921175fdeb16592/glide2x/cvg/glide/tests/test20.c#L211-L295)
  では、各回の描画で係数から対象の段を選びます。

`RS8_GLIDE_TMU_QUERY` への応答を確認してから、Glide のシェーダーで使わない境界色欄に
設定を渡します。ドライバは専用の印が付いた投影済みの `ps_1_4` 描画の送信中だけ
固定機能の色演算欄にその値を転記します。状態ブロックと通常の Direct3D 描画には持ち越しません。
古い本体と組み合わせると従来の合成を使います。

`A:\RSGLTEST.EXE /detail` と `A:\RSGL3TST.EXE /detail` は、細部の係数、上限値、状態復元、
アルファ判定、偶数段と奇数段、全段からの選択を各 6 画面、393,216 画素で調べます。
フィルタや合成方法を変えずに画像だけを切り替えたときの先頭段と偶奇も確認します。
DDI 8 と DDI 9 で確認しました。Mac 側では `--glide-detail` を使います。
DDI 9 と署名済み通常版の組み合わせでは、Glide 2 と 3 で最終表示の 65,536 画素が
それぞれ一致し、各 792 面を Metal で処理しました。描画拒否と再実行は 0 件です。
[CPU と Metal の比較](../../Tests/RS/RS2D/XPDM/test-metal-ps8.inc)には
奥行きの異なる 2 枚のテクスチャ、合成、再実行が含まれます。
実機の Voodoo2 と画素単位で比較した値ではありません。

### Glide 3 の鏡面反復

対応する Mac 版と RS-GPU 0.8.13 以降の組み合わせでは、`grGetString(GR_EXTENSION)` が
[`TEXMIRROR`](https://github.com/sezero/glide/blob/a07014523a3a927996ef3393e921175fdeb16592/glide3x/cvg/glide3/src/diget.c#L745)
を返します。ウインドウを開く前にも確認できます。
`grTexClampMode` で [`GR_TEXTURECLAMP_MIRROR_EXT`](https://github.com/sezero/glide/blob/a07014523a3a927996ef3393e921175fdeb16592/glide3x/cvg/glide3/src/gtex.c)
を指定すると、テクスチャの端で画像を折り返します。横と縦、1 枚目と 2 枚目でそれぞれ指定できます。
Direct3D 8 が反転に対応していない環境では拡張を公開しません。

### クロマキー

`grChromakeyMode` を有効にすると、[色合成の前の other の RGB](https://www.bitsavers.org/components/3dfx/Glide_Reference_Manual_2.4_199707.pdf#page=26)
を `grChromakeyValue` の指定色と比較します。アルファは比較しません。
全成分が一致する画素は色も奥行きも更新しません。固定色の一致は描画の送信前に判定します。

RS-GPU 0.8.3 以降でピクセルシェーダー 1.4 を使える場合は、頂点色とテクスチャにも対応します。
古い環境ではこの 2 種類の比較を省略します。各成分を 8 ビットに丸めたときの一致を
前段で計算し、後段の [texkill](https://learn.microsoft.com/en-us/windows/win32/direct3dhlsl/texkill---ps)
で一致した画素を捨てます。頂点色は前段で直接読めないため、比較する範囲の下限と上限からの
差を別々のテクスチャ座標に入れます。三角形の頂点ごとに逆数 W の影響を打ち消すことで、
同時にテクスチャを遠近補正しても頂点色の境界を画面上で保ちます。
ネイティブ試験ではアルファの違い、RGB の 1 段階の差、逆数 W が 4,096 倍違う三角形を検査します。
線形フィルターの中間色を浮動小数点で直接キーから引くと、8 ビットに丸めた色が一致しても
比較結果が違うことがあります。各値に丸められる最小の単精度数を調べ、
下限を含み上限を含まない範囲で比較します。255 は 1.0 を含みます。
255 個の境界とそれぞれの直前の値を RS-GPU の実際の丸め処理と照合します。隣の色、反転、境界の前後を含む
[13,749 件の試験](../../Tests/RS/Voodoo2/Glide/combine.c)で不一致が 1,338 件から 0 件になりました。

### Windows 2000 上の描画試験

Mac から起動試験を行う場合は、上記のドライバを導入して正常に終了した HDD を指定します。
ゲームは不要です。テストは一時複製だけで実行します。

```sh
Scripts/test-rs-app-win2000 --app "$APP" --disk "$HDI" --display rs-gpu --pci \
  --memory-mb 256 --cpu-multiplier 96 --issue --slice 4 --audio-buffer-ms 100 \
  --frames 16600 --fast-until 12900 --glide-fd 13600 --llvm-mingw "$LLVM" \
  --glide-api 2 --rsdx8-renderer metal
```

ゲストでは 3 解像度で各 2 フレームを描き、背面バッファから読んだ 245,760 画素を検査します。
Mac でも最後の表示から 40,960 画素を独立に照合します。
`--glide-api 3` に変えると Glide 3 を、`--rsdx8-renderer cpu` に変えると CPU 経路を検査できます。
`--glide-key` を追加すると、ゲストの試験に `/key` を渡し、透明な画素の奥の描画や
反転したテクスチャも含めて 294,912 画素、Mac 側で 49,152 画素を検査します。
`--glide-pair` を追加すると、ゲストの試験に `/pair` を渡し、上記のクロマキーに加えて
同一アドレスに置いた 2 枚の画像、座標と逆数 W の独立指定、片側の部分転送、
状態復元、クリップと複合演算を検査します。ゲストで 393,216 画素、Mac 側で 65,536 画素です。
この 2 種類の追加試験にはピクセルシェーダー 1.4 が必要です。
`--glide-api 3 --glide-mirror` で `RSGL3TST.EXE /mirror` を実行すると、
上記 2 種類に加え、負の座標、端の補間、状態復元、2 枚目の射影座標で折り返しを検査します。
ゲストで 442,368 画素、Mac 側で 73,728 画素です。
`--glide-depth` は単独で指定します。両 API で `/depth` を渡し、符号付きの加算、
上下限での飽和、固定値比較後の深度書き込み、傾いた Z と複数の指数をまたぐ W を
ゲストで 294,912 画素、Mac 側で 49,152 画素検査します。
これらは再現可能な小規模の描画試験です。実際のゲームではタイトルの欠けや残像、
移動中の描画、メニューへの復帰、終了後の解像度と設定の復元を別途確認します。
