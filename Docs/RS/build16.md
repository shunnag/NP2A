# NP2A ビルド16を基点にしたRSの検証

[使い方](../../README.md) · [Windows 2000を2 CPUで使う](windows2000-desktop.md) · [試験](tests.md) · [移植](port.md) · [前回の結果](build15.md)

基点は[公開版 0.86.104.260905.16](https://github.com/shunnag/NP2A/releases/tag/v0.86.104.260905.16)（`a8e6414`）です。[統合コミット](https://github.com/shunnag/NP2A/commit/c3a660f540cf5b8dd879bdd0ae03c1757c70b4d3)の第1親がこのタグのコミット、第2親が[移行前のNP2A-RS](https://github.com/shunnag/NP2A/tree/dd450a655244584750fa03c1caafbac46006df48)です。

2026年12月23日（日本時間）、Apple M4 Max、macOS 27.4、Xcode 27.3で確認しました。以前のRSから更新する場合、`NP2A-RS` ブランチで `git pull --ff-only origin NP2A-RS` を実行し、[サブモジュールを更新してビルド](../../README.md#macで試す)します。

[Windows 2000の2 CPU](#windows-2000で2-cpuを確認する) · [互換性](#互換性の検証) · [速度比較](#公開版16とrsの速度比較) · [手元での試験](#手元で確認する)

ここに記載したコマンドでビルド16の比較を再現する場合は、RSの `310b236` を別の作業ツリーで使ってください。現在の手順は[ビルド17の検証](build17.md)にあります。

## 公開版と共有するもの

- NP2kai `5939e0c`、ymfm-fix `7c4ea3a`、[NeiroKit 0.34.0](https://github.com/shunnag/NeiroKit/releases/tag/0.34.0) を両ブランチで固定しています。NP2kaiへのパッチは、公開版の86本をそのまま使い、RS固有の32本を追加した118本です。
- [x87の丸めと変換](../ja/x87.md)、PCI・Cirrusの保存と復元、画面とカーソルの表示、IDEの初期化、シームレスマウス、入力までの早送りと音声の再開は両方で使えます。ビルド15用の部分パッチを重ねる必要はありません。
- PC-9821のRS、複数CPU、APIC、Windows 2000の起動オプション、NPDISPなどは実験ブランチで扱います。PC-9801は従来の80286とV30です。RSのアプリ名・設定・ステートは標準版と分け、Sparkleとリリース処理は無効にしています。

**2 CPU用にセットアップしたWindows 2000はRSで起動してください。** 設定を分けても、同じ仮想HDDを指定すれば両方のアプリが同じファイルに書き込みます。Windowsをシャットダウンし、複製を使って試してください。1 CPUに戻す場合も[APICを有効にする](windows2000.md#2-cpuでインストールした後に1-cpuで起動する)必要があります。

## Windows 2000で2 CPUを確認する

PC-9800版 Windows 2000 Professional 日本語版 SP4＋KB891861 v2が入った仮想HDDを、シャットダウン後に複製しました。MPSマルチプロセッサ用HAL、2.4576 MHz × 32、拡張メモリ64 MB、PCIなし、Cirrus・Xe10、PC-9801-86で、RSの「自動」を使いました。

- Windowsはビルド2195 SP4、2 CPUと報告しました。CPU 0と1の両方に計算を割り当て、実行したCPUのAPIC IDも確認しました。使用可能、割り当て済み、実行済みの各ビットマスクはいずれも `3` でした。スレッドを切り替えた後もx87とSSEの値を保持できました。
- 両CPUでx87とPCMフィルターの計算を各3回確認しました。整数、メモリ、分岐の検査も成功しました。待機中の3,000フレームで `HLT` は両CPUとも0回でした。[停止命令を使わない場合の待機処理](windows2000-performance.md#windowsが停止命令を使わない場合)を使う構成です。
- ゲストの報告は800×600・16ビット、PCM出力1個、MIDI出力2個でした。GDIでの描画256回を1組として3組、2 MiBの書き込みと読み戻しを3回確認しました。別の描画検査では9段階、305,019画素すべてが一致しました。

[配置したMacアプリでの再生試験](windows2000-performance.md#macアプリの負荷)でも両CPUの起動と800×600の出力を確認しました。別々のコピーで各18,200フレーム進め、15,500フレーム目に読み取り専用FDから `RSINFO.EXE` を実行しました。

| 条件 | 通常速度の区間 | 通常区間の平均fps | MacのCPU時間（全区間） | 音声不足（回）／廃棄（フレーム） |
| --- | ---: | ---: | ---: | ---: |
| 標準、50 ms | 18,200フレーム | 60.208 | 65.930秒 | 0／0 |
| 早送り後、80 ms | 3,800フレーム | 60.386 | 62.908秒 | 0／0 |

標準設定の最後の58.1秒の負荷は、Macの1コア換算で8.91%でした。早送り時は最初の14,400フレームを56.749秒で処理し、その間は無音でした。この区間で再生を省いた音声は不足・廃棄の集計から外しています。どちらもミュート前の試験音のピークは0.03891でした。スピーカー出力の聴感は検査していません。早送りの有無とバッファ長が異なるので、この2回からバッファ長だけの効果は比較できません。

## 互換性の検証

| 対象 | 結果 |
| --- | --- |
| [公開版の検証プログラム](tests.md#公開版と直接比較する) | **342件で一致**。RSの有効・無効それぞれでPC-9821が87件、80286とV30が各42件。FreeDOS(98)のFD・IDE・SCSI起動とELKSのFD起動を含む |
| ステート | PC-9821の10項目、80286・V30の各1項目で、双方が保存した状態を両方のビルドで読み、再開後48フレームが一致 |
| CPUとメモリ | 39群×12,800件をRS有効・無効のそれぞれで照合。14種類の命令列ではインタープリタと自動を各25,000回、計70万回照合して一致 |
| [実CPUの記録](tests.md#実cpuの命令記録) | 80386・80286・V30・V20の697,240件で従来コアとRSの実行結果が一致。実機記録との既知の差は順に522・17・0・2件。[命令別の内訳](../core-vectors.tsv)も公開版16の検査と同じ |
| [複数CPU](smp.md) | 2・4・8 CPUの93条件で、5種類のスケジューラ間でフレーム記録とRAMが一致。ホストでのJIT呼び出しは最大8個が並行 |
| クロック | 基準クロック2種類×倍率25種類×音声レート6種類、計300条件でリセット後のタイマーと音声の同期を確認 |
| [共通のx87](../ja/x87.md) | 公開版16でMPFRを使って独立に計算した参照値と、演算結果・フラグが511,079,860件で一致。RSの統合後にもSoftFloatとの境界・変換・算術試験を実施 |
| MIDI | PC-9821とPC-9801で各5設定。ビルド15（NeiroKit 0.29.0）と16の標準版・RSで保存したMIDI部分のデータが一致。15で保存した10件の復元後の音程とピーク値も一致 |
| FM・SSG | 96 kHzで3種類のCPU、2音源、8種類の演奏を検査。ymfm-fixとfmgenのそれぞれでRS有効・無効を比較し、計48件でPCMと復元後の実行結果が一致 |
| AddressSanitizer | PC-9821の倍率16、96 kHz、VRAMウェイトありで38,000件と12種類の起動試験が通過。Xe10・NPDISP・SCSIなどの機器を検査。x87、SIMD、ページ境界のREP、LOCK、割り込みフラグを各10万回、2方式で照合 |
| Swift | Release構成で32スイート、298件が通過 |

実機との差541件は残っています。V20はV30と共通する命令を検査するための入力です。市販ソフトや異なるハードウェア構成同士でのステート互換性は、この試験の範囲外です。

### Macアプリ

- [CPU Lab](README.md#cpu-lab)で1・2・4・8 CPUそれぞれのx87を精度3種類×丸め方向4種類で試し、すべて合格しました。2 CPUでは自動、インタープリタ、HypervisorのTSOあり・なし、CPUブーストの5方式を実際に使い、結果のPNGファイルが一致しました。
- Linux/98とxv6は8 CPUで起動しました。8 CPUでの両OSとCPU Labの整数・x87の画面はビルド15の記録とも一致しました。表示と割り込みの試験では、表示ページを固定して書き込み先を切り替え、45フレームごとに取得した20枚を照合しました。
- [Windows 2000用のコマンドライン](windows2000-desktop.md#コマンドラインから起動する)で、日本語を含む絶対パス、HDI・NHD、書き込み権限、同時使用のロックを試し、検査後にイメージが変わっていないことを確認しました。[起動コマンド作成ページ](windows2000-launch.html)では、形式・機器・動作の組み合わせ1,152通りで出力するコマンド文字列を照合しました。

## 本流への移植

[切り出し手順](port.md)で選べる8モジュールを単体で8通り、複数を組み合わせて247通り、計255通りで再適用しました。複数を組み合わせたときのファイル差分13,897件が単体の差分と一致しました。公開版16を基点に `core` と `settings` を切り出し、RSを有効・無効にした4構成で各291件のテストが通りました。`settings` は両構成でMacアプリのビルド、コアの分離、ライセンスも確認しました。

`full` では実行権限と画像を含むGitツリー全体を照合します。NP2kaiに提案するための `Scripts/export-core-patch` の出力は公開版16と同一です。

## 公開版16とRSの速度比較

PC-9821の1 CPU、2.4576 MHz × 8、44,100 Hz、ymfm-fixで、公開版のソースとRSの自動モードを比較しました。両方にIDE初期化の修正0117が入ったため、BIOSを差し替える必要はありません。ほかのビルドや試験を止め、実時間に合わせる待ちを入れず、同じフレーム数を各8回実行しました。先に測る側は1回ごとに入れ替えました。

**56項目のうち、RSで所要時間が短くなったのは44項目、長くなったのは12項目です。** 項目ごとの速度比の中央値は1.27倍でした。x87の13項目はすべて8回ともRSの方が短く、速度比の中央値は2.44倍（1.28〜4.25倍）でした。時間の増加率が最も大きかったのは画面のプレーンを扱う `planes` で、1,200フレームあたり約3.55 ms（13%）増えました。

| 試験 | フレーム数 | 公開版16（ms） | RS（ms） | 速度比 | RSの方が短い回数 |
| --- | ---: | ---: | ---: | ---: | ---: |
| 混合処理 `mixed` | 1,200 | 469.89 | 80.70 | 5.822倍 | 8/8 |
| x87の乗算と加算（仮数53ビット） `x87-madd53` | 1,200 | 392.37 | 160.80 | 2.440倍 | 8/8 |
| x87の逆数の和 `x87-div` | 1,200 | 235.58 | 161.67 | 1.457倍 | 8/8 |
| x87の3D投影 `x87-3d` | 1,200 | 476.04 | 189.04 | 2.518倍 | 8/8 |
| x87の内積 `x87-dot` | 1,200 | 533.70 | 125.61 | 4.249倍 | 8/8 |
| 割り込み待ち `idle` | 120,000 | 179.99 | 166.90 | 1.078倍 | 8/8 |
| ページング中の垂直同期待ち `pg-retrace` | 1,200 | 1.82 | 1.83 | 0.995倍 | 4/8 |
| プレーン描画 `planes` | 1,200 | 27.30 | 30.85 | 0.885倍 | 0/8 |
| 画面の重ね合わせ `overlay` | 3,600 | 83.07 | 85.88 | 0.967倍 | 0/8 |
| 音楽の再生 `score` | 1,200 | 12.45 | 12.62 | 0.987倍 | 1/8 |
| FreeDOS(98)の起動 `freedos` | 2,200 | 880.95 | 702.56 | 1.254倍 | 8/8 |
| ELKSの起動 `elks` | 2,200 | 49.04 | 48.68 | 1.007倍 | 6/8 |

所要時間は8回の中央値です。速度比は公開版の中央値をRSの中央値で割った値で、1倍未満ではRSの所要時間が増えています。単一の命令を繰り返す項目も含むため、この値をWindowsでの体感速度や複数CPUの効果には換算できません。[全56項目の試行別ログ](measurements/release16.txt)の末尾にある174件はPC-9821の動作確認（87件×2構成）です。IDEとSCSIの起動を含め、動作だけを照合した項目は速度集計から外しました。

項目別のばらつきをオフラインで確認するには、次の手順で比較表を作ります。出力先には新しいファイル名を使ってください。

```sh
mkdir -p out
(cd Docs/RS/measurements && shasum -a 256 -c EXTRA-SHA256SUMS)
Scripts/report-rs --release Docs/RS/measurements/release16.txt --output out/RS-16.html
open out/RS-16.html
```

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
Scripts/test-rs-app-display --cpus 2
```

### 同じ入力で再試験する

[OSのメディア](compare.md#追加の入力と方式)を `out/media` に用意した場合は、次の2通りで確認できます。先に実行するのが全CPUの照合、続くコマンドが公開版とRSの1 CPUの計時です。OSの指定を省くと、自作のディスクだけで318件の照合と54項目の計時ができます。

```sh
media=out/media
Scripts/test-rs-release --all-cores --stress 12800 \
  --freedos "$media/fd98_2hd.img" --freedos-hdi "$media/fd98_hd_250m.hdi" --elks "$media/fd1232-pc98.img"
Scripts/test-rs-release --repeat 8 --show-samples --stress 16000 \
  --freedos "$media/fd98_2hd.img" --freedos-hdi "$media/fd98_hd_250m.hdi" --elks "$media/fd1232-pc98.img" \
  > out/rs-local-16.txt
Scripts/report-rs --release out/rs-local-16.txt --output out/rs-local-16.html
```

命令の実機記録を使う場合、`--rs` のみでは80386が対象です。全4種類を選ぶ場合は明示します。[実CPUの4種類のデータを準備](../ja/performance.md#実cpuの記録との照合)してから実行してください。

```sh
Scripts/test-core-vectors --rs --cpu 80286 --cpu 80386 --cpu v30 --cpu v20 --data out/cpu-vectors
Scripts/test-rs-nd2-core --asan --scalar-idle
Scripts/test-rs-hot --asan --samples 100000 --suite x87 --suite simd --suite rep-pages --suite locked --suite irqflags
Scripts/benchmark-sound --rs --rate 96000 --core pc9821 --core pc9801 --core v30
```

### Windowsを使う場合

[Windowsの構成](windows2000-desktop.md)を確認し、シャットダウンした検証用HDIのパスを `SYSTEM_HDI` に指定します。エクスプローラまで自動で進む環境を使います。試験ごとにHDIを複製し、検査用のフロッピーからプログラムを実行します。Windowsやドライバは同梱していません。

```sh
Scripts/benchmark-rs-win2000 --hdi "$SYSTEM_HDI" --cpus 2 --expect-sp 4 \
  --display xe10 --audio 86 --desktop --pixels --pcm --loops --memory 64 --multiplier 32 \
  --boot-frames 21200 --idle-frames 3000 --repeat 3
Scripts/test-rs-app-win2000 --disk "$SYSTEM_HDI" --display xe10 --audio 86 --expect-size 800x600 \
  --frames 18200 --rsinfo-fd 15500 --trace-pacing --fast-until 14400 --audio-buffer-ms 80
```

通常速度の試験は最後の行から `--fast-until 14400 --audio-buffer-ms 80` を外します。[試験方法と過去の結果](windows2000-performance.md#macアプリの負荷)も参照してください。
