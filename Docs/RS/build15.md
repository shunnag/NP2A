# NP2A ビルド15を基点にしたRSの検証

[使い方](../../README.md) · [再現手順](tests.md) · [本流への移植](port.md) · [過去の速度測定](results.md)

2026年12月22日（日本時間）、Apple M4 Max、macOS 27.4、Xcode 27.3で確認しました。[統合コミット](https://github.com/shunnag/NP2A/commit/6e667df8f10b171c02b339e97717551f68bf4c06)の第1親が[公開版15](https://github.com/shunnag/NP2A/releases/tag/v0.86.104.260905.15)、第2親が[従来のRS](https://github.com/shunnag/NP2A/tree/bead74580d422f4d469c1bd963d5b2a4aeac1fe5)です。旧RSの履歴も残しています。旧版から更新するときは、`NP2A-RS` ブランチ上で `git pull --ff-only origin NP2A-RS` を実行し、[サブモジュールを更新してビルド](../../README.md#macで試す)します。

[速度比較](#公開版15とrsの速度比較) · [互換性](#互換性の検証) · [CPU数とOS](#cpu数とos) · [再現手順](#手元で確認する)

このページの本数と測定結果は、ビルド15への統合を記録した `24c95e1` の時点のものです。その後、[Windows 2000を2 CPUで使うための改善](windows2000-desktop.md)で [0108〜0120](../../Patches/NP2kai/README.md) を追加しました。追加後は `Scripts/patch-upstream --check` で118本・79ファイルを照合しています。[同じ基点からの比較](windows2000-performance.md#macアプリの負荷)と[本流に移す範囲](port.md)も参照してください。

## 公開版と共有するもの

- NP2kai `5939e0c`、NeiroKit 0.29.0、ymfm-fix `7c4ea3a` は公開版と同じです。NP2kaiに順番に適用する80本も変更せず、RSに必要な25本を追加しました。`Scripts/patch-upstream --check` で105本の適用結果とリポジトリの74ファイルを照合しました。
- 空の起動セクタを選べるディスク作成画面と、リセット時の時刻カウンターの修正を引き継ぎました。追加CPU、JITキャッシュ、ワーカースレッドのリセット処理は[0107](../../Patches/NP2kai/0107-rs-shutdown-reset.patch)で追加します。
- [x87の基本演算と平方根](../ja/x87.md)は本流と同じ精度指定を使います。命令ごとに制御語を読み、演算後は拡張精度に戻します。RSでは専用のデコーダとArm64 JITも使えます。[古いCPUとの比較](x87.md)でのみ当時のFPU制御処理を一時的に組み合わせます。
- アプリ名、設定、ステートの保存場所はRS専用です。Sparkleを組み込まず、配布スクリプトもRSからは実行できません。既存のディスクを試す場合はコピーを使います。

## 公開版15とRSの速度比較

PC-9821の1 CPU、2.4576 MHz×8、44,100 Hz、標準音源のymfm-fixで、公開版のソースとRSの自動モードを比べました。ほかのビルドや試験を並行させず、公開版の計測プログラムで同じフレーム数を進めました。実時間に合わせる待ちを入れず、各組の実行順を交互に変えて8回ずつ測定しました。

**56項目中39項目でRSの所要時間が短く、17項目で長くなりました。** 各項目の速度比の中央値は1.17倍です。x87の13項目では8回ともRSの方が短く、速度比の中央値は2.26倍、範囲は1.23〜4.12倍でした。特定の命令を繰り返す試験を含むので、実際のアプリの速度は処理の内訳によって変わります。

| 試験 | フレーム数 | 公開版15（ms） | RS（ms） | 速度比 | RSの方が短い回数 |
| --- | ---: | ---: | ---: | ---: | ---: |
| 混合処理 `mixed` | 1,200 | 507.04 | 83.32 | 6.086倍 | 8/8 |
| x87の乗算と加算、仮数53ビット `x87-madd53` | 1,200 | 424.25 | 202.31 | 2.097倍 | 8/8 |
| x87の逆数の和 `x87-div` | 1,200 | 339.23 | 201.57 | 1.683倍 | 8/8 |
| x87の3D投影 `x87-3d` | 1,200 | 497.70 | 202.85 | 2.454倍 | 8/8 |
| x87の内積 `x87-dot` | 1,200 | 597.46 | 144.95 | 4.122倍 | 8/8 |
| 割り込み待ち `idle` | 120,000 | 188.48 | 201.43 | 0.936倍 | 0/8 |
| ページング中の垂直同期待ち `pg-retrace` | 1,200 | 1.89 | 2.13 | 0.885倍 | 0/8 |
| 画面の重ね合わせ `overlay` | 3,600 | 88.43 | 92.51 | 0.956倍 | 2/8 |
| 音楽再生 `score` | 1,200 | 12.86 | 13.18 | 0.976倍 | 1/8 |
| FreeDOS(98)の起動 `freedos` | 2,200 | 884.97 | 788.29 | 1.123倍 | 8/8 |
| ELKSの起動 `elks` | 2,200 | 49.40 | 51.98 | 0.950倍 | 0/8 |

所要時間は8回の中央値です。速度比は公開版の中央値をRSの中央値で割っており、1倍未満ではRSの方が遅くなります。わずかな差を読むときは[全56項目の各試行](measurements/release15.txt)も確認してください。IDEとSCSIからの起動は動作の照合に含め、速度の集計からは外しました。ログの末尾にある174件はPC-9821の動作確認（87件×2構成）です。下の342件にはPC-9801の2種類のCPUも含みます。

次のコマンドで、この比較だけを表示するHTMLを作れます。各行を開くと8組の値が表示されます。「並び順」で時間が増えた項目に絞り込めます。

```sh
mkdir -p out
(cd Docs/RS/measurements && shasum -a 256 -c EXTRA-SHA256SUMS)
Scripts/report-rs --release Docs/RS/measurements/release15.txt --output out/RS-15.html
open out/RS-15.html
```

再計測する場合は[OSのメディア](compare.md#追加の入力と方式)を用意し、リポジトリ直下で次のように実行します。OSのオプションをすべて省略すれば、生成した試験ディスクの54項目を計時できます。

```sh
mkdir -p out
media=out/media
Scripts/test-rs-release --repeat 8 --show-samples --stress 16000 \
  --freedos "$media/fd98_2hd.img" --freedos-hdi "$media/fd98_hd_250m.hdi" \
  --elks "$media/fd1232-pc98.img" > out/rs-release-local.txt
```

## 互換性の検証

`NP2A_RS=0` はこのブランチでRSを無効にした比較用ビルド、`NP2A_RS=1` はRSを組み込んだビルドです。PC-9801はどちらも80286またはV30で実行します。

| 確認した範囲 | 結果 |
| --- | --- |
| [公開版との比較](tests.md#公開版と直接比較する) | 自作の起動ディスク318件とFreeDOS(98)・ELKSの起動24件、計342件で一致。内訳はRSの有無それぞれでPC-9821が87件、80286とV30が各42件 |
| ステート | PC-9821の10項目、80286とV30の各1項目で、公開版と比較用ビルドの双方で保存して相互に読み込み、再開後48フレームが一致 |
| CPUとメモリ | 3種類のCPUで計39組の負荷試験を各12,800件実施。RSの有効・無効ともに公開版と一致。別に、14種類の命令列で従来コアとインタープリタ・JITの状態を各25,000回照合し、計70万回すべて一致 |
| [複数CPU](smp.md) | 2・4・8 CPUの計93条件で、5種類のスケジューラを試し、フレーム記録とRAMが一致。ホストで最大8個のJIT処理が重なったことも確認 |
| クロック | 基準クロック2種類、倍率25種類、音声レート6種類の計300条件でリセット後のタイマーと音声の同期を確認 |
| Swiftのテスト | 30スイート、275件が通過 |
| [CPUの実機記録](tests.md#実cpuの命令記録) | 80386・80286・V30・V20の計697,240件で両ビルドの結果が一致。実機記録との既知の差は順に522・17・0・2件で、ビルド14から件数・内訳とも変化なし |
| [MIDIの復元](../ja/maintenance.md#neirokit) | PC-9821とPC-9801で、既定・GM・SC-88・XG・XGliteの5設定を確認。公開版15のソースからテスト用SoundFontで保存した音色・保持音・音程・ピーク値がRSで一致 |
| [FM音源の比較](../../Scripts/benchmark-sound) | 96 kHz、3種類のCPU、2音源、8種類の演奏で計48件が一致。fmgenは比較用にローカルで組み込み |
| AddressSanitizer | PC-9821の倍率16、96 kHz、VRAMウェイトありで、19組×2,000件の負荷試験とx87・例外・メモリを含む12種類の起動ディスクが通過 |

実機と一致しない541件は今回の統合前から残る差です。V20は命令の試験データとして使っており、アプリのCPU一覧にはありません。ステートの比較は同じ機種・CPU設定で行います。

## x87とSIMD

- [共通のx87演算](../ja/x87.md)をMPFR 4.2.2と照合しました。精度と丸めの各組み合わせに1,000万組の入力を使い、独立して照合できる510,836,212件で結果と例外フラグが一致しました。
- x87とSIMDの命令列を実行し、各100万回のCPU・RAMの記録を従来コアと照合しました。インタープリタと自動モードの両方で一致しました。AddressSanitizerを有効にして各10万回でも確認しました。
- [過去のRSとの比較](x87.md#再現方法と互換性の範囲)では、`Intel Core i Gen 1` と `RS (IA-32)` の各12項目、RSの精度・丸め別の積和12項目で結果が一致しました。旧RSのFPU制御を現行版のものと混ぜると、24ビット精度の比較条件が変わるため、旧RS側の一時ビルドでは当時の `fpu.c` と `fpemul_softfloat3.cpp` も取り出します。

## CPU数とOS

| 環境 | 動作を確認した範囲 |
| --- | --- |
| [CPU Lab](README.md#cpu-labでx87を試す) | Macアプリで1・2・[4 CPU](../images/rs-lab-x87-4.png)・[8 CPU](../images/rs-lab-x87-8.png)。各CPUで精度3種と丸め4種を組み合わせた12項目が合格。8 CPUでは自動、インタープリタ、TSO使用時の3つの結果画面が同一 |
| [Linux/98とxv6](tests.md#mac版とライブラリ) | Macアプリでどちらも8 CPUが起動。Linux/98では8 CPUすべてでユーザープログラムを実行し、xv6では16個の子プロセスとパイプ・ファイルの検査に合格 |
| [Windows 2000 Professional](windows2000.md) | PC-9800版のSP4＋KB891861 v2を、検証用HDIの複製からAPIC付きの1 CPUと2 CPUで起動。Win32のx87演算とスレッド切り替え時のx87・SSEの保存を確認。旧RS `161632b` と処理結果・CPU割り当て・割り込み回数が一致 |

自動モードはAppleシリコン上でArm64 JITを使います。[TSOやJITが使えない場合](tests.md#tsoを利用できない場合)を含む8通りでもゲストの記録が一致しました。

Windows 2000の[セットアップ試験](windows2000.md#cdだけを使った再試験)では、CPU数・APIC・HALの15条件を現行の自動モード、インタープリタ、旧RSで計45回起動しました。各条件で使用許諾画面までの記録が一致しました。**4・8 CPUはセットアップの自動検出まで**です。Windows上で4個以上のCPUが動いたことを示す結果ではありません。

公開版15でも[自動選択と2種類の単一CPU用HAL](../ja/testing.md#pc-9800版windows-2000のセットアップを確認する)を試しました。HDIとNHD、パッチ0106の有無を組み合わせた計12回で、各HALのフレーム記録と終了時のRAM検査値が一致しました。

## Macアプリでの再生

[アプリの比較](compare.md#アプリの再生)で通常4場面とx87の3場面を試しました。従来コアとRSで各1回、1,800フレーム、96 kHzの計14回すべてで、音声不足・音声フレームの破棄・時刻の再同期は0件でした。他の試験も並行していたため、この再生試験のCPU時間から速度倍率は求めていません。

## 既知の描画の問題

[スタープラチナのオープニング](timing.md)を倍率とVRAMウェイトの組み合わせで4通り確認しました。各3,600フレームで、従来コアとRSの画面・VRAM・音声・実行位置が一致しています。80倍・ウェイト6ではどちらも484フレーム目に表示中のページへ先に文字を書き、ちらつきが残りました。40倍・ウェイト6と80倍・ウェイト4では作業用ページに書き込まれ、正常時の1,960フレームと画面が一致しました。

## 手元で確認する

以下の手順は[統合当時のRS](https://github.com/shunnag/NP2A/tree/24c95e13874e59cbd81d3d3a785aaeb8dba13308)用です。ビルド15のタグと過去のRSのコミットを含む別のクローンで、`git switch --detach 24c95e1`、`git submodule update --init Vendor/NP2kai Vendor/ymfm-fix Vendor/NeiroKit` の順に実行してから試してください。最新版については[ビルド16の検証](build16.md)を参照してください。外部OSのディスクを指定しない場合は、生成した試験ディスクで比較できます。

```sh
git merge-base --is-ancestor v0.86.104.260905.15 HEAD
git diff --exit-code v0.86.104.260905.15 HEAD -- .gitmodules Vendor
Scripts/patch-upstream --check
swift test -c release
Scripts/test-rs-suite --full
Scripts/test-rs-release --all-cores --stress 12800
Scripts/benchmark-sound --rs --rate 96000 --core pc9821 --core pc9801 --core v30
Scripts/benchmark-core --rs --core pc9821 --asan --multiplier 16 --video-waits --rate 96000 \
  --case x87-control --case x87-pages --case x87-madd24 --case x87-madd53 --case x87-flags \
  --case x87-sincos --case x87-branch --case x87-orbit --case pg-remap --case step-popf \
  --case step-iret --case mixed --stress 2000 --repeat 0
Scripts/test-rs-export --combinations
Scripts/test-rs-export --build all
```

次の追加試験のうち、先頭の1行だけはMPFR・GMPと `pkg-config` が必要です。アプリへの組み込みは不要です。

```sh
Scripts/test-core-x87 --mpfr 10000000
Scripts/test-rs-hot --suite x87 --suite simd --samples 1000000
Scripts/test-rs-hot --suite x87 --suite simd --asan --samples 100000
Scripts/benchmark-rs-x87 --repeat 0
Scripts/benchmark-rs-x87 --rounding --repeat 0
```

Macアプリの画面試験は次の手順で行います。`--screens` を付けると画面を保存します。同じファイル名での上書きはできません。

```sh
Scripts/build-mac --test
for n in 1 2 4 8; do
    Scripts/test-rs-app --x87 --cpus "$n" --screens out/lab15
done
Scripts/test-rs-app --x87 --cpus 8 --mode portable --screens out/lab15
```

TSOの利用が可能な環境でのみ、最後の行の `portable` を `tso` に置き換えて同じ計算を試せます。外部OSの試験は[Linux/98・xv6](tests.md#mac版とライブラリ)と[Windows 2000](tests.md#pc-9800版windows-2000の起動とhal)に手順があります。

## 本流への移植

[当時の切り出し手順](https://github.com/shunnag/NP2A/blob/24c95e13874e59cbd81d3d3a785aaeb8dba13308/Docs/RS/port.md)に沿って `Scripts/export-rs --bundle out/RS-patches-15` を実行すると、6モジュールと4種類の一式を個別のパッチにできます。各パッチは公開版15を出発点とします。

- モジュールを1つ以上選ぶ全63通りで、再適用したファイルの差分3,021件が一致しました。
- `core` と `settings` はそれぞれRS無効・有効でビルドし、計4構成でSwiftのテスト各275件が通りました。`settings` は両方のMacアプリをビルドし、コアの分離とライセンスも確認しました。
- `full` の適用後は、実行権限と画像を含むGitツリーがRSのものと一致します。
