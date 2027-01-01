# Windows 2000 のデスクトップ文字を調べる

[RS-GPUの導入](rs-gpu.md#導入手順) · [DDI 9版の作成](windows2000-dx9.md#ddi-9の実験版) · [純正NPDISP](windows2000-nd2.md)

## GDIとPC-98のフォント

RS-GPUのDDI 9版0.8.128では、Windows 2000の32ビット画面で、GDIから受け取った単色の文字列をMac側で描けます。字形はWindows側で選んだフォントのままです。PC-98のテキスト画面で使う [FONT.ROMとNP2A Dot 16](../ja/disks.md#フォントの優先順) は、この経路には影響しません。

確認したいのは、文字の位置、背景の塗りつぶし、重なったウインドウから見える範囲です。[表示ドライバ](../../Tests/RS/RS2D/text.h)は [DrvTextOut](https://learn.microsoft.com/en-us/windows/win32/api/winddi/nf-winddi-drvtextout) で白黒の字形と単色の前景、必要なら単色の背景を一緒に受け取ります。[GCAPS_OPAQUERECT](https://learn.microsoft.com/en-us/windows/win32/api/winddi/ns-winddi-devinfo) によって背景を先に別の要求で消す手間を省けます。背景の矩形が字形の外まで伸びている場合も、指定された矩形だけが対象です。

[STROBJ](https://learn.microsoft.com/en-us/windows/win32/api/winddi/ns-winddi-strobj) には、2文字目以降の座標が省略される形式があります。[Mac側](../../Sources/NP2Core/rs/nd2.c)は、等間隔の文字列では先頭座標と送り量から位置を求めます。横書きで高さが一定なら先頭の縦座標を、縦書きで左右の位置が一定なら先頭の横座標を使います。横書き、縦書き、逆向きを扱います。ゲストの配列は読み取るだけで、処理の終了後にポインタや字形を保持しません。

- ドライバはRS-GPUの `ND2_TEXT_ADVANCE` を確認してから文字描画を登録します。従来のNPDISP用の命令 `0x12` に、位置を補う形式 `value[4] = 3` を追加しました。従来の0と1では位置を補いません。新しい要求を処理できない組み合わせでは従来どおりWindowsに任せます。
- 1回で受け取れる256文字以下、最大64個の可視矩形が対象です。複数回に分けて列挙する文字列、グレーの濃淡やClearType、非対応の塗り方、追加の装飾矩形などは元の要求全体を `EngTextOut` へ渡します。
- 背景を含め、すべての字形を読み終わるまで画面に書き込みません。最後の文字の読み取りに失敗した場合も描きかけの背景は残りません。別の表示ページを使っている場合も処理を戻します。

## 同じ文字をメモリ上と画面上で比較する

Windowsを使わずに[文字描画の試験](../../Tests/RS/RS2D/XPDM/text.c)を実行できます。14種類の32ビット表示モード、従来形式、ページをまたぐ字形、不正な座標、非対応時に画面が変わらないことを確認します。

```sh
Scripts/test-rs-xpdm --check --verify-metal
Scripts/test-rs-nd2 --sanitize
```

以下は日本語版Windows 2000 SP4、PCI有効、2 CPU、1024×768、32ビット色で、管理者が自動ログオンする検証用ディスクの例です。Windowsを完全に終了してから実行します。テストプログラムの作成にはClangと `lld-link` または `rust-lld` が必要です。

```sh
DISK="$HOME/Windows 2000 RS-GPU.hdi"
Scripts/test-rs-app-win2000 --clone-only --app out/NP2A-RS.app --disk "$DISK" \
    --display rs-gpu --pci --memory-mb 256 --cpus 2 --cpu-multiplier 96 \
    --mode auto --audio 86 --audio-buffer-ms 100 --fast-until 13600 \
    --frames 19600 --timeout 1200 --playback-timeout 1150 --rstext-fd 16000
```

`--rstext-no-host` を追加すると、その起動だけMac側の文字描画を無効にします。純正NPDISPは対応するディスクと `--display npdisp` で試せます。通常のアプリで切り分けるときはWindowsを終了し、環境変数 `NP2A_RS_NPDISP_TEXT=0` で起動します。戻すときは設定を外して起動し直します。

[RSTEXT](../../Tests/RS/Work/win32-text.c) はゲストのＭＳ ゴシックを使い、背景あり・なし、矩形・複雑なクリップ、明示した背景と文字間隔を、GDIのメモリ上のビットマップと照合します。6枚の照合後、8,192行を描き、もう1枚照合します。237×143×7の計237,237画素です。最後に画面から読んだ33,891画素の検査値を、ウインドウの下の2行で正転・反転して返します。Mac側で取り出した画像もその値と照合します。比較用の6枚では文字に使った色の画素が存在することも確認します。

`guest ms` は文字列の描画と `GdiFlush` にかかったゲストの `GetTickCount` の差です。起動、比較用の描画、読み戻し、検査値の表示は含みません。Mac側の実経過時間や、他機種でのベンチマークの点数とは別に記録します。

### 0.8.128 の確認例

Apple M4 Maxの通常版（NP2A-RS ビルド19、2 CPU、96倍）で上のコマンドを実行しました。6枚の描画と最後の1枚をまとめた値が `65d569e0`、最後の画面だけを照合した値が `b5b9c436` でした。1回のログではゲスト計時672 ms、通常速度の区間は60.267 fps、音声バッファ不足、音声の補完とフレーム落ちはいずれも0でした。フォントやゲストの設定が変わると検査値も変わるため、これらの固定値を合格条件にしていません。

ホスト単体では35,169,120画素を独立に配置した期待値と比較しました。字形末尾の未使用ビット、逆向きの送り、同じ行で幅が変わる場合、複雑なクリップも対象です。ゲストのGDIと実際の表示の一致は、上のWindows 2000で別途検査します。
