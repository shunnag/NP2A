NP2A-RS  Windows 2000 用 Glide 互換 DLL（実験版）

PC-98 用 Windows 2000 に DirectX 8.1b と RS-GPU 0.7.12 以降を導入して
から、複製した HDD で試してください。追加の Voodoo2 は不要です。
このディスクにゲーム、Windows、DirectX、3dfx のソフトは含まれません。
初期の Glide 2.1、Glide 2、Glide 3 の一部を、ゲストの Direct3D 8 に変換します。

最初にフロッピーから使いたい版の描画試験を実行します。
  初期版   GLIDE.DLL    RSGL21.EXE (0.7.24 または 0.8.35 以降)
  Glide 2  GLIDE2X.DLL  RSGLTEST.EXE (GTA2 はこちら)
  Glide 3  GLIDE3X.DLL  RSGL3TST.EXE
           /window  1024x768 のデスクトップ上でウインドウ表示を確認
           32 ビットでは RS-GPU DDI 9 0.8.127 以降が必要です。
各解像度の検査後、元の画面に戻って PASS が出れば試験は完了です。
初期版は 2 枚と 3 枚で画面メモリの読み書きと色合成を検査します。
0.7.25 または 0.8.36 以降と対応する本体では、初期版の全 14 解像度を
A:\RSGL21.EXE /modes で検査できます。完了時は 28 画面、487424 画素です。
0.7.26 または 0.8.37 以降と対応する本体では、画面への書き込み途中の色と
深度を A:\RSGL21.EXE /read で検査できます。完了時は 6 画面、141318 画素です。
0.7.30 または 0.8.50 以降と対応する本体では、初期版の grSstOpen で
平滑化を指定すると、表示時に横 4 画素の色を使ってディザを和らげます。
Glide 3 では grEnable と grDisable で平滑化を切り替えます。
実機の近似です。旧版の組み合わせでは指定を無視して表示します。
A:\RSGL21.EXE /smooth は平滑化を切り替え、ゲームから読み出す色が
変わらないことを検査します（6 画面、202752 画素）。Glide 3 用の
A:\RSGL3TST.EXE /smooth では設定の保存と復元も行います（6 画面、344064 画素）。
どちらも表示色は Mac 側で検査します。

3 種類とも /aa で点、線、三角形、多角形の輪郭を検査します。
左上と左下の原点で、裏面を消す設定と輪郭の向きも確認します。
三角形 32 面のうち 20 面を描き、面積がゼロの 1 面を加えた後も描いた数が
変わらないことを調べます。存在しないボードを選んだときの通知も検査します。
矩形を指定した後で原点を変え、消去と描画の両方に反映されることを調べます。
初期版は 141312 点、Glide 2 と 3 は各 282624 点です。色と奥行きを含みます。
例  A:\RSGLTEST.EXE /aa

Glide 3 では grEnable(GR_AA_ORDERED) で点、線、独立した三角形の
平滑化を有効にできます。ストリップ、ファン、多角形の輪郭には適用しません。
元の頂点の透明度や合成方法で見え方が変わります。実機との比較は未実施です。

初期版と Glide 2 では /clip で画面外に頂点がある図形を検査できます。
全画面と小さな矩形で色と深度を読み戻します。初期版は 129024 点、
Glide 2 は 270336 点です。
例  A:\RSGL21.EXE /clip
    A:\RSGLTEST.EXE /clip

3 種類とも /3df を付けると同じフォルダの RS*.3DF を読み込みます。
例  A:\RSGLTEST.EXE /3df
画像は試験専用です。ゲームのフォルダへのコピーは不要です。
Glide 3 はさらに RS8888.3DF の ARGB8888 を 512x64 と 256x32 で読みます。
最大 256 のドライバでは小さい方の画像だけを描画に使います。
初期版と Glide 2 の /3df では guTex 系のメモリ割り当て、1 段だけの
更新、ハンドルと描画設定の保存・復元も検査します。
guTexCreateColorMipMap は赤・緑・青・白・黒を繰り返す RGB565 の
9 段を生成します。256x256 から 1x1 まで計 174762 バイトです。
使用後は呼び出し側が MSVCRT.DLL の free で解放してください。
初期版と Glide 2 の /mp では 2 枚のテクスチャを複数回の描画で合成し、
色、深度、霧、描画設定の復元を検査します。
例  A:\RSGL21.EXE /mp
    A:\RSGLTEST.EXE /mp
