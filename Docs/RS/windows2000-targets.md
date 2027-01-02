# Windows 2000 で試すソフト

[RS の使い方](README.md) · [実行条件と比較手順](windows2000-benchmarks.md) · [DirectX 9 の試験](windows2000-dx9.md)

RS では PC-9821 版 Windows 2000 SP4 で、普段の操作、ゲーム、世代ごとの描画を確かめます。
対応 OS に Windows 2000 が含まれていても、PC-98 上では動かないことがあります。

| ソフト | 確かめること |
| --- | --- |
| [HDBENCH 3.40 beta 6](https://github.com/HDBENCH/software/releases/tag/hdbench-v3.40beta6) | 整数・浮動小数点、メモリ、ディスク、GDI。描画だけの試験と一括実行を区別 |
| [CrystalMark Retro NT 版](https://crystalmark.info/ja/software/crystalmarkretro/) | CPU、ディスク、2D と 3D の各項目。Windows が認識した CPU 数ごとに計測 |
| [GTA2](glide-windows.md) | 同じ場所で Direct3D と Glide を比較。路面・車体・文字、入力、音声、場面切り替え後の復帰 |
| [OpenGL](opengl-windows.md) | MesaFX と Glide 3 を併用したときの色、深度、画面の読み戻し |

## UL の旧製品

[UL の配布一覧](https://benchmarks.ul.com/jp/legacy-benchmarks)と配布版の Readme を参照します。
当時のソフトの動作を調べるため、利用条件を確認した配布版をオフラインで使います。

| 対象 | 主な確認点 |
| --- | --- |
| 3DMark2000 1.1 | DirectX 7 の変換・照明、バンプマッピング、表示距離による細部の切り替え |
| [3DMark2001 SE](rs-gpu.md) | DirectX 8.1 の画質、各場面の欠落・黒画面、全画面解除 |
| 3DMark03 | DirectX 9.0c 環境でのゲーム 4 場面、CPU 2 項目と個別の描画機能 |
| [3DMark05](https://forest.watch.impress.co.jp/article/2004/09/30/3dmark05.html) | DirectX 9.0c の 3 場面と CPU 2 項目。システム情報の取得と描画を切り分ける |
| [PCMark2002](https://www.4gamer.net/patch/demo/data/pcmark2002.html) | CPU、メモリ、ディスク。AGP など当時の要件と照合。XP 専用項目や別配布の Pro Pack を区別 |
| PCMark04 | IE 6、Windows Media Player 9、Windows Media エンコーダ 9、DirectX 9 の導入状況と実行できた項目 |
| Video2000 | DirectX 7 と DirectX Media 6。再生環境やデコーダに依存する項目を区別 |
| XL-R8R | DirectX 7。手元で動く部分を調べ、オンラインの推奨機能を除外 |

Windows 2000 が動作条件にない 3DMark99 MAX（Windows 95/98）、
[3DMark06](https://pc.watch.impress.co.jp/docs/2006/0119/futuremark.htm)（XP）、
PCMark05（XP/Vista）は別枠で、標準のセットアップから確認します。
3DMark Vantage・11 と PCMark Vantage・7・8 は Vista 以降向け、VRMark は Android 版です。
Peacekeeper・Powermark・Servermark は配布一覧から実行環境を入手できません。

## 記録方法

1. 専用ドライバなしで起動できる構成を残します。検証用ディスクで OS、CPU の設定数と Windows の認識数、メモリ、解像度、ドライバ、実行オプションを記録します。
2. 導入、起動、各テストの開始と表示、完走、デスクトップ復帰を別々に確認します。省略、未対応、途中停止はそのまま記録します。
3. 画面の差は[自作の画素試験](windows2000-effects.md)や[Direct3D 9 の試験](windows2000-dx9.md)で再現し、修正前後で同じ入力を比較します。
4. 速度の比較には通常版を使い、実行中の早送りやテスト名による処理の変更を行いません。UL 製品の結果や画像、登録情報は公開記録に含めません。

DOS の EGC・GDC や CPU、ディスクなど共通部分の改善は、main で NP2kai と NP21/W との互換性を確認し、RS でも同じ [DOS 試験](../ja/dos.md#実機で測る)を行います。
