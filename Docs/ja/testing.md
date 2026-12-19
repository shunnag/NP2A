# アプリのテスト

[NP2A](../../README.md) · [ドキュメント一覧](../README.md) · [English](../en/testing.md)

[ビルド](build.md)したMacアプリのテストには`Scripts/test-mac`を使います。パッケージ単体のテストは`swift test`です。

## まず両モードを確認する

```sh
Scripts/test-mac
```

[スクリプト](../../Scripts/test-mac)は`out/NP2A.app`の署名、ダウンロード用の権限、標準音源の表記と音源本体が同梱されていないことを検査します。PC-9821とPC-9801で生成した起動ディスクを使い、キー入力、映像、FM音、ステート、モード切り替えを検査します。通常のテストは外部に接続しません。

成功すると、各モードの`report.json`のパスと`pc9821 OK`、`pc9801 OK`が出ます。失敗したときは終了コードと`failures`を確認してください。

## 条件を指定して実行する

[セルフテスト](../../App/macOS/SelfTest.swift)は画面を表示せずにアプリのセッション、Metalレンダラ、消音したオーディオ出力を使います。次の例では生成したフロッピーを起動し、キー入力の途中でステートを保存します。

```sh
out/NP2A.app/Contents/MacOS/NP2A --selftest - --core pc9821 --test-floppy --frames 660 \
  --keys '300:n,312:p,324:2,336:a,450:o,462:k' --save-state 410
```

`--selftest -`はアプリのコンテナに実行ごとの一時フォルダを作り、`NP2A_SELFTEST_OUTPUT=`に続けてパスを出力します。手動でパスを渡す場合は`~/Library/Containers/io.github.shunnag.NP2A/Data/`内を使います。Debugビルドでは`/private/tmp/`も使えます。

| オプション | 動作 |
| --- | --- |
| `--core pc9821` / `--core pc9801` | 使用するコア。初期値は`pc9821` |
| `--frames N` | 実時間で実行するフレーム数。初期値は400 |
| `--test-floppy` / `--floppy PATH` | 入力を表示し440 HzのFM音を鳴らすディスクを生成、または指定したフロッピーをFDD1に読み取り専用で挿入。併用不可 |
| `--hdd PATH` | 複数指定可。互換性のあるIDEまたはSASI、次にSCSIに接続してリセット |
| `--blank-hdd` | 出力先に空の5 MBの`blank.hdi`を作り、先頭に接続。フロッピーなしでハードディスクのアクセスランプを検査 |
| `--base-dir DIR` | 既存の`np2a.ini`と`ROMs/`を使用。設定は保存しませんが、`ROMs/README.txt`、`States/`、`ROMs/font.tmp`が作られることがあります |
| `--keys SCRIPT` | アプリのキーボード処理を通して指定したフレームで入力 |
| `--shot-every N` | NフレームごとにPC-98画面を`frame-NNNNNN.png`に出力 |
| `--sample-rate HZ` | 11025、22050、44100、48000、88200、96000 Hz。初期値は44100 |
| `--switch-rate HZ@FRAME` | 指定時点でレートを変更してリセット。変更は保存しません |
| `--save-state FRAME` | `state.np2s`を保存し、その後の音を検査 |
| `--switch` | 実行後に専用の設定とフォルダでモードの切り替えを検査 |

`--switch-rate`と`--save-state`のフレームは総数より前にします。テストディスクが鳴り始めるのは起動・リセットの約250フレーム後です。保存後に少なくとも1秒分の完全な測定区間を残してください。

## 入力を再現する

