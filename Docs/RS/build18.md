# NP2A ビルド18を基点にしたRSの検証

[使い方](../../README.md) · [試験](tests.md) · [部分移植](port.md) · [前回の検証](build17.md)

[NP2A 0.86.104.260905.18](https://github.com/shunnag/NP2A/releases/tag/v0.86.104.260905.18)（`56b92fd1`）を第1親、移行前のRS（`c88d3263`）を第2親として統合しました。取得済みのリポジトリを更新したら、[ビルド](../../README.md#macで試す)の前に `git submodule update --init` で依存先をそろえます。

## 通常版との関係

- NP2kai `5939e0c`、ymfm-fix `eda2226`、NeiroKit 0.48.0 を共用します。NP2kaiのパッチは通常版103本とRS固有40本の計143本です。統合時点でRSのCPU・GPU本体とゲスト用ドライバは移行前のままです。
- WSSのPCMと割り込み、CD-ROMの読み出しとパリティ検査、SCSIの起動キー、DOS 3の共有ファイル作成、CPUの例外再開、SYSENTERとSYSEXIT、命令ブレークポイントは基点に入りました。[移植用の差分](port.md)ではこの7項目を重複して出力しません。
- RSのアプリ名、設定・ステートの保存先、署名は独立しています。RSでは通常版の自動更新を使いません。2 CPUでセットアップしたWindows 2000のディスクは1 CPUで使う場合も[APICを有効](windows2000.md#2-cpuでインストールした後に1-cpuで起動する)にしてください。

## 黒い画面と表示の遅れを調べる

通常版の[黒い画面の調査](../ja/testing.md#黒い画面を調べる)と同じ検査を `NP2A-RS.app/Contents/MacOS/NP2A-RS` で実行できます。`NP2A_TRACE_BLACK_FRAMES=1` では、BGRXの画面とページ切り替えに加え、RGB565の通常表示と2枚のボードに分かれた走査線も集計します。端の余白、未使用の1バイト、入力が不完全で受理できなかった画面を除きます。`renderer.windowPresented` はMetalがウインドウに画像を表示したかどうかを示し、画像が黒かどうかとは別に調べられます。

`NP2A_TRACE_PACING=1` では通常版と共通の形式を使います。[Windows 2000の再生試験](../../Scripts/test-rs-app-win2000)の `--trace-pacing` は `NP2A_RS_TRACE_PACING=1` も指定して、RSのページ切り替え、画素検査、ログ出力の区間を区別します。画質の調査と速度の測定は分けて実行します。

## 基点と生成ソースを照合する

```sh
git merge-base --is-ancestor v0.86.104.260905.18 HEAD
git diff --exit-code v0.86.104.260905.18 HEAD -- .gitmodules Vendor
Scripts/app-version --check
Scripts/patch-upstream --check
Scripts/test-rs-export --combinations
Scripts/test-rs-release --all-cores --stress 12800
```

OSの起動を含めるときは[公開版との比較](tests.md#公開版と直接比較する)の手順で検査用のディスクを指定します。
