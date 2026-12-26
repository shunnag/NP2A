# fmgenを使えるNP2AをMacでビルドする

[NP2A](../../README.md) · [English](../en/fmgen.md) · [FM音源](sound.md) · [ビルド全般](build.md)

NP2Aの[公式配布版](https://github.com/shunnag/NP2A/releases/latest)はymfm-fixを使います。OPN系の音をfmgenでも聴きたい方は、このページの手順でMac上に **両方を選べる版** を作れます。fmgen版はソースからのビルド専用です。バイナリの配布も、アプリ内の更新機能もありません。

ここでは公式配布版のビルド17と同じソースを使います。完成すると「NP2Aについて」に **0.86.104.260905.17f** と表示されます。末尾の `f` はfmgenを組み込んだ印です。初期設定の音源はymfm-fixなので、起動後に手順4で切り替えてください。

## 1. Macを準備する

- Appleシリコン搭載のMacとmacOS 27.3以降を使います。
- macOS 27.3 SDKとSwift 6.4を含む[Xcode](https://developer.apple.com/xcode/)を「アプリケーション」にインストールします。初回はXcodeを開き、ライセンスの確認と追加コンポーネントのインストールを済ませます。
- ターミナルを開き、次のコマンドをまとめて実行します。`DEVELOPER_DIR` は今のターミナルだけで使うXcodeの場所です。以降も同じウインドウで作業します。

```sh
export DEVELOPER_DIR=/Applications/Xcode.app/Contents/Developer
uname -m
xcodebuild -version
xcrun --sdk macosx --show-sdk-version
xcrun swift --version
git --version
/usr/bin/python3 --version
```

`arm64`、Xcodeのバージョン、SDK 27.3以降、Swift 6.4、Git、Python 3が表示されたら準備完了です。ローカル署名を使うため、有料の開発者登録や更新用の署名鍵は不要です。動作テスト用のディスクはスクリプトが生成します。

## 2. 本体と依存ライブラリを取得する

ホームフォルダに `NP2A-fmgen` を新しく作ります。すでに同名のフォルダがある場合は、別の空き名を `git clone` と `cd` の両方に指定してください。GitHubの「Source code (zip)」には依存ライブラリの中身が入っていないため、Gitで取得します。

```sh
cd "$HOME"
git clone --branch v0.86.104.260905.17 https://github.com/shunnag/NP2A.git NP2A-fmgen
cd NP2A-fmgen
git submodule update --init Vendor/NP2kai Vendor/ymfm-fix Vendor/NeiroKit
Scripts/app-version --fmgen
```

タグを指定したときの `detached HEAD` は正常です。最後に `0.86.104.260905.17f` が表示されます。fmgenはNP2kaiに含まれます。別途ダウンロードしたり、手作業でパッチを当てたりする必要はありません。

## 3. アプリを作って確認する

```sh
Scripts/build-mac --fmgen --test
```

初回のコンパイル中はしばらく表示が変わらないことがあります。`--fmgen` がfmgenを追加し、`--test` が署名と、PC-9821・PC-9801両方の起動、キー入力、映像、音、ステートなどを検査します。両方の `OK` と最後に出る `out/fmgen/NP2A.app` のパスを確認します。

```sh
plutil -extract NP2AVersion raw out/fmgen/NP2A.app/Contents/Info.plist
open -R "$PWD/out/fmgen/NP2A.app"
```

Finderで選択されたのが完成したアプリです。必要なら `~/Applications/NP2A-fmgen/` など専用のフォルダを作り、そこにコピーします。標準版も同じ `NP2A.app` という名前です。上書きを避けるため、別々のフォルダに置いてください。

**初めて切り替える前に**、ゲスト側の作業を保存し、NP2Aを終了して、使うディスクイメージと大切なステートのコピーを取ってください。fmgen版は専用の保存先（`io.github.shunnag.NP2A.fmgen`）を使います。標準版の設定、ROM、SoundFont、再開用データは自動で引き継ぎません。必要なファイルは[保存場所の説明](disks.md#romと保存ファイル)を参考に、fmgen版で改めて選んでください。両版で同じディスクを同時に開かないでください。

## 4. fmgenに切り替える

```sh
open "$PWD/out/fmgen/NP2A.app"
```

1. 「NP2A」→「NP2Aについて」で末尾の `f` を確認します。さらに「ヘルプ」を開いて **⌥** を押し、「診断情報をコピー」を選ぶと、貼り付けた情報の `Core features` に `fmgen yes` と表示されます。
2. 「マシン」→「動作モード」で設定する機種を選びます。作業中の場合は先にゲスト側で保存してください。
3. 「NP2A」→「設定…」→「サウンド」で、使うソフトに対応したOPN系のボードを選びます。例として **PC-9801-86** が使えます。
4. **「FM・SSG音源」→「fmgen」** を選び、作業を保存してから「マシン」→「リセット…」（**⌥⌘R**）を実行します。マシンをリセットすると設定が反映されます。

音源は機種ごとに選べます。両方で使いたい場合はもう一方のモードでも設定してください。OPL3は常にymfm-fixです。MIDIとSoundFontは[別の設定](midi.md)です。

## 5. 更新する・標準版に戻す

- **新しい版に更新する**　[リリース一覧](https://github.com/shunnag/NP2A/releases)で目的のNP2Aのタグ名を確認します。手順2の `v0.86.104.260905.17` と保存先フォルダ名を変えて、手順2〜3を繰り返します。`fluidr3-1` は音源専用です。新しい版の動作を確認するまで、今のアプリを残しておけます。
- **標準版で再開する**　fmgenで保存したステートを開くにはfmgen版が必要です。まずfmgen版で開き、ゲストのソフトでディスクに保存します。ゲストの書き込みが終わったらNP2Aを終了し、標準版でそのディスクを開いて起動します。標準版の自動再開や古いステートの読み込みは避け、ゲストのソフトで保存したデータを開いてください。
- **同じステートを読み直すと音源が戻るとき**　ステートは保存時の音源で再開します。現在の音源設定を使うには、作業を保存してからリセットしてください。[保存状態と音源の関係](sound.md)もご覧ください。

## うまくいかないとき

| 症状 | 確認すること |
| --- | --- |
| `xcodebuild` がCommand Line Toolsを指す | Xcode本体を一度開き、同じターミナルで手順1の `export` を再実行します。 |
| `Scripts/build-mac` が見つからない | `cd "$HOME/NP2A-fmgen"` で手順2のフォルダに移動します。 |
| `Vendor` のファイルが足りない、パッチが一致しない | `git submodule status` の先頭に `-` や `+` があれば、ローカルの変更を退避して手順2の `git submodule update` を再実行します。 |
| 末尾に `f` がない | `--fmgen` を付けてビルドし、`out/fmgen/NP2A.app` を直接開きます。通常のXcodeビルドは標準構成です。 |
| 音源の切り替えが見えない | 末尾が `f` で、OPN系のボードを選んでいるか確認します。 |
| `Dock tile: the reset does not show the bundle's icon` だけが出る | 一時フォルダでアイコン復元の検査に失敗することがあります。手順2のようにホームフォルダ配下に新しく取得し、手順3を再実行してください。 |
| テストで止まる | 出力された `report.json` の `failures` を確認します。[テストの読み方](testing.md)に詳細があります。 |

fmgenのライセンス原文と変更履歴は[Notices/fmgen](../../Notices/fmgen/)、各部の条件は[サードパーティのライセンス表記](../../THIRD-PARTY-NOTICES.md)にあります。