初期版は 129024 点、Glide 2 は 270336 点です。
以下のオプションは特記のない限り Glide 2 と 3 用です。DLL の名前は変更しないでください。
FAIL の場合はエラーの出た項目、位置と色の値を控えてください。
RGB565 のディザは起動時に 4x4 です。grDitherMode は 2x2 と無効も選べます。
RS-GPU 0.7.34 または 0.8.61 以降と対応する本体で /dither を実行すると、
初期値、切り替え、状態の復元、色の書き込み禁止、半透明の合成を検査します。
初期版は 110592 点、Glide 2 と 3 は各 251904 点です。旧ドライバでは
両方の行列が D3D の通常のディザに置き換わります。
例  A:\RSGLTEST.EXE /dither

RS-GPU 0.7.38 または 0.8.67 以降と対応する Mac 版で /alpha を使えます。
深度を使わないダブルバッファで補助面にアルファ値を保存し、次の描画で
参照します。初期版は 116736 点、Glide 2 と 3 は各 258048 点です。
例  A:\RSGL21.EXE /alpha
    A:\RSGLTEST.EXE /alpha
    A:\RSGL3TST.EXE /alpha

以下の 0.8 系は DDI 9 用です。DDI 8 用の 0.7.38 でも対応する Mac 版なら
すべての追加試験を行えます。0.8 系から戻す場合は更新前の複製を使います。
RS-GPU 0.8.3 以降でピクセルシェーダー 1.4 が使える場合は、末尾に
 /key を付けるとクロマキーと奥行きの検査も行えます。
 /pair ではさらに 2 枚のテクスチャの同時使用と、テクスチャのアルファ値で
 頂点色と固定色を選ぶ処理を検査します。RSGL21.EXE でも 127 と 128 の境界を検査します。
例  A:\RSGLTEST.EXE /pair
Glide 2 の /legacy は色とアルファの合成、固定色、状態の復元、ポリゴンを検査します。
例  A:\RSGLTEST.EXE /legacy
Glide 2 と 3 の /detail は、距離に応じた細部の強調、偶数・奇数の縮小画像の合成と
転送した段の幅に合わせた補間を検査します。
対応する Mac 版と RS-GPU 0.7.27 または 0.8.39 以降が必要です。
例  A:\RSGLTEST.EXE /detail
それぞれ 6 画面、442368 画素を照合します。
/fog は画素ごとの霧と、複数回の描画で使う合成を検査します。
対応する Mac 版と RS-GPU 0.7.28 または 0.8.44 以降が必要です。
例  A:\RSGLTEST.EXE /fog
例  A:\RSGL3TST.EXE /fog
初期版では A:\RSGL21.EXE /fog で前面と背面の色を検査できます。
Glide 2 と 3 の /multibase では、縮小画像を 4 か所に分けて配置し、
切り替え、部分更新と状態復元を検査します。2 個の TMU が必要です。
例  A:\RSGL3TST.EXE /multibase
初期版では RSGL21.EXE の通常の試験に含まれます。
 /ncc は YIQ と AYIQ の変換表、透明度、書き換え、2 個の TMU を検査します。
例  A:\RSGL3TST.EXE /ncc
Glide 2 と 3 でそれぞれ 6 画面、294912 画素を照合します。
Glide 3 の /mirror は両方のテクスチャの鏡面反復も検査します。
対応する Mac 版と RS-GPU 0.8.13 以降が必要です。
例  A:\RSGL3TST.EXE /mirror
Glide 3 の /palette は PALETTE6666 と通常の RGB パレットの切り替えを検査します。
例  A:\RSGL3TST.EXE /palette
Glide 3 の /pointcast は TMU 別のパレットと NCC 変換表の更新、選択を検査します。
例  A:\RSGL3TST.EXE /pointcast
Glide 3 の /uma は TEXUMA による 32 MiB の共有と 16 MiB ずつの割り当てを
切り替え、部分転送、境界、個別のパレットと状態復元を検査します。
例  A:\RSGL3TST.EXE /uma

