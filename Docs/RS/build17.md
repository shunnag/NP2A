# NP2A ビルド17を基点にしたRSの検証

[使い方](../../README.md) · [試験](tests.md) · [部分移植](port.md) · [前回の検証](build16.md)

基点は[公開版 0.86.104.260905.17](https://github.com/shunnag/NP2A/releases/tag/v0.86.104.260905.17)（`befdca2`）です。統合コミットの第1親は公開版、第2親は[統合前のRS](https://github.com/shunnag/NP2A/tree/3780c888d596b8614b80426ec35981abd7d2bae2)です。以前のRSの作業ツリーは `git pull --ff-only origin NP2A-RS` で更新し、`git submodule update --init` を実行してから[ビルド](../../README.md#macで試す)してください。

## 今回の共通化

NP2kai `5939e0c`、ymfm-fix `7c4ea3a`、NeiroKit 0.48.0 を共有します。NP2kaiへのパッチは公開版の93本とRS固有の38本です。PCI機器の列挙と設定、早送りを止めた直後の画面、Cirrusのカーソル描画、SSE・SSE2・MMX、PIT変更後のRDTSCは公開版に入りました。マウス入力の再生と指定フレームの撮影も両方で使えます。

RSはPC-9821の実験用CPU・GPUと複数CPUの検証を続けます。設定とステートは標準版と分離し、公式版の配布処理と自動更新は無効です。2 CPUで導入したWindows 2000は1 CPUで使うときも[APICを有効](windows2000.md#2-cpuでインストールした後に1-cpuで起動する)にしてください。テストにはシャットダウンしたディスクの複製を使います。

## 手元で確認する

```sh
git merge-base --is-ancestor v0.86.104.260905.17 HEAD
git diff --exit-code v0.86.104.260905.17 HEAD -- .gitmodules Vendor
Scripts/patch-upstream --check
swift test -c release
Scripts/test-rs-suite --full
Scripts/test-rs-release --all-cores --stress 12800
Scripts/test-rs-export --combinations --build all
NP2A_RS_TEST_CPUS=2 Scripts/build-mac --test
Scripts/test-rs-app-cli
Scripts/test-rs-app --cpus 2 --x87
Scripts/test-rs-app-display --cpus 2
```
