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

### Windows 2000 のタイマーと音源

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

## 互換範囲とテスト

両版とも部分実装です。1 画面、同時に 1 個のコンテキストを扱います。
全画面 RGB565、1 個のテクスチャユニット（4 MiB）、背面バッファの読み書き、
点・線・三角形、頂点色、クリップ、色合成、アルファテスト、パレットと部分転送を扱います。
同一メモリ領域への上書き時は、変更前の描画を先に確定し、重なるキャッシュを無効にします。

Glide 3 では `grVertexLayout` で頂点内の各属性のバイト位置を設定できます。
ポインタの配列と一定間隔で並ぶ頂点、三角形ストリップとファンの継続に対応します。
ウィンドウ座標とクリップ座標を切り替えられます。後者では同次座標で
クリップし、ビューポートに写します。テストは配列の分割、レイアウトの保存・復元、
浮動小数点色とパック色、大きな三角形のクリップも検査します。
GTA2 でプレイを確認したのは Glide 2 です。

実機の W バッファとフォグは近似です。すべてのテクスチャユニットの合成式、クロマキー、複数 TMU、
前面への直接描画やスワップ間隔の制御には対応していません。
ガンマ値の指定は無視し、デスクトップの色を変えません。
実装した API のすべての組み合わせについて互換性を保証するものではありません。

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
これらは再現可能な小規模の描画試験です。実際のゲームではタイトルの欠けや残像、
移動中の描画、メニューへの復帰、終了後の解像度と設定の復元を別途確認します。