Glide 3 の /big は 2048x2048 の左上と中央、右下、12 段の縮小、偶数段と奇数段、
共有した上位 16 MiB の分割配置と復元、細部の強調を調べます。6 画面、442368 画素です。
対応する Mac 版と RS-GPU 0.8.101 以降が必要です。
例  A:\RSGL3TST.EXE /big
Glide 3 の /combine は COMBINE で符号付きの加算、乗算、倍率、反転、透明度、
2 個の TMU と従来の命令の併用を検査します（6 画面、393216 画素）。
対応する Mac 版と RS-GPU 0.7.50 または 0.8.89 以降が必要です。
例  A:\RSGL3TST.EXE /combine
未対応の本体やドライバには /nocombine を使います。拡張機能が通知されず、
従来の描画ができることを検査します。
Glide 3 の /fog は FOGCOORD の通知と、Q とは独立した霧の座標も確認します。
Glide 3 の /range は CHROMARANGE の両端、奥行き、直接書き込みと 2 個の TMU を検査します。
RS-GPU 0.7.44 または 0.8.75 以降と対応する Mac 版が必要です。
Glide 3 の /texchroma は TMU ごとの RGBA 置換、補間、部分更新と状態復元を調べます。
RGB565 と ARGB8888 を交互に使います。32 ビット ARGB テクスチャを使える環境で
TEXFMT を公開し、FXT1（0x11）、32 ビット ARGB（0x12）、YUV（0x13〜0x15）、
DXT1〜5（0x16〜0x1a）を受け付けます。
例  A:\RSGL3TST.EXE /texchroma
Glide 3 の /fxt1 は 4 種類の圧縮方式の色、透明度、行の部分更新と
1×1 までの縮小段の転送を調べます。形式 0x11 では 8×4 が 16 バイトです。
例  A:\RSGL3TST.EXE /fxt1
Glide 3 の /dxt は DXT1〜5 の色、アルファ、部分更新と縮小段を検査します。
4×4 の入力は DXT1 が 8 バイト、DXT2〜5 が 16 バイトです。
例  A:\RSGL3TST.EXE /dxt
Glide 3 の /video は YUYV・UYVY・AYUV の並び、部分更新、1×1 の縮小段とアルファを検査します。
幅 1 の YUYV と UYVY は行ごとに 4 バイトを指定します。色は BT.601 の映像用の値域です。
例  A:\RSGL3TST.EXE /video

Glide 3 の /argb1555 は 15 ビットカラーと 1 ビットのアルファ、16 ビットの深度、
色合成、直接転送を検査します。RS-GPU の DDI 9 版 0.8.114 以降と対応する Mac 版が必要です。
例  A:\RSGL3TST.EXE /argb1555

Glide 3 の全画面の平滑化は、画素ごとに複数の点で色や深度を求めます。
                     RGB565   ARGB1555   ARGB8888
  2 点               /ss2     /ss2a1     /ss2a8
  4 点               /ss4     /ss4a1     /ss4a8
  8 点               /ss8     /ss8a1     /ss8a8
各試験は 640x480、800x600、1024x768 の順に描きます。4 点と 8 点では
画面の交換後に一部の点だけを消去したときに、残りの色が保たれるかも調べます。
この試験には RS-GPU の DDI 9 版 0.8.124 以降と対応する Mac 版を使ってください。
例  A:\RSGL3TST.EXE /ss8a8

Glide 3 の /blend16 は RGB565 と ARGB1555 で色とアルファの加算、減算、逆減算と
状態の保存と復元を検査します。DDI 9 版 0.8.125 以降と対応する Mac 版を使います。
例  A:\RSGL3TST.EXE /blend16

