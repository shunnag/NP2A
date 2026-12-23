# Windows 2000 のシームレスマウスでスクロールする

**実験版です。Windows をシャットダウンしてから仮想 HDD を複製し、複製だけを接続してください。** この手順は PC-9821 の Windows 2000 用です。実機や普段使いの HDD には導入しないでください。

[NP21/W の配布ページ](https://simk98.github.io/np21w/download.html)にあるシームレスマウス for Windows NT 1.1 の **W2K 版**が必要です。[元のドライバでカーソルが追従すること](windows2000-desktop.md#マウス)を確認してから進めます。通常はFDで導入します。条件のそろった検証環境では、[Macから導入済みの複製を作る](#macから導入済みの複製を作る)こともできます。

## FDから導入する

元のディスクや Microsoft、NP21/W のファイルは以下の FD には入りません。

1. 下のコマンドで作った `RSMOUSE.HDM` をドライブ 1 に入れ、Windows の管理者で `A:\RSWSET.EXE` を起動します。表示が「RSMOUSE に切り替え」であることを確認して「はい」を選びます。
2. FD を抜き、**Windows を再起動**します。Mac の設定で「入力」→「非キャプチャ時にシームレスマウスを使う」をオンにします。「スクロールホイール」に「Windows 2000に送る（RSMOUSE）」を選びます。Control または Shift と同時に使う場合はその下の選択も変更できます。
3. キャプチャを解除し、もう一度 FD を入れて `A:\RSWTEST.EXE` を開きます。白い欄にポインタを置き、ホイールかトラックパッドで下にスクロールします。タイトルの `top line` が増え、`caret` が動かないことを確認してください。Windows のアプリごとにスクロールの対応が異なります。

[コマンドライン起動](windows2000-desktop.md#コマンドラインから起動する)では `--rsmouse` を付けると、その起動だけホイールを有効にできます。このオプションはドライバを導入しません。`--check` の `rsmouse=on` は Mac 側の設定を示します。

Windows へのスクロールでは Mac の「ナチュラルなスクロール」設定に従います。[AppKit が反映した向き](https://developer.apple.com/documentation/appkit/nsevent/isdirectioninvertedfromdevice)をそのまま使用します。音量、マウス速度、キーへの割り当ては従来どおりホイールの物理的な向きに従います。

**元に戻すには** 同じ `RSWSET.EXE` で NPMOUSE に戻し、FD を抜いて Windows を再起動します。Mac 側のホイール設定も元の操作に戻します。起動できない場合は仮想マシンを止め、変更前の HDD を使ってください。

切り替えツールは Windows NT 5.0、既設のサービス種別とパス、配布版 `NPMOUSE.SYS` の長さと CRC32 を確認します。試作ドライバを新しい名前で置き、既存サービスの `ImagePath` だけを変更します。クラスフィルタの順番、元のドライバ、別の版の同名ファイルは変更しません。復元後の `RSMOUSE.SYS` は読み込まれずに残ります。CRC は版の識別とコピーの検査に使います。

## Macから導入済みの複製を作る

前提はシャットダウン済みの日本語版 Windows 2000 Professional SP4、PC-9800 MPS、2 CPU、86音源、NPMOUSE 1.1、管理者の自動ログオン、標準の3行スクロールです。画面は Xe10 の800×600・16ビット、または [NPDISP 0.3](windows2000-nd2.md) の1024×768・32ビットを使います。自動ログオンを使用していない場合などは上のFDを使ってください。保存先は同期や共有をしていないMac上のローカルフォルダを選びます。HDIにはWindowsの登録情報や個人ファイルが含まれます。

リポジトリのルートで、入力と出力のパスを置き換えて実行します。下の例では、PCIなしで使っているWindowsを引き続きPCIなしで起動します。

```sh
source_disk="$HOME/Windows 2000.hdi"
wheel_disk="$HOME/Windows 2000 RSMOUSE.hdi"
Scripts/test-rs-mouse --hdi "$source_disk" --llvm-mingw /path/to/llvm-mingw \
  --output "$wheel_disk"
```

`--output` を指定すると、まず複製にRSMOUSEを導入します。Windowsが通常の再起動を行い、ファームウェア画面に戻った時点で停止します。次にその状態をもう一度複製し、コールドブート、ホイールと左右ボタン、キャプチャ、NPMOUSEへの復元を試験します。合格後に最初の複製だけを新規ファイルとして保存します。既存ファイルやシンボリックリンクは置き換えません。`--output` を省略すると試験後のHDIを残しません。

保存後は[ビルドしたアプリ](README.md)を次のように起動します。

```sh
app="$PWD/out/NP2A-RS.app"
open -n -a "$app" "$wheel_disk" --args --windows-2000 "$wheel_disk" --rsmouse
```

上の例は Xe10 用です。専用ディスプレイドライバを導入済みなら作成時と起動時の両方に `--display npdisp`、[PCI対応を済ませたWindows](windows2000-pci.md)なら両方に `--pci` を追加します。これらの指定はエミュレータ側の機器を選択します。マウスの試験で画面ドライバやPCIサービスの導入は行いません。`--legacy` と `--output` は同時に使えません。

## 作り方と試験

[LLVM-MinGW 20261215](https://github.com/mstorsjo/llvm-mingw/releases/tag/20261215) の macOS 版を展開し、リポジトリのルートで実行します。`--output` は新しいディレクトリを指定します。

```sh
llvm=/path/to/llvm-mingw
Scripts/build-rs-mouse --llvm-mingw "$llvm" --output out/RSMOUSE
Scripts/test-rs-nd2-core --asan
Scripts/test-rs-mouse --llvm-mingw "$llvm" --hdi "/path/to/shut-down.hdi"
Scripts/test-rs-mouse --llvm-mingw "$llvm" --hdi "/path/to/shut-down.hdi" --legacy
```

最後の2つの試験には Windows が必要です。PC-9800 MPS、2 CPU、PCI なし、Xe10 800×600・16 ビット、86音源、NPMOUSE 1.1 を導入し、管理者で自動ログオンできる日本語版を使います。スクロール量は標準の3行です。試験は一時ディレクトリ内の複製を起動し、起動前と終了後に入力ファイルの SHA-256 を比較します。ログオン情報を読み出す処理はありません。`--legacy` は試験ホストの `mw1` を無効にします。

Windows 2000 Professional SP4 と KB891861 v2 の環境で確認した値です。試験用のプログラムが標準の編集欄に届いたメッセージと、標準処理後の先頭行を読み取っています。入力はエミュレータのマウス API に与えます。観測用の CPUID 処理と無人切り替え用 EXE は一時ビルド限定です。

| 送った目盛り | Windows の移動量 | 表示される先頭行 | 文字の挿入位置 |
| ---: | ---: | ---: | ---: |
| 初期状態 | 0 | 1 | 0 |
| −1 | −120 | 4 | 0 |
| −2 | −240 | 10 | 0 |
| +2 | +240 | 4 | 0 |
| +1 | +120 | 1 | 0 |

4回の座標はすべて (300, 199) でした。スクロール中のキー入力はありません。復元と再起動後は `SM_MOUSEWHEELPRESENT` が 1 から 0 に戻り、同じスクロール操作でカーソルも動きませんでした。

| RS試験ホスト | ゲストに入れたドライバ | `SM_MOUSEWHEELPRESENT` | `WM_MOUSEWHEEL` | 先頭行 |
|---|---|---:|---:|---|
| `mw1` あり | RSMOUSE | 1 | 4件 | 1→4→10→4→1 |
| `mw1` あり | NP21/W向け修正版 | 1 | 4件 | 1→4→10→4→1 |
| `--legacy` | RSMOUSE | 0 | 0件 | 1のまま |
| `--legacy` | NP21/W向け修正版 | 0 | 0件 | 1のまま |

4構成それぞれで絶対座標、左・右両ボタンの押下と解放、キャプチャ中のホイール抑止、配布版 NPMOUSE への復元も確認しました。NP21/W向け修正版は[上流ソースにパッチを適用し、その場でビルド](../../Patches/NP21W/README.md#任意機能として縦ホイールを渡す)したものです。上の表はホストをすべて Mac の RS にそろえています。NP21/WのWindowsホスト本体での通し試験、スリープ復帰、他のフィルタとの併用、Windows 2000 以外の製品は未検証です。

## 日本語のスクロールを測る

RSMOUSEを導入済みの複製で、Windows側のホイールを既定の1目盛り3行にします。日本語版の自動ログオン環境で、起動時に他のウインドウが出ないことが条件です。HDIを閉じてから、使っている表示に合うコマンドを1つ選びます。PCI対応済みの環境では `--pci` を追加します。

```sh
Scripts/test-rs-mouse --scroll --display xe10 --llvm-mingw "$llvm" --hdi "$xe10_wheel"
Scripts/test-rs-mouse --scroll --display npdisp --llvm-mingw "$llvm" --hdi "$npdisp_wheel"
```

各回とも一時HDIと読み取り専用FDを使います。FDには[検査用の編集欄](../../Guest/Windows2000/Mouse/scroll.c)だけを入れ、ドライバのインストールや切り替えを行いません。Xe10は800×600で1回、[NPDISP](windows2000-nd2.md)は1024×768で文字描画の支援を有効、無効、無効、有効の順に4回起動します。

Windowsの標準編集欄に日本語の100行を表示します。MacのコアAPIに12フレームごとに1目盛りずつ送り、16回下げて16回戻す操作を3往復します。[検査側](../../Tests/RS/Mouse/scroll.h)では、毎回の先頭行、挿入位置、ポインタ座標、符号とメッセージ数を確認します。1往路で覚えた17通りの表示を復路と以降の往復で照合し、NPDISPでは4起動間でも全て比較します。比較範囲はポインタ、タイトル、スクロールバーを除く224×144画素のRGBです。

- `WM_MOUSEWHEEL` は編集欄にメッセージが届いたフレームです。
- `GdiFlush` は標準のスクロール処理と無効領域の再描画を終え、[スレッドのGDIバッチを実行](https://learn.microsoft.com/en-us/windows/win32/api/wingdi/nf-wingdi-gdiflush)してから検査側に通知したフレームです。
- `Final pixels` は比較範囲が最終画像に一致し、次の入力まで変わらなかった区間の先頭です。残りの領域を描画中でも、比較範囲が先に完成する場合があります。

入力直後に実行したフレームを1とし、数字が小さいほど早くなります。Macの物理ホイールやトラックパッドの検出、Metalの表示、液晶の応答時間は含めません。

## NP21/W に提案できる部分

[既存のシステムポート](https://simk98.github.io/np21w/docs/npcngcfg.html)の `getmpos` はそのまま使えます。試作ドライバでは `NP2` を確認し、新しい問い合わせに対応していないホストでは従来の十進座標を使います。ホストとドライバは片方だけを差し替えて試せます。実際のスクロールには両方の対応が必要です。

| 07EFh に書く文字 | 読み出すデータ |
| --- | --- |
| `mw1` | 絶対座標を渡せない間は `R` と NUL。渡せる場合は `W`、X、Y、ホイール、検査値、NUL の計10バイト |

X、Y は 0〜65535 を下位から 6、6、4 ビットずつに分けて各値に 32 を足した3バイトです。縦ホイールは上向きが正で、−31〜+31 の目盛りに 64 を足します。検査値は初期値 0 から X、Y、ホイールの計7バイトごとに `v = (v * 3 + byte) & 63` を計算し、最後に 32 を足します。問い合わせでホイールの累積値を一度だけ取り出します。07EDh のパラメータやゲストのレジスタは使いません。

PC-98 のバスマウスはホイールだけでは割り込みを発生させません。そこで一度絶対座標の `mw1` に応答した後に限り、停止中のスクロールで移動を1単位発生させます。[フィルタ](../../Guest/Windows2000/Mouse/rsmouse.c)が同じ座標に戻し、[読み出したパケット列](https://learn.microsoft.com/en-us/windows/win32/api/ntddmou/ns-ntddmou-mouse_input_data)のうち空いている最後の1件にだけ符号付きの目盛りを設定します。Windows が [WM_MOUSEWHEEL](https://learn.microsoft.com/en-us/windows/win32/inputdev/wm-mousewheel) を生成します。ポーリング用のタイマーは増えません。

2 CPU ではポートの要求から返信までをスピンロックで保護します。別のゲストドライバとロックは共有できないため、不正な返信では元のパケットを変更しません。過大な一括入力は飽和し、同じ読み出しの全パケットに既存のホイール情報があればそちらを優先します。[デバイス取り外しロック](https://learn.microsoft.com/en-us/windows-hardware/drivers/kernel/using-remove-locks)は読み取りの完了まで保持します。

[デコーダ単体試験](../../Tests/RS/Mouse/packet.c)では全座標値、正負の全目盛り、壊れた返信、複数パケットを調べます。[コア側の試験](../../Tests/RS/ND2/wheel.inc)は旧ドライバでの静止、ボタンの順序、領域の外に出たときの破棄も検査します。標準版に移す場合は PC-9821 用 API、ホスト側の対応とゲストのドライバを一組として再試験し、従来のホイール設定とゲストを維持します。
