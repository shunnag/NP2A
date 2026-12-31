# DirectDraw 7 の透過色付き転送を試す

[RS-GPU](rs-gpu.md) · [DDI 9 の導入](windows2000-dx9.md#ddi-9の実験版) · [GDIの合成](windows2000-effects.md)

RS-GPU 0.8.130では、転送元で指定した1色を飛ばす等倍コピーを試せます。例えば、背景を特定の色で塗った絵を別の面に重ねると、背景の位置だけ転送先の絵が残ります。ゲームやベンチマークの実行ファイル名は参照しません。

## 互換性

- Mac側の [機能ビット](../../Sources/NP2Core/rs/nd2.h) が有効なときだけ、[ドライバ](../../Tests/RS/RS2D/XPDM/ddraw.inc) が `DDCKEYCAPS_SRCBLT` を通知します。旧ホストは従来の処理を続けます。
- [DdBlt](https://learn.microsoft.com/en-us/windows/win32/api/ddrawint/nc-ddrawint-pdd_surfcb_blt) で、転送元の面に設定した色と、その呼び出しだけで指定する色を区別します。後者は面に保存した色を書き換えません。
- ビデオメモリ上の同じ形式の矩形を対象にします。16ビットではRGB565全体、32ビットでは下位24ビットで色を比べます。一致した画素は転送先を保ち、それ以外は元の画素全体をコピーします。同じ面で重なるときは書き込みで元の色を壊さない向きを選びます。
- [別のコマンド版](../../Sources/NP2Core/rs/nd2_rect.h)で送信します。Mac側が拒否した場合、無条件のコピーで上書きせずDirectDrawに処理を返します。転送先の透過色、色の範囲、明示的なアルファ付き形式、クリップ指定や拡縮との組み合わせは対象外です。

## Windows 2000 SP4での照合

1024×768、32ビット、ログオン後にデスクトップが表示されるディスクを停止した状態で準備します。`LLVM` はLLVM-MinGWの展開先です。例ではPCIバスを有効にして導入したディスクを使います。

```sh
Scripts/test-rs-nd2 --sanitize
Scripts/test-rs-app-win2000 --clone-only --app out/NP2A-RS.app --disk "$DISK" \
    --display rs-gpu --pci --memory-mb 256 --cpus 2 --cpu-multiplier 96 --mode auto \
    --audio 86 --audio-buffer-ms 100 --fast-until 13600 --frames 20100 \
    --timeout 1200 --playback-timeout 1150 --rskey-fd 16000 --llvm-mingw "$LLVM"
```

[RSKEY](../../Tests/RS/RS2D/XPDM/ddkey.c) はWindowsのDirectDraw 7を呼び出し、256×152画素の面を4区画に分けます。転送元の上位8ビットを位置ごとに変え、RGBだけが同じ画素も含めます。

| 左上 | 右上 |
| --- | --- |
| `Blt` で面に保存した色Aを透過 | `BltFast` で同じ色Aを透過 |
| `Blt` で今回だけ色Bを透過 | 透過なしの比較用コピー |

左下を描いた後に `GetColorKey` で色Aが残っているかも検査します。Windows側では `Lock` で読み戻した面と期待値を比較し、成功すると画面へ転送します。[Macの検査](../../Scripts/test-rs-app-win2000)では、4区画の色と余白を独立に計算して最終画像と比較します。さらにMac側の透過色付きコピーが3件以上記録されていることを求めます。

Apple M4 Maxで署名した通常構成のRSを使い、ゲストと最終画面が各38,912画素で一致しました。Macで処理した透過色付きコピーは3件です。Windowsで実際に起動したのは32ビット画面です。[ホスト試験](../../Tests/RS/nd2.c)では16・32ビットの両方で、同一面と別の面、転送先11×11位置の計484通りを元画像のスナップショットと照合しました。境界外の座標、異なる画素幅、未対応の操作は描画前に拒否し、画面とテクスチャの更新番号を保つことも確認しています。
