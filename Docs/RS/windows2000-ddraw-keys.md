# DirectDraw 7 の透過色付き転送を試す

[RS-GPU](rs-gpu.md) · [DDI 9 の導入](windows2000-dx9.md#ddi-9の実験版) · [GDIの合成](windows2000-effects.md)

RS-GPU の DDI 9 版では、画像を重ねるときに比較する色を指定できます。

| 指定する面 | 書き換える場所 | 使用例 |
| --- | --- | --- |
| 転送元（0.8.130 以降） | 絵の指定色以外 | 単色の背景を抜いて人物を重ねる |
| 転送先（0.8.161 以降） | 下地の指定色と一致する場所 | 青く塗った窓の内側だけに風景を描く |

## 転送先の色を指定する

対応する Mac 版とドライバを組み合わせると `DDCKEYCAPS_DESTBLT` が有効になります。
[`Blt`](https://learn.microsoft.com/en-us/windows/win32/api/ddraw/nf-ddraw-idirectdrawsurface7-blt) と [`BltFast`](https://learn.microsoft.com/en-us/windows/win32/api/ddraw/nf-ddraw-idirectdrawsurface7-bltfast) では転送先に保存した色を使えます。`Blt` では今回だけ別の色を指定したり、画像を反転・拡縮したりできます。

- [下のコマンド](#windows-2000-sp4での照合) に `--rskey-dest` を加えます。手動では `RSKEY /dest`、16 ビットでは `RSKEY /dest565` を実行します。
- 左上と右上は下地の色 A、左下は色 B の部分に絵が入ります。右下は比較用の通常転送です。Mac 側のログに `RS-DD dest-key=3` が残ります。
- 旧 Mac 版では `--rskey-no-dest` を使います。転送先の色指定が無効でも転送元の透過色が働くことを確認します。

## 互換性

- Mac側の [機能ビット](../../Sources/NP2Core/rs/nd2.h) が有効なときだけ、[ドライバ](../../Tests/RS/RS2D/XPDM/ddraw.inc) が `DDCKEYCAPS_SRCBLT` を通知します。旧ホストは従来の処理を続けます。
- [DdBlt](https://learn.microsoft.com/en-us/windows/win32/api/ddrawint/nc-ddrawint-pdd_surfcb_blt) で、面に設定した色と、その呼び出しだけで指定する色を区別します。後者は面に保存した色を書き換えません。
- ビデオメモリ上の同じ形式の矩形を対象にします。16ビットではRGB565全体、32ビットでは下位24ビットで色を比べます。条件に合う画素だけを上位ビットも含めてコピーします。等倍で反転せずに同じ面で重ねるときは書き込みで元の色を壊さない向きを選びます。
- [別のコマンド版](../../Sources/NP2Core/rs/nd2_rect.h)で送信します。Mac側が拒否した場合、無条件のコピーで上書きせずDirectDrawに処理を返します。転送元と転送先の色の同時指定、色の範囲、明示的なアルファ付き形式、クリップ指定は対象外です。

## 反転と拡縮

DDI 9 版 0.8.149 と対応する Mac 版では、[`Blt`](https://learn.microsoft.com/en-us/windows/win32/api/ddraw/nf-ddraw-idirectdrawsurface7-blt) で、切り出した画像を拡大・縮小できます。
左右、上下、両方向への[反転](https://learn.microsoft.com/en-us/windows/win32/api/ddraw/ns-ddraw-ddbltfx)と透過色を併用しても、透過部分に背景が残ります。

- Windows 2000 の標準処理で確かめた画素を選びます。拡大時に元の 2 画素の中央に来る場合、横は左、縦は下を選びます。縮小時は最初の画素からの距離を四捨五入します。反転指定があれば両軸で左上を基準に選び、転送先で向きを変えます。
- 転送元と転送先が重なる反転や拡縮は DirectDraw に返します。反転だけを[通知](https://learn.microsoft.com/en-us/windows/win32/api/ddrawi/ns-ddrawi-ddcorecaps)した試作版では、拡縮と組み合わせると `DDERR_NOSTRETCHHW` になりました。旧 Mac 版ではどちらも Windows に任せます。

[下のコマンド](#windows-2000-sp4での照合) に次のオプションを追加します。16 ビットでは `--rskey-565` も加えます。

| オプション | 確認する動き |
| --- | --- |
| `--rskey-mirror` | 左上は左右、右上は上下、下段は両方向に反転。右下だけ透過色なし |
| `--rskey-stretch` | 左上は拡大、右上と右下は縮小、左下は横を拡大して縦を縮小 |
| 両方 | 4 区画で反転と拡縮を併用。Mac 側で拡縮 4 件と透過転送 3 件を確認 |
| `--rskey-no-mirror` | 旧版との組み合わせでどちらの機能も通知されず、等倍転送ができることを確認 |

Windows 2000 の標準処理と Mac 側で、通常、透過色付き、透過色と反転付きの 3 通りを比較しました。16・32 ビットそれぞれ 24 組の寸法で、余白を含む 480×304 画素の表示が一致しました。ホスト試験は同じ面の離れた領域と別の面を含む 4,032 通りです。

## 表示面の切り替えと転送順

DDI 8 版 0.7.52 と DDI 9 版 0.8.140 では、[ドライバ](../../Tests/RS/RS2D/XPDM/ddraw.inc)
が表示面の切り替え待ちを調べてから矩形の転送が終わるまで、同じロックを保ちます。
Windows 側でコピーをやり直す場合も、途中で別の切り替え要求が入るのを防ぎます。

DDI 9 版では、Mac 版が `ND2_DD_SUBMIT` を通知した場合に限り、矩形のアドレスを
`ND2_RECT_SUBMIT` に 1 回書き込んで転送します。旧版ではアドレスと命令を別々に
書き込みます。どちらも同じ完了状態を読み、透過色付きの転送に失敗した場合は
DirectDraw に処理を返します。

## 透過色を比較する処理の時間

転送元の色を指定した場合、Apple Silicon では 16 バイトずつ読み、色が一致した画素だけ転送先の値を残します。重なる矩形では比較する前に上書きしないよう、行と画素の順序を選びます。端数と NEON を使わない環境では 1 画素ずつ処理します。既存のドライバでも有効です。

Apple M4 Max で [同じ転送コマンド](../../Tests/RS/ND2/key.c) を繰り返し、実行順を変えた 9 回の中央値を取りました。640×480 画素、透過色 20% での Mac 側の CPU 時間です。

| 形式 | 変更前 | 変更後（NEON 無効） | 変更後（NEON 有効） |
| --- | ---: | ---: | ---: |
| RGB565 | 1,448 µs | 218 µs | 16.6 µs |
| XRGB8888 | 1,782 µs | 228 µs | 33.3 µs |

`Scripts/test-rs-nd2 --benchmark-key` で出力を照合してから測れます。Windows の処理や画面表示の時間は含みません。

## Windows 2000 SP4での照合

1024×768、32ビット、ログオン後にデスクトップが表示されるディスクを停止した状態で準備します。`LLVM` はLLVM-MinGWの展開先です。例ではPCIバスを有効にして導入したディスクを使います。

```sh
Scripts/test-rs-nd2 --sanitize
Scripts/test-rs-app-win2000 --clone-only --app out/NP2A-RS.app --disk "$DISK" \
    --display rs-gpu --pci --memory-mb 256 --cpus 2 --cpu-multiplier 96 --mode auto \
    --audio 86 --audio-buffer-ms 100 --fast-until 13600 --frames 20100 \
    --timeout 1200 --playback-timeout 1150 --rskey-fd 16000 --llvm-mingw "$LLVM"
```

同じコマンドに `--rskey-565` を加えると、テスト中だけ 640×480 の RGB565 に切り替え、透過色と転送結果を 16 ビットで照合します。手動で `RSKEY /565` を実行した場合は Esc でデスクトップに戻れます。

標準の [RSKEY](../../Tests/RS/RS2D/XPDM/ddkey.c) は転送元の色を指定します。WindowsのDirectDraw 7を呼び出し、256×152画素の面を4区画に分けます。32 ビットでは転送元の上位8ビットを位置ごとに変え、RGBだけが同じ画素も含めます。

| 左上 | 右上 |
| --- | --- |
| `Blt` で面に保存した色Aを透過 | `BltFast` で同じ色Aを透過 |
| `Blt` で今回だけ色Bを透過 | 透過なしの比較用コピー |

左下を描いた後に `GetColorKey` で色Aが残っているかも検査します。Windows側では `Lock` で読み戻した面と期待値を比較し、成功すると画面へ転送します。[Macの検査](../../Scripts/test-rs-app-win2000)では、4区画の色と余白を独立に計算して最終画像と比較します。さらにMac側の透過色付きコピーが3件以上記録されていることを求めます。

32 ビットの通常版と 16 ビットのコア試験では、ゲストと最終画面の各 38,912 画素が一致し、透過色付きコピーはそれぞれ 3 件でした。16 ビットでは描画後に標準の `STATIC` コントロールが背景を白く塗り直すため、検査用のウインドウは背景を消さずにメッセージを処理します。画面への転送は 1 回だけです。

[ホスト試験](../../Tests/RS/nd2.c)では 16・32 ビット、同一面と別の面、15 通りの幅、転送先 11×11 位置の計 7,260 通りを、転送前の画像から計算した結果と照合しました。境界外の座標、異なる画素幅、未対応の操作は描画前に拒否し、画面とテクスチャの更新番号を保つことも確認しています。
