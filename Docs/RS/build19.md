# NP2A ビルド19を基点にしたRSの検証

[使い方](../../README.md) · [試験](tests.md) · [部分移植](port.md) · [前回の検証](build18.md)

[NP2A 0.86.104.260905.19](https://github.com/shunnag/NP2A/releases/tag/v0.86.104.260905.19)（`18a20156`）を第1親、[移行前のRS](https://github.com/shunnag/NP2A/commit/29d59dfe7b61b9a3dc5ec3881ed27ce0a184aaf4)（`29d59dfe`）を第2親にして統合しました。NP2kai `5939e0c`、NeiroKit 0.50.0、ymfm-fix `0c9a187` は配布版と共通です。統合時点で[共通106本とRS固有40本](../../Patches/NP2kai/README.md)のパッチがあります。

## 実機ROMとフォント

「設定」→「一般」で機種別に選択し、ゲストの作業を保存してリセットします。[対応ファイルと既定値](../ja/disks.md#romと保存ファイル)は共通です。

- 複数CPUでは「システム BIOS」をオフにします。実機BIOSにRSのMPテーブルは追加しません。[Windows 2000の設定](windows2000.md)で2 CPUを選ぶと内蔵BIOSに切り替わります。
- IDEドライブの有効化と外部IDE BIOSの読み込みは別の操作です。新規設定では内蔵のIDE BIOSを使います。IDEの空きスロットを設定しても実機ROMとディスク形状の判定の選択は変えません。
- 外部フォントを使わず `fontface` も空欄なら、PC-98のテキスト画面には内蔵の8×16と16×16の字形を使います。WindowsがGDIで描く文字にはゲストのフォントを使います。
- [GP-IB BIOSのファイルの閉じ忘れ](../upstream-reports/10-gpib-reset.md)は[0146](../../Patches/NP2kai/0146-gpib-reset-open.patch)で独立して修正しました。[NP21/W向け](../../Patches/NP21W/README.md)の試験ではβ7とβ8の各384回のリセットで、ファイルを開いたままにする回数が256回から0回になりました。

## 表示と音声

静止画の再表示、音声を補ったフレーム数と最後の1秒未満の区間の記録は基点に含まれます。RSのGPU計時は同じ描画命令を再表示しても新たな画面として数えません。
[Direct3D 9 の2D画像の読み出し](windows2000-dx9.md#2d画像の読み出しに使わない座標)は統合前のRSですでに修正しています。Windows側の表示ドライバ0.8.127はこの修正だけのために入れ替える必要はありません。

## 再現手順

```sh
git merge-base --is-ancestor v0.86.104.260905.19 HEAD
git diff --exit-code v0.86.104.260905.19 HEAD -- .gitmodules Vendor
Scripts/app-version --check
Scripts/patch-upstream --check
Scripts/port-contract -j 2 --check ia32 i286
Scripts/test-rs-release --all-cores --stress 12800
Scripts/test-rs-export --combinations
Scripts/test-rs-export --build all
```

起動ディスクを加えた検査、保存状態の相互復元と比較の範囲は[公開版と直接比較する](tests.md#公開版と直接比較する)を参照してください。