[ヘッドレスツール](build.md#画面を開かずに実行する)でも`--keys`は同じ書式です。`FRAME:KEY[+HOLD]`をカンマで区切ります。`600:RETURN,900:DOWN,905:z+40`は600フレーム後にRETURN、900で下矢印、905でZを押します。押下期間は既定で6フレーム、この例のZは40フレームです。1秒は約56.4フレームです。

`100:SHIFT+12,102:1`のように押下期間を重ねると同時押しになります。キー名は大文字と小文字を区別しません。

| 種類 | キー名 |
| --- | --- |
| 文字・コード | 英数字、`0x00`〜`0x7f` |
| 操作・移動 | `ESC RETURN SPACE TAB BS UP DOWN LEFT RIGHT HOME ROLLUP ROLLDOWN INS DEL` |
| 修飾・変換・特殊 | `SHIFT CTRL GRPH CAPS KANA XFER NFER STOP COPY HELP` |
| ファンクション | `F1`〜`F10`、`VF1`〜`VF5` |
| テンキー | `KP0`〜`KP9`、`KPPLUS KPMINUS KPASTERISK KPSLASH KPEQUALS KPCOMMA KPPERIOD` |
| 記号 | `MINUS CARET YEN AT LBRACKET RBRACKET SEMICOLON COLON COMMA PERIOD SLASH UNDERSCORE` |

`np2a-headless`では`--mouse`も使えます。移動は`FRAME:DX/DY`、クリックは`FRAME:L[+HOLD]`または`FRAME:R[+HOLD]`です。

## 結果の読み方

`screen.png`はMetalでオフスクリーン描画した画像です。`report.json`には実行結果と画面、コアの通知、キー入力、音声、描画、設定の検査結果が入ります。構成やオプションにより、一部の項目は省略されます。

| 項目 | 確認する内容 |
| --- | --- |
| `result`、`failures` | 合否と失敗理由 |
| `machineType`、`coreVersion`、`apiVersion`、`neiroKitVersion` | 実行した機種と各バージョン |
| `framesRun`、`speedPercent`、`screen`、`keys` | フレーム数、速度、テキスト画面、送信イベント。上の例では12行目に`NP2A BOOT TEST OK`、14行目に`np2aok` |
| `intervals` | 約1秒ごとの`endFrame`、`frames`、`seconds`、`framesPerSecond`、描画回数と消音前の`audioPeak`・`audioRMS`（1.0がフルスケール） |
| `renderer` | リフレッシュ、フレームの更新、アップロード、描画、表示できなかった回数 |
| `audio.rateSwitch` | 変更前後のコアと出力のレート、出力キューとペーサの目標値の一致。音声統計は変更後が対象 |
| `stateSave` | 保存結果、`peakBefore`、`peakImmediatelyBefore`、`peakAfter`、`intervalsAfter`。保存直前に鳴っていた音が保存後に無音になると失敗 |
| `machineTypeSwitch` | 確認の取り消し、機種別の設定・ドライブ・アイコン、最近使った項目、書き込み禁止、ステート、共有SoundFont、起動失敗からの復帰 |

### 描画と操作画面の検査

画面に出さない`CAMetalLayer`をディスプレイの更新に合わせて最大120 Hzで描画します。ディスプレイがない場合や0.5秒間更新がない場合は120 Hzのタイマーを使います。ウインドウサーバが実際に表示した回数は測りません。

- `refreshes`は更新要求、`idleRefreshes`は更新内容がなかった回数です。`framesPublished`は変更された画像の数で、静止画では0になり得ます。`uploads`は転送数、`framesNotShown`は転送前に置き換わった数、`draws`は描画数です。
- `droppedPresents`はGPU処理中の`droppedBusy`と描画先を取得できなかった`droppedNoDrawable`の合計です。フレームが発行されても転送や描画が一度もない場合は失敗します。
- `statusBar`は初回の中央配置、1倍・2倍表示、バーの表示切り替えとクリック先、通知、速度とアクセスランプを検査します。300フレーム以上の実行では起動メディアに応じてランプの点灯を確認します。
- `settingsDefaults`と`settingsRestore`は初期値と復元、リセット待ち、ディスク保持、設定ファイルへの反映を検査します。既存のベースフォルダや標準以外の初期レートでは初期値検査を省略します。
- `settingsAdvanced`、`settingsPanes`、`boardSheets`は英日表示、パネルの高さ、ボード設定シートを検査します。`menus`、`keyMapping`、`machineControls`、`recentImages`、`hardDiskMessage`はヘルプ、キー、機種、履歴、ディスクエラーの案内を扱います。
- `appIcon`はアプリアイコンとモードごとのDock表示を、`midi`は生成音源の読み込み、発音、インジケータ、パニック、復元を確認します。出力先には`help.png`と`devices.png`などもあります。

### 終了コード

| コード | 意味 |
| --- | --- |
| 0 | 合格 |
| 1 | 検査に失敗、または指定フレーム数の実時間の1.5倍＋10秒以内に実行が完了しなかった |
| 2 | 引数や準備のエラー |
| 3 | 全体の時間切れ。上記の実行制限に40秒、`--switch`指定時はさらに60秒を加算 |

## 実際のダウンロードを試す場合

次の2つだけは外部に接続して一時フォルダに音源を取得します。通常の確認には不要です。

```sh
NP2A_TEST_FLUIDR3=1 Scripts/test-mac
NP2A_TEST_FLUIDR3_BACKUP=1 swift test --filter liveSoundFontFallback
```

前者は署名済みアプリで取得・切り替え・削除を確認します。後者はsoba.devのタイムアウトを再現し、[予備の配布元](midi.md#標準音源のダウンロード)からの取得を検証します。
