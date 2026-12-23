# Windows 2000の文字、色、マウスの描画を軽くする

[デスクトップの準備](windows2000-desktop.md) · [ホイール](windows2000-wheel.md) · [測定方法](windows2000-performance.md) · [開発者向けの切り出し](port.md)

文字の多い画面で試したいのは、**NP21/W 専用ディスプレイドライバ for Windows 2000 0.3** と **1024×768、True Color（32ビット）** の組み合わせです。2 CPUと86音源で試しました。[配布元](https://simk98.github.io/np21w/download.html)は不安定な場合があると案内しています。最初はWindowsを終了し、HDDを複製してから試してください。Windows付属のドライバで使えるXe10も引き続き選べます。

## 使い方

1. [画面と音の設定](windows2000-desktop.md#画面と音)に従い、複製したWindowsに `NPDISP2K.HDM` の `NPDISP.INF` を導入します。NT用0.2とは別のドライバです。既に0.3で動いている場合は再インストール不要です。
2. NP2A-RSの専用ディスプレイを有効にして、Windowsを起動します。「画面のプロパティ」で専用ディスプレイをプライマリにし、使わないモニターを無効にします。
3. いつも使うWindowsの環境はそのままで、作った複製だけをこの構成で起動する例です。ディスクを開いている別のNP2A-RSは終了してください。

```sh
disk="$HOME/Windows 2000 NPDISP.hdi"
open -n -a "$PWD/out/NP2A-RS.app" "$disk" --args --windows-2000 "$disk" --display npdisp
```

[ホイール用RSMOUSE](windows2000-wheel.md)を導入した複製なら最後に `--rsmouse` を追加します。画面側のポインタ合成は入力方式と独立しています。通常のシームレスマウス1.1でも使えます。

### Xe10の環境から設定済みの複製を作る

手順1と2を自動化する開発用の方法です。自分で導入する場合は不要です。日本語版Windows 2000 Professional SP4、2 CPU、Xe10の800×600、86音源、管理者の自動ログオン、起動時にダイアログやアプリが出ない環境で確認しました。Windowsを終了したHDIを使用します。NPDISPがすでに登録されている場合は新規登録を中止します。

1. [ドライバの準備](windows2000-desktop.md#ドライバの準備)に従って入手した、変更のない `NPDISP2K.HDM` と [LLVM-MinGW](https://github.com/mstorsjo/llvm-mingw/releases/tag/20261215) を用意します。
2. **元のHDIと違う、新規のファイル名を指定**して実行します。例はNPMOUSE 1.1のW2K版が導入済みの場合です。`--install-wheel` でゲストにRSMOUSEを入れ、起動時の `--rsmouse` でMacからホイールを送ります。ホイールが不要なら両方を外します。PCIを有効にして起動できるHDIの場合だけ、両方のコマンドに `--pci` を追加します。

```sh
src="/path/to/Windows 2000 Xe10.hdi"
disk="$HOME/Windows 2000 NPDISP.hdi"
Scripts/prepare-rs-win2000-display --hdi "$src" \
  --driver /path/to/NPDISP2K.HDM --llvm-mingw /path/to/llvm-mingw \
  --install-wheel --output "$disk"
open -n -a "$PWD/out/NP2A-RS.app" "$disk" --args --windows-2000 "$disk" --display npdisp --rsmouse
```

`--output` を省略すると検証だけで終了します。指定した場合も、導入、モニター変更、再起動後の画面・CPU確認を通過した場合に限り、正常な再起動時点のディスクを保存します。ホイールを指定した場合は別の複製でスクロールと復元も試します。入力HDIの変更を前後のSHA-256で検査し、既存の出力先には上書きしません。Windowsの登録情報が入るため、手元の非共有フォルダを選んでください。

ゲストで実行するのは[NDSETのソース](../../Tests/RS/ND2/setup.c)からその場で作る導入ツールです。Windowsの[デバイス登録](https://learn.microsoft.com/en-us/windows/win32/api/setupapi/nf-setupapi-setupdicreatedeviceinfoa)と[モニター設定](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-changedisplaysettingsexa)を使います。複製の中で、0.3のディスク全体のSHA-256と、署名確認画面の日本語のタイトル、機器名、選択ボタンの画像がすべて一致した場合に一度だけ「はい」を選びます。署名ポリシーは変更しません。画面テーマ、表示言語、起動時間などが異なると途中で停止する場合があります。その場合は上記の手動手順で導入してください。

## 画面に何が変わるか

- **文字**　Windowsがフォント、字形、位置を決めます。RSはドライバが渡した白黒の字形を指定された色で描きます。Macのフォント設定には依存しません。背景の塗りつぶし、文字間隔、重ならない複数のクリップ領域に対応します。
- **線と色**　細い水平線、垂直線、45度の線、横と縦のグラデーション、指定色を抜くコピー、半透明の合成を扱います。色変換が必要な場合はWindowsで処理します。
- **拡大縮小**　32ビットの画像を、Windowsの画素の選び方に合わせて拡大・縮小します。ウインドウの一部が隠れても画像の位置をずらさず、転送元と転送先が重なる場合は先に元の画像を退避します。
- **マウスポインタ**　Windowsから送られた画像と位置を、Macに渡す表示用バッファだけに合成します。Windowsが画面をコピーするときにポインタが混ざりません。静止した画面では直前のポインタの場所を戻し、移動先を描きます。
- **対応外の要求**　RSで処理できない描画はWindows側に戻します。描画途中で失敗して二重に描かないよう、先に必要なゲストメモリを読み、領域と形式を検査します。

## 2 CPUでの実測

Apple M4 MaxでRSのArm64 JITを使い、倍率32、1024×768、32ビットで実行しました。機能ごとに4回起動して各3回、合計12回のうち、各方式6回の**Mac側のプロセスCPU時間の中央値**です。[各回の記録](windows2000-nd2-gdi.tsv)に測定対象、起動順、描画方法、同一起動内の試行番号を記載しています。

| 対象 | Windows側で描画 | RS側で描画 | CPU時間の削減 | 結果の確認 |
| --- | ---: | ---: | ---: | --- |
| 日本語を含む512行 | 347.66 ms | 38.38 ms | 89.0% | 237,237画素、`9b73ea60` |
| 透過色、半透明、グラデーションの計128回 | 1,026.08 ms | 10.92 ms | 98.9% | 271,128画素、`8adbd2ee` |
| 画像の拡大縮小128回 | 651.27 ms | 7.93 ms | 98.8% | 271,128画素、`cb9ac722` |
| ポインタ移動192地点、768フレーム | 300.62 ms | 221.29 ms | 26.4% | 1起動につき3枚で計368,640画素 |

文字、色、拡大縮小はWindowsのメモリ上のビットマップにも同じ操作を行い、画面から読み戻したRGBを**全画素比較**しています。表の画素数にはクリップや間隔を変えた検査と、計測終了後の画面の両方が入ります。参照画像の作成と照合は計測区間の外です。ポインタは各地点で4フレーム進め、画面に更新があったフレームは203から192になりました。機能ごとに異なる処理を測っているため、値の合計やWindows全体の倍率には意味がありません。

`Scripts/test-rs-nd2 --benchmark` で画素合成だけを取り出すと、216×128画素の一律の透明度は1画素あたり0.853 → 0.138 ns、画素ごとの透明度は0.846 → 0.144 nsでした。Arm64 NEONで4画素ずつ計算し、255で割るときの丸め、飽和、余りの画素、上位8ビットも通常のC実装と照合しています。この差は上表の半透明合成の一部です。

## 比較する

日本語版のWindows 2000 Professional SP4とKB891861 v2、PC-9800 MPS、2 CPU、64 MB、86音源、PCIなし、管理者の自動ログオンを使いました。次の試験は終了済みのHDIを毎回複製します。ログオンに時間がかかる場合は `--boot-frames` を増やしてください。ツールの準備は[性能試験](windows2000-performance.md)を参照してください。

```sh
Scripts/test-rs-nd2 --sanitize
Scripts/test-rs-nd2-core --asan
Scripts/benchmark-rs-win2000 --hdi "$disk" --display npdisp --audio 86 --cpus 2 \
  --repeat 3 --boot-frames 18000 --desktop --pixels --text --effects --scale
Scripts/test-rs-mouse --pointer --hdi "$disk"
```

上の `benchmark-rs-win2000` に `--compare-gdi text`、`--compare-gdi effects`、`--compare-gdi scale` のいずれか を追加すると、同じビルドで対象の機能を有効、無効、無効、有効の順に切り替えて4回起動します。画素のチェックサムが変わると比較を中止します。1回だけWindowsに任せる場合は `--software-text`、`--software-effects`、`--software-scale` のいずれか を指定します。ブロック転送は両方で有効です。CPU時間にはエミュレーションとコアの描画処理が含まれます。Mac側のウインドウやGPUへの転送は含みません。

`--pointer` ではシームレスマウスが導入済みで、操作中に壁紙の変化やウインドウのない静止したデスクトップを使います。ドライバを変更せず、専用ポインタとWindowsのソフトウェア描画を2回ずつ試します。時計や通知アイコンを外した同じ位置のRGBを比較し、保存状態から復帰した直後も検査します。比較用画像や保存状態は一時ディレクトリの中だけに作られます。

## 実装の境界

[NP21/W rev108β7の公開ソース](https://simk98.github.io/np21w/download.html)の `wab/npdisp2k/npdisp_w2k.h`、`npdisp_w2k_text.cpp`、`npdisp_w2k.cpp` を参照しました。Windows版が使う描画APIの移植は不要です。Mac側では[独立したCの実装](../../Sources/NP2Core/rs/nd2.c)が、ゲストメモリのページ変換と32ビットの画素配列だけで動作します。`Scripts/export-rs --component nd2` で単独の試験と一緒に切り出せます。実機のCirrus、PC-9801の標準画面、音源には影響しません。

- **画面の一部が隠れている場合**　最大64個の重ならない可視領域をまとめた画面転送にも対応します。公開版0.3がこの形式を使わなかった条件を、[試作ドライバRS2Dで検証](windows2000-rs2d.md)しました。環境変数 `NP2A_RS_NPDISP_REGIONS=0` でこの機能だけを無効にできます。
- [DrvTextOut](https://learn.microsoft.com/en-us/windows/win32/api/winddi/nf-winddi-drvtextout)のうち単色のコピーを対象にします。1要求に最大256字、各256×256以内、最大64個のクリップ矩形を処理し、ゲストのアドレスを処理後まで保持しません。
- [DrvLineTo](https://learn.microsoft.com/en-us/windows/win32/api/winddi/nf-winddi-drvlineto)は細い単色のコピーに限定し、終点を含めません。Windowsの起動、標準のデスクトップ試験と文字試験で届いた直線の711要求はすべて水平、垂直、45度のいずれかでした。ほかの傾きの丸めや模様付きの線はWindowsに任せます。
- [DrvGradientFill](https://learn.microsoft.com/en-us/windows/win32/api/winddi/nf-winddi-drvgradientfill)は頂点2個、左上から右下の矩形1個、長さ65,535以内に限定します。16ビットの色から1画素あたりの変化量を小数部32ビットで求め、負の値も負方向に丸めます。例えば青を202から97に変える125画素の縦方向の帯で、先頭から25画素進んだ位置の青は180です。位置ごとに有理数から計算すると181になり、Windows 2000のメモリ上の描画と一致しません。
- [透明色](https://learn.microsoft.com/en-us/windows/win32/api/wingdi/nf-wingdi-transparentblt)と[半透明の合成](https://learn.microsoft.com/en-us/windows/win32/api/wingdi/ns-wingdi-blendfunction)は等倍の32ビット画像に限定します。一定濃度では前景と背景に重みを掛けて足してから1回丸めます。画素ごとに濃度を持つ場合は乗算済みの画像を使います。両方の濃度を組み合わせる場合はWindowsが担当します。
- [DrvStretchBlt](https://learn.microsoft.com/en-us/windows/win32/api/winddi/nf-winddi-drvstretchblt) と [DrvStretchBltROP](https://learn.microsoft.com/en-us/windows/win32/api/winddi/nf-winddi-drvstretchbltrop)のうち、同じ色形式で正方向の `COLORONCOLOR` と `SRCCOPY` を組み合わせた要求を処理します。出力画素の中心から転送元を選び、内側の繰り返しは小数部32ビットの加算で進めます。転送元の各辺は8,192以内、転送元全体は64 MiB以内、転送先の各辺は32,768以内に限定します。反転、マスク、色調整、ハーフトーンなどはWindowsが担当します。
- [DrvSetPointerShape](https://learn.microsoft.com/en-us/windows/win32/api/winddi/nf-winddi-drvsetpointershape)のANDとXORマスク、24/32ビットカラー、乗算済みアルファを扱います。8/16ビットの色付きマスクは対象外です。形状と位置は保存状態に含め、合成済みのMac側バッファは復帰時に作り直します。
- 切り分け用にリセット時の環境変数 `NP2A_RS_NPDISP_TEXT=0`、`NP2A_RS_NPDISP_EFFECTS=0`、`NP2A_RS_NPDISP_SCALE=0`、`NP2A_RS_NPDISP_POINTER=0` で個別に無効化できます。ポインタを保存した状態は有効のまま読み込んでください。

## NP21/Wでの再検証

[拡大縮小の差分](../../Patches/NP21W/README.md#windows-2000で拡大縮小後の色を合わせる)は単独で試せます。[RSSCALE](../../Tests/RS/Work/win32-scale.c)では各画素に元の列番号・行番号を色として入れ、7つの条件と計測後の画面をWindowsのDIBと照合します。幅116と117のように辺の長さが1しか変わらない試験でWindowsが拡大縮小要求を送らない例もあり、こうしたケースはゲストの結果をそのまま使います。

線と色については、[NP21/WのC++に対する独立した差分と試験](../../Patches/NP21W/README.md#windows-2000のnpdispで線透過色半透明グラデーションを処理する)も用意しました。転送と画面の更新には上流の処理を使います。Windows 2000の実際の要求を一時ビルドで検査した結果と、Windowsホストでの確認が残る範囲を分けて記録しています。
