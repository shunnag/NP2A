# アプリのテスト

[NP2A](../../README.md) · [ドキュメント一覧](../README.md) · [English](../en/testing.md)

[ビルド](build.md)したMacアプリのテストには`Scripts/test-mac`を使います。パッケージ単体のテストは`swift test`です。
高速化パッチの有無で同じ入力を比較する手順は[コアの性能と互換性](performance.md)を参照してください。
音源ごとの出力比較と旧版を含む速度測定は[FM音源](sound.md)にまとめています。

## まず両モードを確認する

```sh
Scripts/test-mac
```

[スクリプト](../../Scripts/test-mac)は`out/NP2A.app`の署名、ダウンロード用の権限、標準音源の表記と音源本体が同梱されていないことを検査します。PC-9821とPC-9801で生成した起動ディスクを使い、キー入力、映像、FM音、ステート、モード切り替えを検査します。通常のテストは外部に接続しません。

成功すると、各モードの`report.json`のパスと`pc9821 OK`、`pc9801 OK`が出ます。失敗したときは終了コードと`failures`を確認してください。

## 実機 ROM を使わずにフォントと ROM の選択を検査する

```sh
swift build -c release --product np2a-headless
Scripts/test-font "$(swift build -c release --show-bin-path)/np2a-headless" --output "$(mktemp -d)/specimen"
Scripts/test-core-devices
```

大文字と小文字を区別するボリュームの書き込み可能なディレクトリを指定すると、表記の違う ROM が複数ある場合の検出、優先順位、無効化を両機種で検査できます。検査用に作る一時フォルダは終了時に削除します。

```sh
NP2A_TEST_ROM_ROOT=/Volumes/CaseSensitive swift test -c release --filter romNamesFromOtherSystems
```

[フォント試験](../../Scripts/test-font)は独自の起動セクタでかな、漢字、英数字、記号を PC-98 のテキスト VRAM に書きます。読み取り専用の空フォルダ、存在しないフォント名、ヒラギノ角ゴシック W3、合成した外部フォントとその無効化を両機種で検査します。画像が不要なら `--output` とその引数を省略できます。[機器試験](../../Tests/CoreBench/Devices/rom.inc)は外部 ROM のテストデータを命令として実行せず、リセット直後に実際のメモリを照合します。