Glide 3 の /rgba は 32 ビット表示、色とアルファの個別マスク、直接転送を検査します。
対応する Mac 版と RS-GPU 0.8.94 以降（DDI 9）が必要です。
例  A:\RSGL3TST.EXE /rgba

Glide 3 の /pixel は 32 ビット表示に 24 ビット深度と 8 ビットステンシルを加えます。
対応する Mac 版と RS-GPU 0.8.95 以降（DDI 9）が必要です。W の精度は暫定です。
RGB とアルファの別々の合成や、ステンシルの 8 演算を 3 種類の条件で検査します。
LFB 用の定数を保存・復元し、比較や置換に使うステンシル参照値と区別します。
単一サンプルの画面では、T バッファのマスクを 0 にしても描画します。
GTA2 は従来どおり Glide 2 と 16 ビット表示を使います。
例  A:\RSGL3TST.EXE /pixel

Glide 3 の /prefog は霧をかける前の色と、合成元・合成先それぞれの色を係数に使います。
対応する Mac 版と RS-GPU 0.8.96 以降（DDI 9）が必要です。
例  A:\RSGL3TST.EXE /prefog

Glide 3 の /aux32 は 32 ビット表示で深度を読み書きし、ステンシルが残るか調べます。
565、555、1555 と深度の同時書き込みを含め、3 解像度で 1,573,752 画素を検査します。
対応する Mac 版と RS-GPU 0.8.97 以降（DDI 9）が必要です。
例  A:\RSGL3TST.EXE /aux32

Glide 3 の /pipe32 は 32 ビット表示で画素処理を通す書き込みを調べます。
色と深度の入力 10 形式、重ね書き、霧、合成、ステンシル、次の描画での深度比較を
640×480、800×600、1024×768 の計 1,573,782 画素で検査します。
対応する Mac 版と RS-GPU 0.8.98 以降（DDI 9）が必要です。
例  A:\RSGL3TST.EXE /pipe32

Glide 3 の /buffer は、2 枚のテクスチャに描いてから画面に貼ります。
深度とステンシルの再利用、部分更新、クリップの復元も試します。
対応する Mac 版と RS-GPU 0.8.105 以降（DDI 9）が必要です。
それ以前のドライバでは /nobuffer で拡張が隠れていることを確認できます。
例  A:\RSGL3TST.EXE /buffer
/tall は、1024×1024 の色と深度に描き、画面の下端を超える部分も検査します。
対応する Mac 版と RS-GPU 0.8.106 以降（DDI 9）が必要です。
/buffer のみ対応の環境では /notall で小さい面が保たれることを確認できます。

Glide 2 と 3 の /depth では画素ごとの Z と W、固定値での深度比較を検査します。
対応する Mac 版と RS-GPU 0.8.14 以降が必要です。
例  A:\RSGLTEST.EXE /depth
Glide 2 と 3 の /gamma ではガンマ補正と元の描画色を検査します。
対応する Mac 版と RS-GPU 0.8.17 以降が必要です。
例  A:\RSGL3TST.EXE /gamma
Glide 2 と 3 の /lod ではミップレベルの補正、切り替え、4×4 ディザを検査します。
対応する Mac 版と RS-GPU 0.8.19 以降が必要です。
例  A:\RSGLTEST.EXE /lod
Glide 2 と 3 の /scanout では走査位置と画面の切り替え間隔に加えて、
grCheckForRoom と送信待ちの頂点数に応じた FIFO の値を検査します。
対応する Mac 版と RS-GPU 0.8.24 以降が必要です。
例  A:\RSGL3TST.EXE /scanout
Glide 3 では grSetNumPendingBuffers(0) で直前の交換が終わってから次を要求します。
正の値では表示待ちを 1 枚まで許可します。
Glide 2.x と 3 の grSplash、Glide 2.x の grGlideShamelessPlug は、
プラグインがない場合と同じく、ロゴを描かず現在の描画と表示を保ちます。
Glide 3 の /history は直近 8 回のバッファ交換の垂直同期間隔も検査します。
途中に描画や完了待ちを挟まない 2 回の交換も含みます。
RS-GPU 0.7.45 または 0.8.77 以降と対応する Mac 版が必要です。
例  A:\RSGL3TST.EXE /history
Glide 2.1、2.x、3 の /stats は入力、クロマキー・深度・アルファによる除外、
出力の各画素数とリセットを検査します。
RS-GPU 0.7.46 または 0.8.79 以降と対応する Mac 版が必要です。
例  A:\RSGL21.EXE /stats
    A:\RSGLTEST.EXE /stats
    A:\RSGL3TST.EXE /stats
