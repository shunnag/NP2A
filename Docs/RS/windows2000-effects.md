# Windows 2000の拡大縮小と合成を照合する

[RS-GPUの導入](rs-gpu.md#導入手順) · [DDI 9のFD](windows2000-dx9.md#ddi-9の実験版) · [文字の照合](windows2000-text.md)

## どの描画をMacに送るか

RS-GPU 0.8.129で、32ビットのデスクトップ用に次の6つの処理を追加しました。画面の各行が幅×4バイトで、Mac側が対応を通知した機能だけを有効にします。Windows 2000の表示設定を変えて行の長さが合わなくなったときはWindowsが描きます。DDI 8版と純正NPDISPのインストール手順は変わりません。

| Windows側の入口 | 0.8.129でMacに渡す条件の例 |
| --- | --- |
| `DrvStretchBlt`、`DrvStretchBltROP` | COLORONCOLOR、マスク・色補正なし。ROP指定時はSRCCOPY |
| `DrvTransparentBlt` | 1色を透過する等倍コピー |
| `DrvAlphaBlend` | 同じ寸法の矩形の合成。定数アルファと画素ごとのアルファを区別 |
| `DrvGradientFill` | 頂点2つで指定する水平・垂直方向の矩形1個 |
| `DrvLineTo` | 単色の水平・垂直・45度の線。終点の画素は含めない |

[ゲストの転送処理](../../Tests/RS/RS2D/effects.h)は、転送先が現在の画面か、色の変換が不要かを確認します。クリップ矩形は[共通のパケット](../../Tests/RS/RS2D/gdi.h)にまとめます。部分的に描いてから同じ画素をWindowsでもう一度合成すると、半透明の色が変わります。このため、処理できない要求は描画前に戻し、セマフォを解放してから対応する `Eng*` 関数に元の引数を渡します。Mac側は[合成と直線](../../Sources/NP2Core/rs/nd2_effects.h)で、同じ画面内で転送元と転送先が重なる場合に元の色を退避します。

## 実行手順

署名した通常構成のRS、起動後に自動でデスクトップへ進む停止済みのWindows 2000 SP4、XcodeのClangと `lld-link` または `rust-lld` を使います。ドライバを作るには別途LLVM-MinGWが必要です。例はPCIバスを有効にして導入した環境です。既存のディスクではインストール時のバス設定に合わせてください。RS-GPUのDDI 9版を導入し、1024×768、32ビット、タスクバーは下、試験用のウインドウを覆う常駐画面なしで確認しました。

```sh
Scripts/test-rs-xpdm --check --verify-metal
Scripts/test-rs-nd2 --sanitize
for probe in fx scale text
do
    Scripts/test-rs-app-win2000 --clone-only --app out/NP2A-RS.app --disk "$DISK" \
        --display rs-gpu --pci --memory-mb 256 --cpus 2 --cpu-multiplier 96 --mode auto \
        --audio 86 --audio-buffer-ms 100 --fast-until 13600 --frames 20100 \
        --timeout 1200 --playback-timeout 1150 --gdi-counts "--rs${probe}-fd" 16000
done
```

それぞれに `--rsfx-no-host`、`--rsscale-no-host`、`--rstext-no-host` を追加すると、対応する機能だけをその起動で無効にできます。無効時に試験が終わらなければフレーム数を延ばしてください。純正NPDISPの比較には同じ親から作った別のディスクを指定し、`--display npdisp` に変更します。

## 0.8.129での結果

[合成](../../Tests/RS/Work/win32-fx.c)と[拡大縮小](../../Tests/RS/Work/win32-scale.c)は、各1,024回の呼び出しを行います。同じ操作をWindowsのメモリ上のビットマップと画面に行い、237×143画素を8回、各271,128画素照合します。[文字](../../Tests/RS/Work/win32-text.c)では8,192行を描き、7回照合します。最後にゲストが[結果と反転した結果](../../Tests/RS/Work/win32-dib.h)を2行に書きます。Mac側はこの2行と回数を検査し、最終PNGの33,891画素から計算したチェックサムをゲストの読み戻し値と照合します。

Apple M4 Max、公開版ビルド20を基にしたRS、Windows 2000 SP4の2 CPU環境での一例です。時間はゲストの時計による1回の値で、実時間や安定した速度差の推定には使えません。いずれも比較対象の間で不一致画素はありませんでした。

| 試験 | RS-GPU | 対応する機能を無効化 | 純正NPDISP 0.4 | ゲストの集計値 | 最終画面 |
| --- | ---: | ---: | ---: | --- | --- |
| 合成・線 | 62 ms | 7,875 ms | 63 ms | `b30dbf34` | `63a16d8c` |
| 拡大縮小 | 63 ms | 5,031 ms | 47 ms | `cb9ac722` | `eaac742a` |
| 文字 | 672 ms | 未測定 | 640 ms | `65d569e0` | `b5b9c436` |

さらに `--gdi-counts` 付きで同じドライバを再検査し、照合結果は同じでした。合成試験の起動全体では透過207件、半透明413件、グラデーション562件、線127件をMacで処理し、線24件はWindowsへ戻しました。拡大縮小ではROP付き1,311件と通常1件、文字試験では8,324件のテキスト要求をMacで処理しました。これらの件数にはログオンやデスクトップの描画も含みます。1回のAPI呼び出しが複数の要求に分かれることもあります。

[ドライバの単体試験](../../Tests/RS/RS2D/XPDM/effects.c)では、下から上の順に格納された画像、重なり、非対応の条件、Windowsへ戻すときの排他を含む11,980,800画素を検査しました。[文字試験](../../Tests/RS/RS2D/XPDM/text.c)では35,169,120画素を検査しました。両方ともAddressSanitizerとUndefinedBehaviorSanitizerを有効にした検査に合格しています。
