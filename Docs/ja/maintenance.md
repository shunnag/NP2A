# 開発と保守

[NP2A](../../README.md) · [ドキュメント一覧](../README.md) · [English](../en/maintenance.md)

[ビルドと開発環境](build.md) · [アプリのテスト](testing.md) · [NP2kaiのパッチ](../../Patches/NP2kai/README.md)

## ソース構成

NP2AはNP2kaiを2つのライブラリとしてビルドし、実行時に一方を使います。MacアプリはSwiftUIとAppKit、映像はMetalで実装しています。

| 場所 | 役割 |
| --- | --- |
| [App/macOS](../../App/macOS/) | ウインドウ、メニュー、設定、アプリのセルフテスト |
| [Sources/NP2Kit](../../Sources/NP2Kit/) | コアの呼び出し、セッションと実行速度の制御、画面、音声、入力、設定とファイルの管理 |
| [Sources/NP2CoreAPI](../../Sources/NP2CoreAPI/) | 2つのコアが共有するCのインターフェイス。ヘッダーのみ |
| [Sources/NP2Core](../../Sources/NP2Core/) | PC-9821用のIA-32コア（`np21kai`）。`port/`が移植層、`patched/`がパッチ適用済みソース |
| [Sources/NP2Core98](../../Sources/NP2Core98/) | PC-9801用のi286コア（`np2kai`）。シンボリックリンクで上流ソース、移植層、パッチ適用済みソースを共有 |
| [Sources/NP2AudioRender](../../Sources/NP2AudioRender/) | Cのリアルタイム音声処理と実行中のコアの関数テーブル |
| [Sources/np2a-headless](../../Sources/np2a-headless/) · [Tests/NP2KitTests](../../Tests/NP2KitTests/) | macOSコマンドラインツールとSwift Testingのテスト |

[NP2A.h](../../Sources/NP2CoreAPI/include/NP2A.h)がC APIの定義元です。変更したら`Scripts/gen-core-api`で`NP2ACoreAPI.h`と`np2a_entry.c`を再生成します。Swiftからは各コアのエントリ関数が返す関数テーブルを使います。一方のコアで他方の状態を変えないよう、外部に公開するシンボルを`np2a_core_ia32`と`np2a_core_i286`に限定しています。

## 依存関係を更新する

[.gitmodules](../../.gitmodules)で管理するサブモジュールの内容は直接編集しません。通常は検証済みのリビジョンを使い、更新時にNP2kaiの`wx_alpha`先端、NeiroKitの最新安定版、Actionsの`actions/checkout`の最新安定メジャーを確認します。

```sh
Scripts/check-dependencies
```

このコマンドはネットワーク経由で上流とGitのインデックス、作業ツリー、ワークフローの指定を照合します。ファイルは変更せず、差があれば終了コード1を返します。

### NP2kai

[Scripts/bump-upstream](../../Scripts/bump-upstream)を使います。以下はそれぞれ独立した確認方法です。

| 対象 | コマンド |
| --- | --- |
| 追従ブランチの先端 | `Scripts/bump-upstream` |
| 現在の固定リビジョン | `Scripts/bump-upstream --ref pinned --no-fetch` |
| 特定のブランチ・タグ・コミット | `Scripts/bump-upstream --ref <ref>` |

既定ではコミット済みのHEADから一時的な作業ツリーを作ります。未コミットの変更は検査に含まれません。`--no-fetch`または`--ref pinned`を指定した場合を除き、上流の参照を取得します。`np2a_upstream.h`とパッチ適用済みファイルを更新し、両コアで検査・ビルド・テストを行い、影響するソースと移植層の差分を報告します。

反映する場合は、変更のない作業ツリーで`Scripts/bump-upstream --apply`を実行します。新しいブランチにサブモジュールと生成ファイルの変更が残ります。`--commit`を併用した場合のみ、合格時にコミットします。プッシュは行いません。オプションは`Scripts/bump-upstream --help`で確認できます。

### NeiroKit

1. `Vendor/NeiroKit`を安定版タグに切り替え、サブモジュールの参照と[同梱表記](../../THIRD-PARTY-NOTICES.md)内のリリース番号をそろえます。
2. `swift test`と`Scripts/build-mac --test`で、両モードの音量、ステート復元、同梱表記との一致を確認します。
3. 実行中のバージョンはOptionを押しながら「ヘルプ」→「診断情報をコピー」で確認できます。

音の比較では同じ曲、SoundFont、ミキサー設定を使います。0.7以降はSF2の初期減衰値50あたりの減衰が5 dBから2 dBに変わりました。0.15.0ではSF2 2.01のベロシティと音の明るさ、ステレオ定位、GSリバーブ、XGイコライザーに変更があります。

## ローカル検査とCI

リポジトリのルートで次の順に実行します。

