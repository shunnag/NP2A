# ビルドと開発環境

[NP2A](../../README.md) · [ドキュメント一覧](../README.md) · [English](../en/build.md)

[Macアプリの起動手順](../../README.md)では最短の手順を紹介しています。ここでは検証付きビルド、Swiftパッケージ、各種オプションを扱います。

## 環境を準備する

- Appleシリコン（arm64）、macOS 27.3以降、macOS 27.3 SDKとSwift 6.4を含むXcodeを使います。[Package.swift](../../Package.swift)のSwift tools versionは6.2です。
- コマンドはリポジトリのルートで実行します。Gitのサブモジュールとシンボリックリンクを使うため、ソースはGitで取得してください。

```sh
git clone https://github.com/shunnag/NP2A.git
cd NP2A
git submodule update --init Vendor/NP2kai Vendor/ymfm-fix Vendor/NeiroKit
```

NP2kaiの中にあるVST3 SDKやCMakeモジュールは不要です。再帰的に取得していてもビルド対象から除外されます。通常のビルドは取得済みのリビジョンを使います。

## Macアプリ

ローカルビルドにはアップデート機能を組み込みません。fmgenを使う場合は、[fmgen版を作る手順](fmgen.md)に沿って進めてください。

```sh
Scripts/build-mac --test
open out/NP2A.app
```

[build-mac](../../Scripts/build-mac)はローカルパッチとC APIの整合性を確認し、Release版を作成して署名を検証します。アプリはローカル署名で、App SandboxとHardened Runtimeを使います。

| 目的 | コマンド |
| --- | --- |
| ビルドだけ行う | `Scripts/build-mac` |
| 作成したアプリで両モードを確認する | `Scripts/build-mac --test` |
| fmgenも選べる版を検査し、`out/fmgen/NP2A.app`に配置する | `Scripts/build-mac --fmgen --test` |
| 既存のアプリを再検査する | `Scripts/test-mac` または `Scripts/test-mac /path/to/NP2A.app` |
| パッチの変更からソースを再生成して検査する | `Scripts/build-mac --refresh-patches --test` |

成功すると`out/NP2A.app`に配置し、以前のローカルビルドは`.build/NP2A-mac/Previous-*/`に退避します。`--test`を付けた場合は合格後に置き換えます。テスト内容とレポートの読み方は[アプリのテスト](testing.md)を参照してください。

Xcodeでは[NP2A.xcodeproj](../../NP2A.xcodeproj)の共有スキーム`NP2A`を実行します。通常のXcodeビルドはリポジトリ内のパッチ適用済みソースをそのまま使います。`--refresh-patches`は該当ファイルを上書きするため、[パッチの手順](../../Patches/NP2kai/README.md)に沿って使ってください。

### バージョンの読み方