Glide 3 の /stipple では画面に固定した模様と画素ごとに回転する
ビット列を検査します。回転中の三角形は CPU で描きます。
RS-GPU 0.7.47 または 0.8.84 以降と対応する Mac 版が必要です。
例  A:\RSGL3TST.EXE /stipple
Glide 2 と 3 の /front では表示中の画面と背面を別々に描き、読み書きします。
対応する Mac 版と RS-GPU 0.7.19 または 0.8.26 以降が必要です。
例  A:\RSGLTEST.EXE /front
Glide 2 と 3 の /triple は前面と背面 2 枚の順序、書いた色の保持を検査します。
RS-GPU 0.7.24 または 0.8.35 以降と対応する Mac 版が必要です。
例  A:\RSGL3TST.EXE /triple
Glide 2 と 3 の /lfb は RLE16、565、555、1555、888、8888 の書き込みと、
部分更新の前後で周囲の色が変わらないことを検査します。
RLE16 は画面に書く前に展開します。Glide 2.x は guEncodeRLE16 での圧縮と
サイズの照会にも対応し、Glide 3 の /pipe は展開後の半透明合成も調べます。
例  A:\RSGL3TST.EXE /lfb
Glide 2 と 3 の /aux16 は ZA16 と色・深度の同時書き込みを検査します。
対応する Mac 版と RS-GPU 0.7.20 または 0.8.31 以降が必要です。
例  A:\RSGLTEST.EXE /aux16
Glide 2 と 3 の /pipe は半透明の重ね書き、色抜き、深度の比較と更新を検査します。
対応する Mac 版と RS-GPU 0.7.21 または 0.8.32 以降が必要です。
例  A:\RSGL3TST.EXE /pipe
DLL は必要なものだけを対象ソフトのフォルダに置いてください。
Windows のシステムフォルダへのコピーや DLL の改名は避けてください。

GTA2 v9.6 の例

1. お手持ちのゲームをインストールして GTA2 Manager で設定を保存します。
   Full Screen、640 x 480、Frame Rate Limiter 有効、Play Movie 無効で
   動作を確認しました。Manager を終了します。
2. GLIDE2X.DLL と RSGTA2.EXE を GTA2.EXE と同じフォルダにコピーします。
   同名ファイルがある場合は上書きせず、先に別の場所へ保管します。
   システムフォルダには入れないでください。
3. そのフォルダの RSGTA2.EXE を実行し、「はい」で Glide 2、
   「いいえ」で Direct3D を選びます。引数 /glide と /d3d でも選べます。
   Glide にはゲーム付属の DMAGlide.dll と 3dfx.dll が必要です。
4. タイトルで PLAY を選び、次の画面で START PLAY IN AREA を選択します。
   いずれも Enter で決定します。終了するときは Esc、Enter でプレイを
   終了し、BACK TO MAIN MENU に戻ってから QUIT を選びます。

ランチャーはゲームの実行中だけコンピュータの GTA2 の Screen 設定で
videoname と rendername を変更します。書き込み権限が必要です。
起動時に 1 ms のタイマー分解能を要求し、終了時に解除します。Windows
2000 では、その間ほかのプログラムにも影響します。要求に失敗した場合は
それまでの分解能で続行します。
併用中に Manager を起動したりランチャーを強制終了したりしないでください。
停電などで復元されなかった場合は Manager で Direct3D を選び直します。
戻すときはゲームを終了し、コピーしたファイルだけを取り除いてください。
