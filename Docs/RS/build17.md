# NP2A ビルド17を基点にしたRSの検証

[使い方](../../README.md) · [試験](tests.md) · [部分移植](port.md) · [前回の検証](build16.md)

基点は[公開版 0.86.104.260905.17](https://github.com/shunnag/NP2A/releases/tag/v0.86.104.260905.17)（`befdca2`）です。統合コミット `dda3fc8` の第1親は公開版、第2親は統合前のRS `3780c88` です。統合前のRSから `Sources/NP2Core` の内容は変わっていません。作業ツリーを更新したら `git submodule update --init` を実行してから[ビルド](../../README.md#macで試す)してください。

**PCIを使う場合**　更新前にゲストOSの作業を保存し、設定の「マシンを終了時の状態から再開」をオフにしてゲストOSをシャットダウンします。古い保存状態に以前のPCI設定が残る場合があるため、更新後の初回はディスクから起動します。

## 今回の共通化

NP2kai `5939e0c`、ymfm-fix `7c4ea3a`、NeiroKit 0.48.0 を共有します。NP2kaiへのパッチは公開版の93本とRS固有の38本です。PCI機器の列挙と設定、早送りを止めた直後の画面、Cirrusのカーソル描画、SSE・SSE2・MMX、PIT変更後のRDTSCは公開版に入りました。マウス入力の再生と指定フレームの撮影も両方で使えます。

RSはPC-9821の実験用CPU・GPUと複数CPUの検証を続けます。設定とステートは標準版と分離し、公式版の配布処理と自動更新は無効です。2 CPUで導入したWindows 2000は1 CPUで使うときも[APICを有効](windows2000.md#2-cpuでインストールした後に1-cpuで起動する)にしてください。テストにはシャットダウンしたディスクの複製を使います。

## 互換性の検証

2026年12月26〜27日（日本時間）、Apple M4 Max、macOS 27.4、Xcode 27.3で実行しました。計測したコアとアプリのソースは統合時の `dda3fc8` と同じです。Macアプリは標準のymfm-fix版とローカルのfmgen版を分けて確認しています。

| 試験 | 結果 |
| --- | --- |
| 公開版の検査プログラム | RSの有効・無効と3種類のCPUで342件が一致。両方向のステート復元、FreeDOS(98)とELKSの起動、IDEとSCSIを含む |
| 変化させた入力での比較 | PC-9821は19群、80286は11群、V30は9群。各群12,800件を2構成で、計998,400件が一致 |
| [実CPUの記録](tests.md) | 697,240件で比較対象のビルドと一致。記録との差は80286で17件、80386で522件、V30で0件、V20で2件。公開版の集計と一致 |
| Swift Release | RSの有効・無効とも34スイート318件が合格。MIDIの保存状態10件を各構成で復元 |
| Macアプリ | CPU Labの2 CPU・8 CPUで合格。表示の20地点で検査器と同じ結果。HDI・NHDの起動引数、二重使用の防止、マウス入力と指定フレームの撮影も確認 |
| x87 | 自動で1・2・4・8 CPUが合格。2 CPUでは自動・インタープリタ・HVF・TSO・CPUブーストの5方式で1,050フレーム後のPNGがバイト単位で一致 |
| [複数CPUのOS](smp.md) | Linux/98とxv6が8 CPUで起動。Linux/98では追加の7 CPUが起動し、全8 CPUでユーザーコードの実行を確認 |
| 命令変換 | [ユーザー用メモリ転送](tests.md#変換と並列実行)の524,288件が通常実行とAddressSanitizer・UndefinedBehaviorSanitizerで合格。8バイトの部分転送とMOVSS・MOVSDも含む |

[部分移植](port.md)は独立した8モジュールと、それらを複数選ぶ247通りすべてを検証しました。`core` は308件、`settings` は310件のSwift試験をそれぞれRS無効と有効の両方で通過し、Macアプリもビルドできました。`full` はファイルの内容と実行権限を含むGitツリーを比較します。

## Windows 2000で2 CPUを確認する

Windows 2000 Professional SP4、2 CPU、256 MiB、RS-GPU、86音源で、アプリから一時複製を起動しました。[Direct3D 8の試験](rs-gpu.md)では頂点・ピクセルシェーダーと頂点・インデックスバッファを使用し、18回の表示でゲスト側442,368点、最後のMac上の24,576画素が一致しました。6,912三角形をMetalで処理し、描画の拒否とCPUでの再実行はともに0件です。

[3DMark2001 SEの通し試験](rs-gpu.md#ビルド17を基点に再構築したrs)では17項目が完了し、総合3,906点でした。全区間で60 fpsを維持できたのは7項目で、全体では72,113区間のうち4,870区間が1/60秒を超えました。

### 音声バッファの確認

各回とも18,200フレームのうち最初の12,900フレームを無音で早送りし、残り5,300フレームを通常速度で実行しました。Macへの出力はミュートしています。音声不足は、再生開始後にオーディオのコールバックが要求した量を取り出せなかった回数です。

| RSの版 | 実行内容 | バッファ | 通常速度のfps | 音声不足 | 廃棄フレーム |
| --- | --- | ---: | ---: | ---: | ---: |
| 統合前 `3780c88` | Direct3D 8 | 50 ms | 60.142 | 66 | 0 |
| ビルド17 | Direct3D 8 | 50 ms | 60.160 | 61 | 0 |
| ビルド17 | Direct3D 8 | 80 ms | 60.364 | 4 | 0 |
| ビルド17 | デスクトップのみ | 50 ms | 60.347 | 0 | 0 |

表は別のビルドを止めた状態の各1回です。並行してビルドした最初の50 msの試行では80回の不足がありました。Direct3D 8の4回とも最終PNGはバイト単位で一致し、不足があった集計区間の音声ピークは0でした。実際に音が鳴る場面での聞こえ方や最適なバッファ長はこの試験からは判断できません。既定値は50 msです。

### 統合前後の保存状態

[固定区間の再生](experiments/user-links.md)ではWindowsの同じ12区間を旧RSと統合後のRSで1回ずつ実行し、画面・PCMの検査値、表示ごとの描画記録、ゲストの時刻、保存状態と仮想HDD全体のSHA-256が一致しました。比較対象から除いたバイトはありません。保存状態にはディスクの絶対パスが残るため、再生時には[実際の接続先を検査](windows2000-performance.md#同じ起動区間を比較する)します。

同じ保存地点を使って[ビルド17の9案](experiments/user-links.md#ビルド17でユーザー用メモリの読み書きと命令列の照合を比較)を検査し、8区間で各4回ずつ速度を測りました。

## 公開版17とRSの速度比較

PC-9821の1 CPUで各項目を8回ずつ測りました。公開版17よりRSで所要時間が短かったのは44項目、長かったのは12項目です。公開版の所要時間をRSの所要時間で割った速度比の中央値は、全56項目で1.24倍、x87の13項目で2.40倍でした。x87は全項目で8回ともRSの所要時間が短くなりました。時間の増加率が最大の `planes` では、1,200フレームで2.70 ms（10.1%）増えました。

CPUは2.4576 MHzの8倍、音源はymfm-fix、44,100 Hzです。他のビルドと試験を止め、同じフレーム数を実時間に合わせる待ちを入れずに実行しました。先に測る構成を毎回入れ替え、各構成の中央値を比較しています。1倍未満の項目ではRSの方が時間がかかります。Windowsのゲームのfpsや複数CPUの効果とは別の測定です。

| 項目 | フレーム数 | 公開版17（ms） | RS（ms） | 速度比 | RSが短い回数 |
| --- | ---: | ---: | ---: | ---: | ---: |
| 混合処理 `mixed` | 1,200 | 457.90 | 78.59 | 5.827倍 | 8/8 |
| x87の乗算と加算（仮数53ビット） `x87-madd53` | 1,200 | 383.43 | 160.53 | 2.388倍 | 8/8 |
| x87の逆数の和 `x87-div` | 1,200 | 233.35 | 159.35 | 1.464倍 | 8/8 |
| x87の3D投影 `x87-3d` | 1,200 | 463.26 | 186.11 | 2.489倍 | 8/8 |
| x87の内積 `x87-dot` | 1,200 | 514.60 | 124.43 | 4.136倍 | 8/8 |
| 割り込み待ち `idle` | 120,000 | 179.64 | 166.92 | 1.076倍 | 8/8 |
| ページング中の垂直同期待ち `pg-retrace` | 1,200 | 1.78 | 1.80 | 0.986倍 | 3/8 |
| プレーン描画 `planes` | 1,200 | 26.84 | 29.54 | 0.909倍 | 0/8 |
| 画面の重ね合わせ `overlay` | 3,600 | 81.57 | 84.65 | 0.964倍 | 0/8 |
| 音楽の再生 `score` | 1,200 | 12.16 | 12.43 | 0.978倍 | 0/8 |
| FreeDOS(98)起動 `freedos` | 2,200 | 844.97 | 732.62 | 1.153倍 | 8/8 |
| ELKS起動 `elks` | 2,200 | 46.49 | 49.73 | 0.935倍 | 0/8 |
| 保護モードのデータ転送 `pm-data` | 1,200 | 515.95 | 20.13 | 25.631倍 | 8/8 |

[全56項目の試行別ログ](measurements/release17.txt)の末尾の174件は、PC-9821でRS有効・無効の各87件を検証した件数です。IDEとSCSIの起動など、動作だけを照合した項目は速度集計に含めていません。

## 手元で確認する

```sh
git merge-base --is-ancestor v0.86.104.260905.17 HEAD
git diff --exit-code v0.86.104.260905.17 HEAD -- .gitmodules Vendor
Scripts/patch-upstream --check
NP2A_RS=0 swift test -c release
NP2A_RS=1 swift test -c release
Scripts/test-rs-suite --full
Scripts/test-rs-translate --sanitize
Scripts/test-rs-release --all-cores --stress 12800
Scripts/test-rs-export --combinations --build all
NP2A_RS_TEST_CPUS=2 Scripts/build-mac --test
Scripts/test-rs-app-cli
Scripts/test-rs-app --cpus 2 --x87
Scripts/test-rs-app --cpus 2
Scripts/test-rs-app-display --cpus 2
Scripts/test-rs-app --cpus 8 --x87
NP2A_RS_TEST_CPUS=4 Scripts/build-mac --fmgen --test
```

### 公開版との比較を再現する

[FreeDOS(98)とELKSのイメージ](tests.md#機種別のosとディスク)を置いたディレクトリを `media` に設定します。最初の実行は全CPUの正しさを、次の実行はPC-9821で所要時間も確認します。後者には数分かかるため、ほかのビルドは止めてください。

```sh
mkdir -p out
Scripts/test-rs-release --all-cores --stress 12800 \
  --freedos "$media/fd98_2hd.img" --freedos-hdi "$media/fd98_hd_250m.hdi" --elks "$media/fd1232-pc98.img"
Scripts/test-rs-release --repeat 8 --show-samples --stress 16000 \
  --freedos "$media/fd98_2hd.img" --freedos-hdi "$media/fd98_hd_250m.hdi" --elks "$media/fd1232-pc98.img" \
  > out/rs-local-17.txt
Scripts/report-rs --release out/rs-local-17.txt --output out/rs-local-17.html
```

手元で計測せずに公開版との比較を開く場合は、[記録のチェックサムを確認し、比較表を作成](compare.md)します。

```sh
(cd Docs/RS/measurements && shasum -a 256 -c EXTRA-SHA256SUMS)
Scripts/report-rs --release Docs/RS/measurements/release17.txt --output out/RS-17.html
```

### Windowsを使う場合

[RS-GPUを導入した環境とLLVM-MinGW](rs-gpu.md)を使います。シャットダウン済みの試験用HDIを `disk`、LLVM-MinGWを展開したディレクトリを `llvm` に設定します。

```sh
work="$(mktemp -d)"
Scripts/test-rs-app-win2000 --disk "$disk" --display rs-gpu --pci \
  --memory-mb 256 --cpu-multiplier 96 --issue --slice 4 \
  --frames 18200 --fast-until 12900 --rsdx8-fd 13600 --rsdx8-psvb \
  --rsdx8-renderer metal --llvm-mingw "$llvm" --audio-buffer-ms 50 \
  --gpu-log "$work/probe.log" --final-png "$work/probe.png"
```

80 msで再試験するときは新しい出力先を用意し、`--audio-buffer-ms 80` とします。デスクトップのみの試験では `--fast-until 12900` の後を `--trace-pacing --expect-size 1024x768` に置き換えます。ゲストOSを用意せずにディスクの復元先を試験するには `Scripts/benchmark-rs-checkpoint --self-test` を実行します。
