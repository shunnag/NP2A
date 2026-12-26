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

## 互換範囲とテスト

両版とも部分実装です。1 画面、同時に 1 個のコンテキストを扱います。
全画面 RGB565、1 個のテクスチャユニット（4 MiB）、背面バッファの読み書き、
点・線・三角形、頂点色、クリップ、基本的な色合成、アルファテスト、パレットと部分転送を扱います。
同一メモリ領域への上書き時は、変更前の描画を先に確定し、重なるキャッシュを無効にします。

Glide 3 では `grVertexLayout` で頂点内の各属性のバイト位置を設定できます。
ポインタの配列と一定間隔で並ぶ頂点、三角形ストリップとファンの継続に対応します。
ウィンドウ座標とクリップ座標を切り替えられます。後者では同次座標で
クリップし、ビューポートに写します。テストは配列の分割、レイアウトの保存・復元、
浮動小数点色とパック色、大きな三角形のクリップも検査します。
GTA2 でプレイを確認したのは Glide 2 です。

実機の W バッファとフォグは近似です。すべての合成式、クロマキー、複数 TMU、
前面への直接描画やスワップ間隔の制御には対応していません。
ガンマ値の指定は無視し、デスクトップの色を変えません。
実装した API のすべての組み合わせについて互換性を保証するものではありません。

Mac から起動試験を行う場合は、上記のドライバを導入して正常に終了した HDD を指定します。
ゲームは不要です。テストは一時複製だけで実行します。

```sh
Scripts/test-rs-app-win2000 --app "$APP" --disk "$HDI" --display rs-gpu --pci \
  --memory-mb 256 --cpu-multiplier 96 --issue --slice 4 --audio-buffer-ms 100 \
  --frames 16600 --fast-until 12900 --glide-fd 13600 --llvm-mingw "$LLVM" \
  --glide-api 2 --rsdx8-renderer metal
```

ゲストでは 3 解像度で各 2 フレームを描き、背面バッファから読んだ 196,608 画素を検査します。
Mac でも最後の表示から 32,768 画素を独立に照合します。
`--glide-api 3` に変えると Glide 3 を、`--rsdx8-renderer cpu` に変えると CPU 経路を検査できます。
これらは再現可能な小規模の描画試験です。実際のゲームではタイトルの欠けや残像、
移動中の描画、メニューへの復帰、終了後の解像度と設定の復元を別途確認します。
