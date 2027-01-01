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
| [Tests/CoreBench](../../Tests/CoreBench/) · [Scripts/benchmark-core](../../Scripts/benchmark-core) | 3種類のCPUで高速化の有無を比較する起動ディスクと検査プログラム |
| [Scripts/benchmark-app](../../Scripts/benchmark-app) | [等速で動かしたMacアプリのCPU時間](testing.md#アプリ全体のcpu時間を比較する)と描画・音声の統計を比較 |
| [App/Version.xcconfig](../../App/Version.xcconfig) · [Scripts/app-version](../../Scripts/app-version) | [バージョン番号](build.md#バージョンの読み方)と上流の取り込み履歴を照合 |
| [Scripts/export-core-patch](../../Scripts/export-core-patch) | 固定版のNP2kaiに直接適用できる[高速化パッチの書き出し](../../Patches/NP2kai/README.md#上流に適用する--standalone-patch) |
| [Scripts/export-sound-patch](../../Scripts/export-sound-patch) · [Scripts/test-ymfm](../../Scripts/test-ymfm) · [Scripts/test-fmgen](../../Scripts/test-fmgen) | [音源パッチと検証](sound.md)。PCM・音程・音量・保存状態の比較 |
| [Scripts/test-core-patch](../../Scripts/test-core-patch) | Apple Siliconで上流のLibretro版またはSDL3版を2組ビルドし、高速化パッチ単体の適用前後を比較 |

[NP2A.h](../../Sources/NP2CoreAPI/include/NP2A.h)がC APIの定義元です。変更したら`Scripts/gen-core-api`で`NP2ACoreAPI.h`と`np2a_entry.c`を再生成します。Swiftからは各コアのエントリ関数が返す関数テーブルを使います。一方のコアで他方の状態を変えないよう、外部に公開するシンボルを`np2a_core_ia32`と`np2a_core_i286`に限定しています。

## 依存関係を更新する

[.gitmodules](../../.gitmodules)で管理するサブモジュールの内容は直接編集しません。通常は検証済みのリビジョンを使い、更新時にNP2kaiの`wx_alpha`先端、ymfm-fixの`main`先端、NeiroKitとSparkleの最新安定版、Actionsの`actions/checkout`の最新安定メジャーを確認します。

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

[NP21/W の先行修正](../../Patches/NP2kai/np21w.md)は、Kai の更新候補で関連ファイルに変更があると `review-np21w` にパッチ番号と試験名が表示されます。パッチの適用成否と別に確認し、同じ動作が入った場合だけ重複分を外します。
新しい修正の段階でも、たとえば `Scripts/review-np21w --simulate 0117 0142` で指定分が先に入った場合の適用順と最終結果を確認できます。

このとき `Scripts/app-version --update` が[バージョン設定](../../App/Version.xcconfig)の上流3項目を更新します。NP2の版は `np2ver.h`、NP21/WのリビジョンはNP2kaiが取り込んだ履歴（[rev.103/104の例](https://github.com/AZO234/NP2kai/commit/a14bb65f3f4d8a77850fe50344099811b01f0226)）、日付は固定コミットの現地日付を使います。履歴が不足している場合や表記が変わった場合は更新を止めます。NP2Aの新しいビルドを配布する際は `CURRENT_PROJECT_VERSION` だけを進めます。両版で共通です。

反映する場合は、変更のない作業ツリーで`Scripts/bump-upstream --apply`を実行します。新しいブランチにサブモジュールと生成ファイルの変更が残ります。`--commit`を併用した場合のみ、合格時にコミットします。プッシュは行いません。オプションは`Scripts/bump-upstream --help`で確認できます。

コアの更新後は`Scripts/benchmark-core --repeat 0`で[高速化前後の比較試験](performance.md)を実行できます。`--baseline-through 37`を加えると、0037までの高速化を残して以降の変更を検査できます。特に命令のクロック数、アドレス変換、VRAMのアクセス先、GDCの状態読み取りが上流で変わった場合は、パッチを適用できても両方の実装を照合してください。

実CPU記録との照合には `Scripts/test-core-vectors --data out/cpu-vectors --download` を使います。上流の更新時は[命令別の集計](../core-vectors.tsv)と照らし合わせ、既存の差と新たな差を区別してください。手動CIの `hardware_vectors` も同じ照合を実行し、集計に変化があれば差分を表示して失敗します。

### ymfm-fix

候補のチェックには `git -C Vendor/ymfm-fix fetch origin main` と `Scripts/test-ymfm --candidate FETCH_HEAD` を使えます。[更新手順と高速化の設計](ymfm-fix.md)に、上流の関数ごとの照合先と検査名をまとめました。ブロック長、無音の判定、NEONの条件を変える前に[実験記録と見送った案](ymfm-experiments.md)も確認してください。

`Vendor/ymfm-fix`を更新したら、`0027`の依存リビジョン、[ライセンス](../../Notices/ymfm-fix.txt)、[音源の記録](sound.md)を確認します。`Scripts/patch-upstream`は[SSGとFM用の差分](../../Patches/ymfm-fix/)も適用し、`Sources/NP2Core/ymfm/`の`np2_ssg.h`と`np2_operators.h`を再生成します。音源本体の変更時はクロック・減衰表・チャンネル割り当て・保存形式の前提を確認し、`Scripts/test-ymfm --sanitize`と[外部ビルド](sound.md)を再実行します。

### NeiroKit

1. `Vendor/NeiroKit`を安定版タグに切り替え、サブモジュールの参照と[同梱表記](../../THIRD-PARTY-NOTICES.md)内のリリース番号をそろえます。
2. `swift test`と`Scripts/build-mac --test`で、両モードの音量、ステート復元、同梱表記との一致を確認します。
3. 実行中のバージョンはOptionを押しながら「ヘルプ」→「診断情報をコピー」で確認できます。

音の比較では同じ曲、SoundFont、ミキサー設定を使います。0.7以降はSF2の初期減衰値50あたりの減衰が5 dBから2 dBに変わりました。0.15.0ではSF2 2.01のベロシティと音の明るさ、ステレオ定位、GSリバーブ、XGイコライザーに変更があります。0.17.0ではAppleシリコンで条件の合う2音のフィルターをまとめて処理し、離鍵時に対象の音を探す処理も変わりました。[0.18.0](https://github.com/shunnag/NeiroKit/tree/8138d4bacbc009358296d290e88f81eb4bcc64a2)ではGSとXGのマスター音量と調律、GSの同音連打の扱いが変わりました。和音と連続した離鍵に加えて、曲末のフェードが無音に達するか確認します。

[0.19.0](https://github.com/shunnag/NeiroKit/tree/c6a7dc4fa771f841ef0d323190de6fd1a6aded7a)ではXGのVL制御、MUの設定、入力ポートごとのActive Sensingが加わりました。NP2AではVL音色がない場合のGM音色による追加の代用は無効のままです。NP2kaiと同様にゲストからのMIDIリアルタイムメッセージを音源に渡しません。[`realTimeBytes`](../../Tests/NP2KitTests/MIDITests.swift) は両機種でノートオンの途中にFEhが届いても、無通信のまま420 msを過ぎて発音が続くことを確認します。

[0.21.0](https://github.com/shunnag/NeiroKit/releases/tag/0.21.0)ではGSで編集した音色と、SoundFontのコントローラ変調・離鍵後の再生などが変わりました。更新時には既存のMIDIステートと、標準音源での音量も確認します。

[0.25.0](https://github.com/shunnag/NeiroKit/releases/tag/0.25.0)ではコントローラーの操作や離鍵をパート単位で処理します。0.22〜0.24でXGのVL音色の割り当てや調律、モノ／ポリ切り替え、打楽器の処理も変わりました。VL用のブレス設定は既定のオフを保ちます。音源や音量を変えずに、両機種で0.21.0を使っていた配布版の保存状態と、新しい版での連続演奏を確認します。

[0.26.0](https://github.com/shunnag/NeiroKit/tree/0.26.0)ではCore MIDI 2.0のライブ入力処理が変わりました。NP2AはゲストのMIDIバイト列をNeiroCoreへ直接渡します。更新時は両機種でGM・GS・XGの演奏中に作った旧版のステートを読み込み、音色・保持中の音・音量を確認してください。

NeiroKit [0.29.0](https://github.com/shunnag/NeiroKit/tree/0.29.0)への更新では、Appleシリコンでの発音処理、XG・XGliteの電子ドラム、GSのGate Reverbが変わりました。

[0.34.0](https://github.com/shunnag/NeiroKit/releases/tag/0.34.0)への更新には、同時発音数の上限に達した後の和音処理と、XGのVL音色で鍵域に合わせて音量や明るさを変える制御が含まれます。NP2AはゲストのMIDIバイト列を直接渡すため、ライブ演奏用の `refreshesInputDuringRender` は使いません。VLのキースケーリングを初期値から変更するとスナップショットに4バイトの設定が加わります。`vlKeyScalingAcrossBankAndState` はこの設定を変更してからSoundFontを切り替え、保存したステートを両機種で読み直します。

[0.48.0](https://github.com/shunnag/NeiroKit/releases/tag/0.48.0)では、GS・XGのピッチベンド幅に半音単位の値を使います。`guestBendRange` はGMのセント指定も含めて実際の出力周波数を測ります。`sgPartAssignmentAcrossBankAndState` はXGでSGのパート割り当てを変更し、全スロットをオフにした場合も含めてSoundFontの切り替えとステート復元を両機種で検査します。

[0.50.0](https://github.com/shunnag/NeiroKit/releases/tag/0.50.0) では、SoundFont のサンプル補間、フィルター処理を共有する発音、XG の初期反射音の処理が変わりました。ビルド19では 0.48.0 で作成した両機種の計10件のステートを読み込み、音色と復元後の音程を検査します。

[0.51.0](https://github.com/shunnag/NeiroKit/releases/tag/0.51.0) では GM2 の音色選択に対応しました。既存の設定値 0〜9 はそのままに、MPU-PC98II と S-MPU の各ポートに 10 を追加しました。両機種で `gm2ToneSelection` を実行し、自動認識と手動指定、音色がないときの GM への切り替え、ドラムの独立性と復元後の音程を確認します。ビルド20への更新時は 0.48.0 と 0.50.0 のステートも読み込みます。

[0.52.0](https://github.com/shunnag/NeiroKit/releases/tag/0.52.0) では XG 効果音の選択が変わりました。SoundFont のバンク 125 にある音色は、プログラム番号と名前の両方が一致するときに使います。`xgEffectSelection` では、両機種の MPU-PC98II に XG System On を送り、バンク選択の MSB 64・LSB 0・プログラム 34 が `Wind Gust` に対応することを検査します。LSB を 1 にすると選ばれません。検査用の音色は正弦波で、ステート復元後の周波数も確認します。ビルド21では 0.48.0、0.50.0、0.51.0 のステートを読み込みます。

次のコマンドでテスト用のSoundFontと演奏中のステートを作れます。更新前に保存し、同じフォルダを指定して更新後に読み込みます。

```sh
states=$(mktemp -d)
NP2A_TEST_MIDI_STATE_WRITE="$states" swift test -c release --filter MIDIStateCompatibilityTests
# 依存関係を更新してから読み込む
NP2A_TEST_MIDI_STATE_READ="$states" swift test -c release --filter MIDIStateCompatibilityTests
```

PC-9801とPC-9821のそれぞれで既定の設定、GM、GS（SC-88）、XG、XGliteを試します。復元した音色と音程を検査し、音量の比較用にピーク値を表示します。

### Sparkle

[Sparkleの安定版](https://github.com/sparkle-project/Sparkle/releases/latest)から配布アーカイブのバージョンとSHA-256を確認し、[Scripts/release-mac](../../Scripts/release-mac)の `SPARKLE` と `SHA256`、[同梱表記](../../THIRD-PARTY-NOTICES.md)のリンクを更新します。[App Sandboxの設定](https://sparkle-project.org/documentation/sandboxing/)と[署名付きフィード](https://sparkle-project.org/documentation/)の変更点を確認してください。

[App/Updates.plist](../../App/Updates.plist)は配布用です。配布時だけ `NP2A_SPARKLE` を有効にし、フレームワーク、ライセンス、インストーラ用の権限、更新設定を組み込みます。アプリは自身のネットワーク権限でダウンロードし、SparkleのインストーラをXPCで呼び出します。[fmgen版](fmgen.md)とローカル標準版はSparkleを取得しません。

## ローカル検査とCI

リポジトリのルートで次の順に実行します。

```sh
Scripts/patch-upstream --check
Scripts/test-patch-order
Scripts/test-ymfm
Scripts/test-fmgen
Scripts/check-upstream-sources
Scripts/gen-core-api --check
Scripts/port-contract --check
Scripts/check-settings-map
Scripts/check-menu-map
Scripts/check-appcast
Scripts/test-core-devices
Scripts/test-core-sse
Scripts/test-core-pcmp
Scripts/test-core-x87
Scripts/test-core-clocks
swift build
Scripts/check-core-isolation
Scripts/check-licenses
swift test
```

| 検査 | 差があったら確認する場所 |
| --- | --- |
| `patch-upstream` | [パッチ一覧と適用手順](../../Patches/NP2kai/README.md)、`Package.swift`の`NP2A-PATCHED-SOURCES`、パッチ適用済みコピー |
| `test-patch-order` | [解説の書式](../../Patches/NP2kai/README.md#解説の書式)と[適用順](../../Patches/NP2kai/review.md)。`--notes-only` なら、サブモジュールを取得せずに解説、リンク、試験表を確認できます。 |
| `check-upstream-sources` | 上流のCMakeと[Package.swift](../../Package.swift)のソース・定義、[除外理由](../../Scripts/upstream-exclusions.txt)、`NP2KAI_GIT_HASH`、アプリの上流バージョン |
| `gen-core-api` | C APIの定義と生成された関数テーブル |
| `port-contract` | 移植層が提供する機能の一覧。[IA-32](../port-contract.txt)と[i286](../port-contract-i286.txt)を`--check`なしで再生成し、差分を確認 |
| `check-settings-map` | [設定の対応表](../settings-map.tsv)とWindows版のINIテーブル、各コアの`np2a_ini.c` |
| `check-menu-map` | [メニューの対応表](../menu-map.tsv)とWindows版のリソースおよび実行時に追加するコマンド |
| `check-appcast` | 署名鍵を使わずに更新画面の日本語・英語の本文、詳細リンク、バージョン履歴を検査 |
| `check-core-isolation` | 各ビルド先にある`NP2Core.o`と`NP2Core98.o`の公開・共通・弱シンボル |
| `check-licenses` | コンパイル対象、オブジェクトのシンボル、[サードパーティの表記](../../THIRD-PARTY-NOTICES.md)、禁止ファイルの混入 |

設定表の`pc9821`・`pc9801`列は、使用（`live`）、保存のみ（`unused`）、テーブルにない（`absent`）を区別します。`status`は表示パネル、未対応、非表示などを示します。メニュー表の`status`は`present`、`missing`、`not-applicable`です。各スクリプトの`--list`で照合元の一覧を確認できます。

PCIとCirrusは `Scripts/test-core-devices`、レジスタが重なる命令とパックシフトは `Scripts/test-core-sse`、タイマー変更後のRDTSCは `Scripts/test-core-clocks` で検査します。ビルド16の履歴がある場合は `Scripts/benchmark-cirrus-scanout --asan` でカーソル移動前後の画素を旧版と比較できます。

GitHub Actionsはどちらも手動実行（`workflow_dispatch`）で、対応するセルフホストのAppleシリコンランナーが必要です。プッシュ、プルリクエスト、定期実行のトリガーはありません。

- [CI](../../.github/workflows/ci.yml)は標準構成、fmgen追加構成、NeiroKitを取得しない`NP2A_MIDI=0`構成でパッケージをビルド・テストします。単体用に書き出した高速化パッチについても、上流のLibretro版で演奏の進行や部分描画など12種類を2つの画素形式で比較します。Macアプリはローカルで別途テストします。
- [Upstream watch](../../.github/workflows/upstream-watch.yml)は上流更新を試し、既定の`head`では依存関係の比較結果も記録します。

## 公式アプリをリリースする

1. `CURRENT_PROJECT_VERSION` を過去のどの配布版よりも大きくします。Sparkleはこの整数で新旧を比較します。上流の版や日付が変わってもリセットしません。`Scripts/app-version --check` で版番号を確認し、`Docs/ja/releases/<version>.md` と `Docs/en/releases/<version>.md` に変更点と更新時の注意を短く書きます。`Scripts/check-dependencies` で公開前に上流を再確認します。更新があれば差分と互換性を確認し、上記の検査を実行してリリース対象の変更をコミットします。
2. Developer ID Application証明書、[notarytoolのキーチェーンプロファイル](https://developer.apple.com/documentation/security/notarizing-macos-software-before-distribution)、NP2A用のSparkle署名鍵（キーチェーンのアカウント `io.github.shunnag.NP2A`）が必要です。証明書が複数ある場合は `NP2A_SIGN_IDENTITY` に対象のSHA-1を指定します。秘密鍵はリポジトリに保存せず、安全な場所にバックアップします。鍵が見つからない場合は元の鍵を復元し、勝手に作り直さないでください。
3. `git config --local --get np2a.notaryProfile` でこのリポジトリに控えた公証用プロファイル名を確認し、下の `your-notary-profile` を置き換えます。未登録の場合はキーチェーンに作成済みの名前を使います。必要なら `git config --local np2a.notaryProfile "your-notary-profile"` で名前だけを記録できます。パスワードや鍵はキーチェーンで管理してください。`--notarize` を省略すると署名とテストで終了します。

```sh
export DEVELOPER_DIR=/Applications/Xcode.app/Contents/Developer
export NP2A_NOTARY_PROFILE="your-notary-profile"
Scripts/check-dependencies && Scripts/release-mac --notarize
version=$(Scripts/app-version --check)
Scripts/check-appcast "out/releases/$version/appcast.xml"
(cd "out/releases/$version" && shasum -a 256 -c SHA256SUMS)
```

スクリプトは両コアにfmgenがないことを確認し、署名した配布版の構成を検査します。実行テストには署名したコピーと専用のコンテナを使います。公証後にチケットを添付してZIPを作り、ZIPと更新フィードを署名・検証します。出力先は `out/releases/<version>/` です。既存の出力は上書きせず、GitHubへの送信も行いません。

[Sparkleの更新画面](https://sparkle-project.org/documentation/publishing/)には、更新フィードの `description` に埋め込んだMarkdownが表示されます。スクリプトは両言語の本文に該当リリースへのリンクを追加し、`fullReleaseNotesLink` に履歴のURLを設定します。GitHub Releasesの説明文だけを編集しても画面の本文は変わりません。フィードを変更した場合は再署名し、`SHA256SUMS` も更新します。

4. テストしたコミットに `v<version>` の注釈付きタグを付け、ブランチとタグをプッシュします。GitHub Releasesで同じタグを指定し、`NP2A-<version>.zip`、`appcast.xml`、`SHA256SUMS` の3ファイルを添付して最新リリースとして公開します。署名後にファイルを変更すると検証に失敗します。
5. 公開後に [latestのフィード](https://github.com/shunnag/NP2A/releases/latest/download/appcast.xml) とそこに記載されたZIPを認証なしで取得し、署名したファイルとの一致を確認します。ZIPを展開し、`xcrun stapler validate NP2A.app`、`spctl --assess --type execute -vv NP2A.app`、`Scripts/test-mac --bundle-only /path/to/NP2A.app` で確認します。

**音源などアプリ以外のリリースは `--latest=false` にします。** 自動更新はGitHubの最新リリースにある `appcast.xml` を参照するためです。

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