```sh
Scripts/patch-upstream --check
Scripts/check-upstream-sources
Scripts/gen-core-api --check
Scripts/port-contract --check
Scripts/check-settings-map
Scripts/check-menu-map
swift build
Scripts/check-core-isolation
Scripts/check-licenses
swift test
```

| 検査 | 差があったら確認する場所 |
| --- | --- |
| `patch-upstream` | [パッチ一覧と適用手順](../../Patches/NP2kai/README.md)、`Package.swift`の`NP2A-PATCHED-SOURCES`、パッチ適用済みコピー |
| `check-upstream-sources` | 上流のCMakeと[Package.swift](../../Package.swift)のソース・定義、[除外理由](../../Scripts/upstream-exclusions.txt)、`NP2KAI_GIT_HASH` |
| `gen-core-api` | C APIの定義と生成された関数テーブル |
| `port-contract` | 移植層が提供する機能の一覧。[IA-32](../port-contract.txt)と[i286](../port-contract-i286.txt)を`--check`なしで再生成し、差分を確認 |
| `check-settings-map` | [設定の対応表](../settings-map.tsv)とWindows版のINIテーブル、各コアの`np2a_ini.c` |
| `check-menu-map` | [メニューの対応表](../menu-map.tsv)とWindows版のリソースおよび実行時に追加するコマンド |
| `check-core-isolation` | 各ビルド先にある`NP2Core.o`と`NP2Core98.o`の公開・共通・弱シンボル |
| `check-licenses` | コンパイル対象、オブジェクトのシンボル、[サードパーティの表記](../../THIRD-PARTY-NOTICES.md)、禁止ファイルの混入 |

設定表の`pc9821`・`pc9801`列は、使用（`live`）、保存のみ（`unused`）、テーブルにない（`absent`）を区別します。`status`は表示パネル、未対応、非表示などを示します。メニュー表の`status`は`present`、`missing`、`not-applicable`です。各スクリプトの`--list`で照合元の一覧を確認できます。

GitHub Actionsはどちらも手動実行（`workflow_dispatch`）で、対応するセルフホストのAppleシリコンランナーが必要です。プッシュ、プルリクエスト、定期実行のトリガーはありません。

- [CI](../../.github/workflows/ci.yml)は標準構成に加え、NeiroKitを取得しない`NP2A_MIDI=0`構成でパッケージをビルド・テストします。Macアプリはローカルで別途テストします。
- [Upstream watch](../../.github/workflows/upstream-watch.yml)は上流更新を試し、既定の`head`では依存関係の比較結果も記録します。

## 標準SoundFontを配布する

[標準音源の入手方法](midi.md#標準音源のダウンロード)と[ライセンス表記](../../Notices/FluidR3_GM_GS.txt)を確認し、未変更のSF2と新規出力先を指定します。

```sh
Scripts/package-fluidr3 /path/to/FluidR3_GM_GS.sf2 /path/to/new-directory
```

[スクリプト](../../Scripts/package-fluidr3)が原本のサイズとSHA-256を検証し、表記をgzipヘッダーと別ファイルに残して、展開後の内容も検証します。

- `FluidR3_GM_GS.sf2.gz`と`FluidR3_GM_GS.txt`を`soba.dev/assets/soundfonts/`とGitHubの音源専用リリース`fluidr3-1`に配置します。匿名で取得するにはリリースが公開されている必要があります。
- 音源はアプリやGitの履歴に入れません。予備の配布にはバージョン付きリリースの添付ファイルを使います。アーカイブを変更したらURLとタグを更新し、[StandardSoundFont](../../Sources/NP2Kit/Library/StandardSoundFont.swift)のサイズ・照合値を確認します。
- 選択情報は`NP2A.soundFont.source`、ユーザー指定ファイルは`NP2A.soundFont.path`と`NP2A.soundFont.bookmark`に保存します。各モードの`sf2_file`は使用中のパスの写しです。

## アイコンとドキュメントの画像

FinderとPC-9821動作中のDockには`Neko98-Ra43`を使います。PC-9801動作中のDockは`Neko98-RA2`で、1.44 MB対応を有効にしてリセットした後は`Neko98-DAU2`です。PC-9801用は[ライト・ダークの静止画](../../App/macOS/Assets.xcassets/LegacyIcons/)で、クリアや色合いには追従しません。外観の判定には公開APIでない`AppleIconAppearanceTheme`を参照しています。Debug起動引数`-NP2ADockIcon Neko98-RA2`または`-NP2ADockIcon Neko98-DAU2`で確認できます。

[ドキュメントの画像](../images/)はアプリの[セルフテスト](testing.md#条件を指定して実行する)から取得します。`bundle-icon-512.png`が`np2a.png`、日本語・英語で出力した`devices.png`が`devices-ja.png`・`devices-en.png`です。実際の利用者のファイル名やパスが写っていないことを確認してください。