内蔵の NP2A Dot 16 は [固定した版の DotGothic16](https://github.com/fontworks-fonts/DotGothic16/tree/14517183ab2f75e8bccafc5a0bff6685d268c687) から再生成できます。`Scripts/generate-dot16 /path/to/DotGothic16-Regular.ttf | cmp - Sources/NP2Core/port/dot16.h` で比較します。通常ビルドでは TTF の取得やインストールは不要です。生成物には [OFL 1.1](../../Notices/NP2A-Dot-16.txt) が適用されます。

## 条件を指定して実行する

[セルフテスト](../../App/macOS/SelfTest.swift)は画面を表示せずにアプリのセッション、Metalレンダラ、消音したオーディオ出力を使います。次の例では生成したフロッピーを起動し、キー入力の途中でステートを保存します。

```sh
out/NP2A.app/Contents/MacOS/NP2A --selftest - --core pc9821 --test-floppy --frames 660 \
  --keys '300:n,312:p,324:2,336:a,450:o,462:k' --save-state 410
```

`--selftest -`はアプリのコンテナに実行ごとの一時フォルダを作り、`NP2A_SELFTEST_OUTPUT=`に続けてパスを出力します。手動でパスを渡す場合は`~/Library/Containers/io.github.shunnag.NP2A/Data/`（fmgen版は `~/Library/Containers/io.github.shunnag.NP2A.fmgen/Data/`）内を使います。Debugビルドでは`/private/tmp/`も使えます。

| オプション | 動作 |
| --- | --- |
| `--core pc9821` / `--core pc9801` | 使用するコア。初期値は`pc9821` |
| `--frames N` | 実時間で実行するフレーム数。初期値は400 |
| `--playback-only` | 画面と再生結果の記録後に終了。操作画面や周辺機器の追加検査を省きます。`--switch`とは併用不可 |
| `--playback-timeout N` | `--playback-only` の再生期限を正の整数で秒指定。省略時は `10 + 1.5 × フレーム数 ÷ 56.4` 秒。Macのスリープ中は計測を止めます。実際の上限は `playbackLimitSeconds` に記録されます。 |
| `--presentation-window` | `--playback-only` の映像を入力を受け取らない小窓に表示。既定は画面外での描画です。 |
| `--presentation-start N` | `--presentation-window` の小窓をNフレーム目から表示。1以上で終了フレーム未満の値を指定します。 |
| `--report-only` | `--selftest -` で、JSON を標準出力の `NP2A_SELFTEST_REPORT=` に返します。終了時に今回生成した画像、保存状態、レポートを一時フォルダごと片付けます。出力先を指定した場合は開始前にエラーになります。反復試験では `Scripts/test-mac --report-only` でも使えます。 |
| `--core-bench` | `Scripts/benchmark-app` 用。`--selftest -` で標準入力から1,024バイトの起動セクタを受け取ります。ほかのディスクや設定フォルダとは併用できません。 |
| `--test-floppy` / `--floppy PATH` | 入力を表示し440 HzのFM音を鳴らすディスクを生成、または指定したフロッピーをFDD1に読み取り専用で挿入。併用不可 |
| `--hdd PATH` | 複数指定可。互換性のあるIDEまたはSASI、次にSCSIに接続してリセット |
| `--blank-hdd` | 出力先に空の5 MBの`blank.hdi`を作り、先頭に接続。フロッピーなしでハードディスクのアクセスランプを検査 |
| `--base-dir DIR` | 既存の`np2a.ini`と`ROMs/`を使用。設定は保存しませんが、`ROMs/README.txt`、`States/`が作られることがあります |
| `--keys SCRIPT` | アプリのキーボード処理を通して指定したフレームで入力 |
| `--mouse SCRIPT` | 指定したフレームでゲストにマウス入力を送信。アプリでは`--playback-only`が必要 |
| `--shot-at N` | 指定フレームの画面を保存。`--playback-only`が必要。1から`--frames`までの異なる番号を複数指定可能 |
| `--shot-every N` | NフレームごとにPC-98画面を`frame-NNNNNN.png`に出力 |
| `--sample-rate HZ` | 11025、22050、44100、48000、88200、96000 Hz。初期値は44100 |
| `--switch-rate HZ@FRAME` | 指定時点でレートを変更してリセット。変更は保存しません |
| `--save-state FRAME` | `state.np2s`を保存し、その後の音を検査 |
| `--switch` | 実行後に専用の設定とフォルダでモードの切り替えを検査 |

`--switch-rate`と`--save-state`のフレームは総数より前にします。テストディスクが鳴り始めるのは起動・リセットの約250フレーム後です。保存後に少なくとも1秒分の完全な測定区間を残してください。

## コアの試験をMacアプリで再生する

コアの比較に使った自作ディスクを1枚ずつ書き出せます。先に `Scripts/test-mac` でアプリのコンテナを作ります。次の例はPC-9821で画面を連続更新しながらFMを鳴らします。

```sh
run=$(mktemp -d "$HOME/Library/Containers/io.github.shunnag.NP2A/Data/tmp/NP2A-run.XXXXXXXX")
Scripts/benchmark-core --case mixed --write-disk "$run/mixed.hdm"
out/NP2A.app/Contents/MacOS/NP2A --selftest "$run/report" --playback-only --core pc9821 \
  --floppy "$run/mixed.hdm" --sample-rate 96000 --frames 1800
```

`--write-disk` は自作の `--case` 1件を指定し、未使用のファイル名に書き出します。`overlay` で文字と画像の合成、`score` で垂直同期を待ちながらの連続演奏を確認できます。どちらもPC-9801で実行できます。フレームの更新は `report.json` の `renderer`、音声の不足や破棄は `audio.underruns` と `audio.droppedFrames` で確認します。

### アプリ全体のCPU時間を比較する

```sh
Scripts/build-mac --test
Scripts/benchmark-app --baseline-through 37 --repeat 5 > app-times.tsv
Scripts/benchmark-app --x87 --repeat 4 > x87-app-times.tsv
```

[benchmark-app](../../Scripts/benchmark-app) は比較版を一時フォルダに作り、ビルド直後の標準版と交互に実行します。最初の例では比較版が0037までの高速化を適用し、画面を通常のコピーで描画します。番号を省くと比較版から高速化パッチをすべて外します。描画の違いだけを調べるには、手元の高速化パッチの最大番号を指定します。

PC-9821とPC-9801の `mixed`、PC-9821の `overlay` と `score` を96 kHzで各1,800フレーム動かします。5組なら計40回、待ち時間は25分前後です。`cpu_s` は1実行のCPU時間（秒）です。`elapsed_s`、画面の取得数や描画失敗、音声の不足や破棄も確認してください。速度制限のある実時間試験です。

2つ目の例の `--x87` では両版が同じ描画方法を使います。比較版は既定で0099までの高速化と、精度制御などの修正をすべて含みます。PC-9821で `x87-madd53`、`x87-div`、`x87-3d` を実行し、同じ試験の全実行で画面の転送方法とゲストの処理回数（`guest_progress`）が一致することも確認します。

どちらもアプリが一時ディスクを作り、読み取り専用で起動します。アプリはディスクが変更されていないことを確認し、標準出力に結果を返してから一時ファイルを削除します。計測スクリプトにアプリのコンテナを読み書きする権限は不要です。

#### 表示前に画像が置き換わった場合

`framesNotShown` は描画側が取得する前に次の画像が届いた枚数です。`droppedPresents` は描画要求があっても描画できなかった回数です。前者が増えたら、アプリが返すJSONの `renderer.refreshSource` と、各区間の `intervals[].refreshes` を `seconds` で割った値を確認します。

M4 Maxの120 Hz画面でPC-9801の `mixed` を各4回、順序を入れ替えて比較しました。両版とも共有バッファを使い、[ビルド13のソース](https://github.com/shunnag/NP2A/tree/v0.86.104.260905.13)には計測用の入出力だけを追加しました。8回ともゲストの処理回数は122,638回で、描画要求の失敗、音声の不足・破棄、再同期はありませんでした。

| 版 | 各回の表示前の置き換え（枚） | 合計 / 発行枚数 | 各回で最も少なかった毎秒の画面更新通知 |
| --- | --- | ---: | --- |
| ビルド13 | 20、36、2、2 | 60 / 6,472 | 72.6、69.0、110.3、115.6 |
| 0106まで適用 | 0、16、0、33 | 49 / 6,472 | 119.1、76.2、118.9、57.8 |

画面更新の通知が少ない区間で置き換えが集中しました。実行ごとのばらつきが大きく、この差から描画性能の向上や低下は判断できません。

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

アプリと`np2a-headless`の`--mouse`は同じ書式です。相対移動は`FRAME:DX/DY`、シームレスマウスの絶対位置は`FRAME:@X/Y`（各軸0〜65535）、ボタンは`FRAME:L[+HOLD]`または`FRAME:R[+HOLD]`で指定します。押下期間の既定は6フレームです。

アプリに`--playback-only --frames 90 --mouse '12:@32768/32768,15:L+2,33:4/-5' --shot-at 45 --shot-at 90`を渡すと、中央でクリックしてから相対移動し、45・90フレーム目を保存します。`--shot-every`と重なるフレームは1枚だけ保存します。`--mouse`と`--shot-at`は`--core-bench`と併用できません。

## 結果の読み方

`screen.png`はMetalでオフスクリーン描画した画像です。`report.json`には実行結果と画面、コアの通知、キー入力、音声、描画、設定の検査結果が入ります。構成やオプションにより、一部の項目は省略されます。

| 項目 | 確認する内容 |
| --- | --- |
| `result`、`failures` | 合否と失敗理由 |
| `appVersion`、`includesFMGen` | [完全なバージョン](build.md#バージョンの読み方)と、実行中のコアにfmgenが含まれるかどうか |
| `machineType`、`coreVersion`、`apiVersion`、`neiroKitVersion` | 実行した機種と各バージョン |
| `processCPUSeconds`、`elapsedSeconds` | 実行中にアプリ全体が使ったCPU時間と経過時間（秒）。CPU時間は描画・音声を含む全スレッドの合計。開始前の準備、一時停止中の作業、GPUの実行時間は除外 |
| `framesRun`、`speedPercent`、`screen`、`keys` | フレーム数、速度、テキスト画面、送信イベント。上の例では12行目に`NP2A BOOT TEST OK`、14行目に`np2aok` |
| `mouse`、`screenshots` | マウスの送信済みイベント数と最終フレーム以降の未送信数、保存した画面のパス一覧 |
| `intervals` | 約1秒ごとの`endFrame`、`frames`、`seconds`、`framesPerSecond`、描画回数と消音前の`audioPeak`・`audioRMS`（1.0がフルスケール） |
| `renderer` | リフレッシュ、フレームの更新、アップロード、描画、表示できなかった回数 |
| `audio.rateSwitch` | 変更前後のコアと出力のレート、出力キューとペーサの目標値の一致。音声統計は変更後が対象 |
| `stateSave` | 保存結果、`peakBefore`、`peakImmediatelyBefore`、`peakAfter`、`intervalsAfter`。保存直前に鳴っていた音が保存後に無音になると失敗 |
| `machineTypeSwitch` | 確認の取り消し、機種別の設定・ドライブ・アイコン、最近使った項目、書き込み禁止、ステート、共有SoundFont、起動失敗からの復帰 |

### 描画と操作画面の検査

`newDiskSheet` は「起動セクタを空にする」の初期状態とオンにした画面を比較します。HDIとNHDでは初期状態でオフ、ほかの形式では非表示であることを確認します。NHDの画面は `new-disk.png` でも確認できます。

画面に出さない`CAMetalLayer`をディスプレイの更新に合わせて最大120 Hzで描画します。ディスプレイがない場合や0.5秒間更新がない場合は120 Hzのタイマーを使います。ウインドウサーバが実際に表示した回数は測りません。

- `refreshes`は更新要求、`idleRefreshes`は更新内容がなかった回数です。`framesPublished`は変更された画像の数で、静止画では0になり得ます。
- `uploads`は描画側が取り込んだ画像の数です。このうち`sharedFrames`は共有メモリを使った数です。`uploads - sharedFrames`でテクスチャへの追加コピー回数が分かります。`framesNotShown`は取り込み前に置き換わった数、`draws`は描画数です。
- `droppedPresents`はGPU処理中の`droppedBusy`と描画先を取得できなかった`droppedNoDrawable`の合計です。フレームが発行されても取り込みや描画が一度もない場合は失敗します。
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

### 黒い画面を調べる

画面が黒いままのときは、Option を押しながら「ヘルプ」→「診断情報をコピー」を選び、`[Video]` を確認します。

- `Latest published frame` は直近の画像です。`none` は未受信、`all black` は全面が黒、`colour only on the outermost row or column` は外周 1 画素にだけ色がある状態です。コピー時だけ調べ、画像や画素値を記録しません。
- `Window presentation` は、ウインドウを開いたり再表示したりしてから Metal の表示通知が一度でも届くと `confirmed` になります。直近の画像が映ったかまでは分かりません。
- 数秒後にもう一度コピーします。画像番号が進むときは `Renderer activity` で画面更新の要求（`refreshes`）、転送（`uploads`）、描画（`draws`）のどこまで進んでいるかを比べます。静止画では番号が進まないことがあります。

`NP2A_TRACE_BLACK_FRAMES=1` で起動すると、再生中に描画側へ渡した画像の総数と、表示範囲のRGBがすべて0だった数が、レポートの `publications.total` と `publications.black` に入ります。行末の余白と各画素の未使用の1バイトは無視します。全画面を調べるため、速度測定時には無効にしてください。

`--presentation-window` は通常ウインドウと同じ画面部品を使います。`renderer.windowPresented` は、Metalが画像を実際に表示した時刻を返したときに真になります。黒い画像でも表示できれば真になります。

`renderer.windowRetries` は、Metalが表示時刻に0を返した後、同じ画像を再送した回数です。静止画では次の更新を待って最大7回まで間隔を広げて試します。新しい画像が届いたら、そちらを優先します。

次の例では、まず画面外で再生し、300フレーム目に小窓を開いて、静止中の画像も表示できることを調べます。

```sh
NP2A_TRACE_BLACK_FRAMES=1 out/NP2A.app/Contents/MacOS/NP2A --selftest - --report-only \
    --playback-only --test-floppy --frames 360 --presentation-window --presentation-start 300
```

画面が点灯しているMacで `NP2A_TEST_PRESENTATION=1 Scripts/test-mac --report-only` を実行すると、小窓での表示試験も行います。

### 画面転送と音切れを切り分ける

アプリの自己検査レポートで `audio.underruns` は再生開始後に音声が足りなかった呼び出しの回数、`audio.underrunFrames` はそのときに無音で補った音声フレームの合計です。例えば 256 フレームの要求に 128 フレームしか届かなければ、1 回、128 フレームと記録します。秒数は `audio.sampleRate` で割って求めます。区間ごとの値は `audioUnderrunFrames` です。再生準備と早送り中の無音、待ち時間を抑えるために捨てた音声は含みません。

自己検査の音声計測では、最後の定期記録から終了までの分を `audio.partialInterval` に分けて記録します。1 秒ごとの `intervals` だけを使う速度や保存前後の判定には含めません。途中で音声出力を作り直さなかった場合は、両方を足すと不足回数、無音で補ったフレーム数、破棄したフレーム数の合計と照合できます。

アプリの起動時に `NP2A_TRACE_PACING=1` を指定すると、通常速度のフレームから、開始の遅れ、コアの経過時間・スレッドCPU時間とその差、画面の引き渡し、音声バッファーの不足回数の増分がそれぞれ最大だった例を選びます。音声不足があった最初の12例も残します。同一フレームが複数の項目に入ることがあります。終了時に次の2行を1組として標準出力に書きます。時刻と時間はナノ秒単位です。

- `NP2A_PACING` の順はフレーム番号、開始の遅れ、コアの経過時間、コア実行後の処理時間、音声の残量と目標（フレーム）、不足回数の累計です。
- `NP2A_PUBLICATION` の順はフレーム番号、開始・コア終了・引き渡し終了の時刻、コアと引き渡しのスレッドCPU時間、画像取得・転送判断終了・ロック待ち開始・ロック取得・解放の時刻、画像更新・寸法変更の有無、通知数、開始時の音声残量、不足回数の増分です。コピーがなければロック関連の3欄は0です。
- `NP2A_AUDIO_DROP` は、再生待ちの音を捨てて遅延を戻したときに出ます。順にフレーム番号、終了時刻、前回の終了からの時間、前回まで出力済み音声フレーム数が同じだった観測時間、前回と今回のキュー残量、目標量、破棄数の増分です。後半4項目の単位は音声フレームです。連続した通常速度の試料で検出し、最初の12件と、それ以降で破棄数が最大の1件を残します。音声側は別スレッドで動くため、出力機器の停止時間やコールバックの実行時刻は確定できません。

経過時間とスレッドCPU時間の差には、ほかの処理を待った時間やOSによる中断も含まれます。画素や通知本文は出力しません。

## 機種切り替え後のメモリを調べる

コマンドライン版で、PC-9821とPC-9801を交互に起動し、各回の起動メッセージと終了処理を確認できます。1往復ごとに一時オブジェクトを解放してからメモリ使用量を読みます。

```sh
swift run -c release np2a-headless --switch-stress 12000 --frames 420
```

M4 Maxでの1回の実行では、24,000回とも起動し、初回後から終了時までの増加は約1.1 MiBでした。一時オブジェクトを終了まで保持した従来のコマンドでは約69.7 MiB増えていました。これはウインドウを開かない検査プロセスの値です。使用量にはアロケーターが再利用する領域も含まれます。

## PC-9800版Windows 2000のセットアップを確認する

日本語版Windows 2000 ProfessionalのPC-9800用CD（1999年12月版）をお持ちの場合に限り、[起動試験](../../Scripts/test-core-win2000)を実行できます。Xcode、Python 3、7-Zip（`7zz` または `7z`）を使います。ISOのパスは手元のものに置き換えてください。

```sh
Scripts/test-core-win2000 --iso "/path/to/PC-9800.iso" --matrix
Scripts/test-core-win2000 --iso "/path/to/PC-9800.iso" --matrix --baseline-through 99
```

PC-9821のPentium III、拡張メモリ64 MB、16ビットI/Oで、CDから読み出した4枚の起動ディスクと一時的な1,024 MBのHDI・NHDを使います。機種の自動選択に加え、`--matrix` ではF5から「10MHz」と「10MHz（2nd タイマ対応）」も試します。これはセットアップ画面の選択肢です。CPUの速度設定は変えません。

各選択肢でHDIとNHDのフレームごとのCPU・音声の記録と最後のRAMを比較します。想定外の画面では入力せず、使用許諾画面で終了します。インストールやプロダクトキーの入力は行いません。[実際にディスクを準備する手順](disks.md#pc-9800版windows-2000の準備)も参照してください。

2行目は、0099より後の高速化だけを除いた比較版も作り、3通りの機種選択、2形式、2ビルドの計12回起動します。同じ機種選択の4回で記録が一致しなければ失敗です。

NP2kai `5939e0c` に0106までを適用し、2.4576 MHzの16倍、44.1 kHzで次の結果を確認しました。RAMのCRC32は先頭64 MiBのうち、機器に割り当てられたA0000h〜FFFFFhを除く領域が対象です。

| セットアップの選択 | 使用許諾画面までのフレーム数 | RAMのCRC32 |
| --- | ---: | --- |
| 自動 | 13,235 | `04e99fc2` |
| 10MHz | 13,996 | `4e783038` |
| 10MHz（2nd タイマ対応） | 14,063 | `076f550c` |

## 実際のダウンロードを試す場合

次の2つだけは外部に接続して一時フォルダに音源を取得します。通常の確認には不要です。

```sh
NP2A_TEST_FLUIDR3=1 Scripts/test-mac
NP2A_TEST_FLUIDR3_BACKUP=1 swift test --filter liveSoundFontFallback
```

前者は署名済みアプリで取得・切り替え・削除を確認します。後者はsoba.devのタイムアウトを再現し、[予備の配布元](midi.md#標準音源のダウンロード)からの取得を検証します。
