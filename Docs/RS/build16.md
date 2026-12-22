# NP2A ビルド16を基点にしたRSの検証

[使い方](../../README.md) · [Windows 2000を2 CPUで使う](windows2000-desktop.md) · [試験](tests.md) · [移植](port.md) · [前回の結果](build15.md)

基点は[公開版 0.86.104.260905.16](https://github.com/shunnag/NP2A/releases/tag/v0.86.104.260905.16)（`a8e6414`）です。統合コミットの第1親がこのタグのコミット、第2親が[移行前のNP2A-RS](https://github.com/shunnag/NP2A/tree/dd450a655244584750fa03c1caafbac46006df48)です。

## 公開版と共有するもの

- NP2kai `5939e0c`、ymfm-fix `7c4ea3a`、[NeiroKit 0.34.0](https://github.com/shunnag/NeiroKit/releases/tag/0.34.0) を両ブランチで固定しています。NP2kaiへのパッチは、公開版の86本をそのまま使い、RS固有の32本を追加した118本です。
- [x87の丸めと変換](../ja/x87.md)、PCI・Cirrusの保存と復元、画面とカーソルの表示、IDEの初期化、シームレスマウス、入力までの早送りと音声の再開は両方で使えます。ビルド15用の部分パッチを重ねる必要はありません。
- PC-9821のRS、複数CPU、APIC、Windows 2000の起動オプション、NPDISPなどは実験ブランチで扱います。PC-9801は従来の80286とV30です。RSのアプリ名・設定・ステートは標準版と分け、Sparkleとリリース処理は無効にしています。

**2 CPU用にセットアップしたWindows 2000はRSで起動してください。** 仮想HDD自体はアプリの保存先を分けても共通です。停止した状態で複製してから試します。1 CPUに戻す場合も[APICを有効にする](windows2000.md#2-cpuでインストールした後に1-cpuで起動する)必要があります。

## 公開版16とRSの速度比較

[比較試験](tests.md#公開版と直接比較する)には公開版のテストプログラム、ディスク、依存関係を使います。双方にIDE初期化の修正0117が入ったため、BIOSを差し替えずに比較できます。実時間の計測はPC-9821の1 CPUが対象です。

## 手元で確認する

タグとRSの履歴のあるクローンで実行します。Windowsのディスクは不要です。

```sh
git merge-base --is-ancestor v0.86.104.260905.16 HEAD
git diff --exit-code v0.86.104.260905.16 HEAD -- .gitmodules Vendor
Scripts/patch-upstream --check
swift test -c release
Scripts/test-rs-suite --full
Scripts/test-rs-release --all-cores --stress 12800
Scripts/test-rs-export --combinations --build all
NP2A_RS_TEST_CPUS=2 Scripts/build-mac --test
Scripts/test-rs-app-cli
Scripts/test-rs-app --cpus 2 --x87
```

Windowsでの確認には[設定手順](windows2000-desktop.md)と[Macアプリでの試験](windows2000-performance.md#macアプリの負荷)を使います。
