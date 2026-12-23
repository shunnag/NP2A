NP2A-RS  Direct3D 7  「Tiles」
================================

このディスクにはデモのみを収録しています。Windowsのシステムファイルや
ドライバをインストールする操作はありません。

PC-9821版 Windows 2000 SP4、DirectX 7
NP2A-RS、PCI、Voodoo2 1枚またはSLI、NPDISP
RS2DとRS3DのDirect3D 7実験用ドライバが入った専用の仮想HDDを使います。
通常のXe10用RS3DディスクではDirect3D HALを利用できません。

RSHAL.EXEを実行すると、画面中央に81個の立体が現れます。
スペースキーまたはクリックで一時停止と再開、Cで配色を変更します。
Fで全画面（640x480）とウィンドウを切り替えます。
1で640x480、2で800x600、3で1024x768（SLI専用）の全画面になります。
カード1枚で3を押すとウィンドウに戻ります。
0で最初のフレームに戻って停止します。Escで終了します。

1枚のRGB565テクスチャと16ビットの奥行きバッファを使って
描画します。Windows標準のDirect3D HALとDirectDrawを使用します。

Copyright (c) 2026 shunnag. MIT License.
