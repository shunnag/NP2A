NP2A-RS  Windows 2000 用 Glide 互換 DLL（実験版）

PC-98 用 Windows 2000 に DirectX 8.1b と RS-GPU 0.7.12 以降を導入して
から、複製した HDD で試してください。追加の Voodoo2 は不要です。
このディスクにゲーム、Windows、DirectX、3dfx のソフトは含まれません。
旧版 Glide API の一部を、ゲストの Direct3D 8 に変換します。

最初にフロッピーから RSGLTEST.EXE を実行します。解像度が 3 回変わり、
元の画面に戻って PASS が出れば描画試験は完了です。FAIL の場合は
エラーの出た項目、位置と色の値を控えてください。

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
併用中に Manager を起動したりランチャーを強制終了したりしないでください。
停電などで復元されなかった場合は Manager で Direct3D を選び直します。
戻すときはゲームを終了し、コピーしたファイルだけを取り除いてください。