「NP2Aについて」と「診断情報をコピー」に表示する `0.86.104.260905.15` は、左から順にNP2のベース版 `0.86`、[NP21/W](https://github.com/SimK98/np21w/blob/main/version.html) のリビジョン `104`、[NP2kaiの固定コミット](https://github.com/AZO234/NP2kai/commit/5939e0c6d5985c4c08fc70f289a83290e5d3e6f7) の日付 `260905`（2026年9月5日）、NP2Aのビルド番号 `15` です。fmgenを組み込んだ版は `0.86.104.260905.15f` です。選択中の音源を変えても末尾は変わりません。

`Scripts/app-version` と `Scripts/app-version --fmgen` でビルド前に確認できます。アプリの `Info.plist` では `NP2AVersion` に完全な表記を保存し、macOSの[バージョン](https://developer.apple.com/documentation/bundleresources/information-property-list/cfbundleshortversionstring)と[ビルド番号](https://developer.apple.com/documentation/bundleresources/information-property-list/cfbundleversion)にはそれぞれ `0.86.104` と `15` を使います。

## Swiftパッケージとテスト

```sh
swift build
swift test
swift run np2a-headless --frames 600 --output .build/boot.png
```

[NP2Kit](../../Sources/NP2Kit/)はアプリとコマンドラインツールで共有するライブラリです。テストは独自のブートセクタを持つフロッピーなどを一時フォルダに生成します。ROMやOSイメージを用意する必要はありません。

iOS 27.3 SDKを使ってarm64向けのライブラリもビルドできます。iOSアプリはありません。

```sh
swift build --triple arm64-apple-ios27.3 --sdk "$(xcrun --sdk iphoneos --show-sdk-path)" --target NP2Kit
```

### 画面を開かずに実行する

`swift run np2a-headless --help`で全オプションを確認できます。標準では一時フォルダで可能な限り速く実行し、音声ピークとRMSを全体および1,000フレーム単位で出力します。

| 目的 | オプション |
| --- | --- |
| 機種・速度を選ぶ | `--core pc9821`（標準）、`--core pc9801`、`--realtime` |
| メディアを接続する | `--fdd`、`--hdd`（複数可）、`--cd`（PC-9821）、`--rom-dir` |
| 入力を再現する | [`--keys`、`--mouse`](testing.md#入力を再現する) |
| 映像・テキスト・音声を記録する | `--output`、`--shot-every N`と`--shot-dir`、`--print-text`、`--wav` |
| モード切り替えを繰り返す | `--switch-stress N`。両コアで生成ディスクを起動し、1往復ごとに一時オブジェクトを解放。開始時・初回後・終了時のメモリ使用量とピークを表示。`--soundfont`も指定可能 |

動作確認用のフロッピーを作ってPC-9801でキー入力を確認する例です。

```sh
swift run np2a-headless --write-test-floppy .build/np2a-test.hdm
swift run np2a-headless --core pc9801 --fdd .build/np2a-test.hdm --frames 660 --keys '300:n,312:p,324:2,336:a' --print-text --output .build/pc9801.png
```

テキスト出力の12行目に`NP2A BOOT TEST OK`、14行目に`np2a`が表示されます。

## 機能を選んでビルドする

標準構成では[ymfm-fix](sound.md)、SB16、MIDIを有効にし、fmgenは組み込みません。SwiftPMでは構成ごとに別の`--scratch-path`を指定します。

```sh
NP2A_FMGEN=1 swift build --scratch-path .build/fmgen
NP2A_SB16=0 swift build --scratch-path .build/no-sb16
NP2A_MIDI=0 swift build --scratch-path .build/no-midi
```

- **fmgen** — `NP2A_FMGEN=1`で、最適化版のfmgenを追加します。初期値はymfm-fixのままです。OPN対応ボードの「サウンド」で切り替えてリセットします。OPL3は常にymfm-fixです。
- **Sound Blaster 16** — 無効時は`SUPPORT_SOUND_SB16`と`NP2A-SB16-SOURCES`を除外します。`np2a_nosb16.h`には型とIDだけが残ります。SB16を選択した設定はボードなしで起動し、SB16使用中に保存したステートの読み込みはエラーとなり、マシンをリセットします。
- **MIDI** — 通常は[NeiroKit](https://github.com/shunnag/NeiroKit)のNeiroCoreをリンクします。C APIには0.9.0以降が必要です。固定バージョンは[同梱表記](../../THIRD-PARTY-NOTICES.md)で確認できます。テストと`np2a-headless`はNeiroTestSupportもリンクします。`NP2A_MIDI=0`なら`Vendor/NeiroKit`なしでビルドでき、MIDIポートは未接続になります。

`optionalFeaturesMatchTheBuild`は実際の機能とビルド指定を照合します。SB16の有無をまたぐステートのテストは次の順で実行します。

```sh
NP2A_TEST_SB16_STATE="$PWD/.build/sb16.s0" swift test --filter optionalFeaturesMatchTheBuild
NP2A_SB16=0 NP2A_TEST_SB16_STATE="$PWD/.build/sb16.s0" swift test --scratch-path .build/no-sb16 --filter optionalFeaturesMatchTheBuild
```

## 配布前の確認

[LICENSE](../../LICENSE)と[サードパーティのライセンス表記](../../THIRD-PARTY-NOTICES.md)を確認してください。同梱表記は「ヘルプ」→「謝辞」でも確認できます。

- [ymfm-fixのBSD 3条項の表記](../../Notices/ymfm-fix.txt)を同梱します。fmgenを追加する場合は商用利用などの条件も確認し、[原文と変更内容](../../Notices/fmgen/)を同梱します。
- NP21/W由来のSound Blaster 16コードにはライセンスの変更履歴があります。配布構成から除く場合は`NP2A_SB16=0`を指定し、[Scripts/check-licenses](../../Scripts/check-licenses)でCT1741、CT1745、SB16ボードのシンボルが含まれないことを確認できます。
- NeiroKitの表記はMIDIなしのビルドでも残ります。`Scripts/check-licenses`はサブモジュールがある場合に原文と照合し、ない場合は検査を省略したことを表示します。

ROM、フォント、サンプル音源、ディスクイメージ、SoundFont本体をリポジトリに追加しないでください。[保守ガイド](maintenance.md#ローカル検査とci)に依存関係とライセンスの検査手順があります。
