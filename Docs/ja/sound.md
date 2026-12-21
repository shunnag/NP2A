# FM音源

[ドキュメント一覧](../README.md) · [English](../en/sound.md) · [設定](settings.md) · [コアの性能と互換性](performance.md)

PC-9801とPC-9821の標準音源は[ymfm-fix](https://github.com/madscient/ymfm-fix/tree/7c4ea3ad08693ca853f82a27ca3fc9792aecfcc5)です。標準版で音源の選択操作は不要です。

[fmgen版のビルド手順](fmgen.md)では、Xcodeの準備から音源の切り替えまで説明しています。fmgen版の設定と再開用データは標準版と別に保存します。

## 音量と切り替え

- 「設定」→「サウンド」のミキサーでFMとSSGを別々に調整できます。基準は各64、範囲は0〜128で、すぐに反映されます。SSGは矩形波やノイズを鳴らす部分です。複数の音を最大音量で重ねて歪む場合はミキサーで下げてください。
- fmgenを追加したビルドでは、OPN系のボードを選ぶと音源の切り替えが表示されます。機種ごとの設定です。切り替えた後はリセットしてください。OPL3には常にymfm-fixを使います。
- ステートを読み込むと、保存時の音源で再開します。設定値は変わらず、次のリセットで設定中の音源に戻ります。fmgenで保存したステートを開くにはfmgen入りのビルドが必要です。
- 標準版は[読み込み前に音源を確認](../../Patches/NP2kai/0037-fmgen-state-check.patch)します。fmgenが必要な場合も実行中のマシンと挿入中のディスクはそのままです。起動時の自動再開では「再開用データを残して終了」を選ぶと、ディスクに書き込む前に終了できます。

## ボードごとのバランス

FMの1スロットで正弦波を鳴らしたとき（TL=0）の振幅を基準に、SSGの1チャンネル（レベル15）の振幅を調整しました。表は左右を合算する前の振幅比です。音量つまみの数値や曲全体の音量比とは異なります。

| ボード | チップ | ymfm-fixのSSG / FM | 出力 |
| --- | --- | ---: | --- |
| PC-9801-86 | YM2608 | 25% | 拡張ポートとパン指定に従う |
| PC-9801-26K | YM2203 | 30% | モノラル |
| Speak Board | YM2608 | 30% | VR設定を反映 |
| PC-9801-118、WaveStar | YMF288 | 25% | 固定クロック。WaveStarの音量指定も反映 |
| Little Orchestra L | YM2203 | 30% | 左がFM、右がSSG |
| Multimedia Orchestra | YM2203 | 30% | 左がSSG、右がFM |
| YM3438搭載部 | YM3438 | — | SSGなし |

YMF288は[ヤマハの資料 §5-2-2](https://www.cpcwiki.eu/imgs/e/ea/YMF288.pdf#page=13)にある25%を採用しました。アナログ回路を使うボードは[RetroJapSoundの比較表](https://github.com/yuuqilin/RetroJapSound#relative-ssg-to-fm-volume-ratio)と[PC-98の音量比の調査](https://est.ceres.ne.jp/2023/08/06/fm-ssg/)に基づく目安です。実機の個体差やアンプ特性までは再現していません。fmgenは従来の音量カーブを維持しており、同じ設定でもSSGが大きく聞こえます。

[ボードごとの発音制御](../../Patches/NP2kai/0036-fmgen-board-capabilities.patch)はfmgenにも適用します。たとえば26Kにはリズム音がなく、Spark BoardやPX1・PX2のYM3438にはSSGがありません。通常の86では[ADPCM用メモリが省かれている](https://nonakap.org/np2/html/help/ja/sndboard.html)ため、ADPCMの再生には「86 + Chibi-oto」やSpeak Boardを使います。通常の86でもPCM86は利用できます。

Speak BoardとSpark Boardの「左右を反転」は、「詳細」の左右入れ替え（`xspeaker`）と重ねると元に戻ります。PX1・PX2では`xspeaker`だけが全体に作用します。NP2kaiの従来の設定に合わせ、fmgenとymfm-fixではこれらのボードでFMの左右が異なります。左右のVRはymfm-fixで使えます。PX2の0288hにある86相当の音源はVRの対象外です。

44,100 Hzでの単音検査では基準のFM振幅が約8,170（16ビット出力で約−12 dBFS）、SSGの比が25.08%と30.10%でした。設定で選べる6種類の出力レート全体では、25.07〜25.17%と30.09〜30.20%でした。

独自の[試聴ディスク](../../Tests/CoreBench/sound-check.S)でも確かめられます。音源のポートを188hに設定し、生成したHDMをドライブ1に入れて起動します。同じ8音をFM、SSGの順で演奏した後に合奏します。

```sh
Scripts/benchmark-sound --write-demo /tmp/PC98-SOUND-CHECK.hdm
```

<details>
<summary>86の音程と音量を全6レートで測る</summary>

[試聴ディスクの測定結果](../sound-86-rates.tsv)は、PC-9821とPC-9801（80286）で、2音源 × 6レートの各12本を録音したものです。ymfm-fixの最初のFM音は12本とも小数第3位まで440.104 Hzで、SSGの比は24.61〜24.97%でした。fmgenを含むビルドでymfm-fixを選んでも、12本とも標準ビルドとWAVがバイト単位で一致しました。

88,200 HzのPC-9821で、FMはymfm-fixが440.104 Hz、fmgenが437.392 Hzでした。fmgenは[クロック比](https://github.com/AZO234/NP2kai/blob/5939e0c6d5985c4c08fc70f289a83290e5d3e6f7/sound/fmgen/fmgen_opna.cpp#L111-L133)の小数部を7ビットで表すため、`(7987200 / 144) × 128 / 88200 ≈ 80.496` が80に丸められます。約10.7セント低くなる従来の挙動を残しています。

[測定スクリプト](../../Tests/CoreBench/measure-tone.py)は、FMとSSGそれぞれの最初の音の左チャンネルを40〜110 msの区間で読みます。上向きに100を横切る時刻を線形補間し、通過番号と時刻の直線回帰から周期を求めます。基準は周波数レジスターから計算したFM 440.104 Hz、SSG 439.437 Hzです。`SSG_percent` は `100 × SSG実効値 / (√2 × FM実効値)` です。窓の長さとフィルターの影響で上の単音検査とは少し差があります。

以下はNP2Aのルートで実行します。PC-9801では `pc9821` を2か所とも `pc9801` に、`[NP2A]` を `[NP2A.PC9801]` に変更します。録音先の一時ディレクトリは表の直前に表示されます。

```sh
(
  set -eu
  d=$(mktemp -d)
  Scripts/benchmark-sound --write-demo "$d/86.hdm"
  export NP2A_FMGEN=1
  swift build -c release --scratch-path .build/fmgen --product np2a-headless
  bin=$(swift build -c release --scratch-path .build/fmgen --show-bin-path)
  for engine in ymfm-fix fmgen; do
    use=false
    if [ "$engine" = fmgen ]; then use=true; fi
    for rate in 11025 22050 44100 48000 88200 96000; do
      name="$engine-pc9821-$rate"
      mkdir "$d/$name"
      printf '[NP2A]\nUSEFMGEN=%s\nSNDboard=04\nvolume_F=64\nvolume_S=64\n' "$use" > "$d/$name/np2a.ini"
      "$bin/np2a-headless" --base-dir "$d/$name" --deterministic --core pc9821 \
        --multiplier 8 --sample-rate "$rate" --fdd "$d/86.hdm" --frames 1040 \
        --wav "$d/$name.wav" --output "$d/$name/frame.png"
    done
  done
  echo "$d"
  python3 Tests/CoreBench/measure-tone.py "$d"/*.wav
)
```

</details>

## ビルド

[ビルド手順](build.md)に従ってサブモジュールを用意します。fmgenの最適化は[0028](../../Patches/NP2kai/0028-fmgen-quiet.patch)、SSGの初期化と復元の修正は[0032](../../Patches/NP2kai/0032-fmgen-psg-state.patch)です。追加版でも初期値はymfm-fixです。

```sh
Scripts/build-mac --test                  # out/NP2A.app
Scripts/build-mac --fmgen --test          # out/fmgen/NP2A.app
NP2A_FMGEN=1 swift test --scratch-path .build/fmgen
```

両アプリは設定と保存先を共有します。配布時は[ymfm-fixのBSD 3条項](../../Notices/ymfm-fix.txt)を同梱してください。fmgenを組み込む場合は[原文と変更表記](../../Notices/fmgen/)の条件も適用されます。商用利用などについては[ライセンス一覧](../../THIRD-PARTY-NOTICES.md)を確認してください。

### NP2kai単体に適用する

NP2Aのルートから実行します。例は新しい一時ディレクトリを使用します。CMake、Ninja、SDL3、SDL3_ttfが必要です。検証対象はmacOS arm64のSDL3とLibretroです。

```sh
work=$(mktemp -d)
upstream="$work/NP2kai"
git clone --local Vendor/NP2kai "$upstream"
git -C "$upstream" checkout --detach 5939e0c6d5985c4c08fc70f289a83290e5d3e6f7
Scripts/export-sound-patch --fmgen-optimisation > "$work/NP2kai-ymfm-fix.patch"
git -C "$upstream" apply --check "$work/NP2kai-ymfm-fix.patch"
git -C "$upstream" apply --whitespace=nowarn "$work/NP2kai-ymfm-fix.patch"
cmake -S "$upstream" -B "$work/sdl" -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DNP2KAI_YMFM_FIX_DIR="$PWD/Vendor/ymfm-fix" \
  -DBUILD_WX=OFF -DBUILD_X=OFF -DBUILD_SDL=ON -DUSE_SDL=3 \
  -DBUILD_I286=ON -DUSE_NETWORK=OFF
cmake --build "$work/sdl" --target sdlnp2kai sdlnp21kai
```

CMakeでfmgenを加えるには構成時に`-DNP2KAI_FMGEN=ON`を指定します。Libretroでは`sdl/Makefile.libretro`に`NP2KAI_YMFM_FIX_DIR`を渡し、fmgenを加える場合だけ`NP2KAI_FMGEN=1`を指定します。構成を変える際は別のビルド先か新しいソースツリーを使ってください。

パッチ生成時の`--fmgen-optimisation`はfmgenの0028と0032を含める指定です。省くと上流のfmgenライブラリを変更しません。どちらも初期ビルドにfmgenは入りません。音源パッチには必要な既存の修正も含まれるため、未変更の上流に適用します。[高速化パッチ、V30の選択、シングルステップの修正](../../Patches/NP2kai/README.md)は独立して併用できます。

## 実装と検証

開発者向けに[ymfm-fixの更新手順と高速化の設計](ymfm-fix.md)、[採用した案・見送った案と測定データ](ymfm-experiments.md)をまとめています。

[アダプター](../../Sources/NP2Core/ymfm/)でFMとSSGをそれぞれチップのクロックで動かします。YM2203とYM2608の分周比は[YM2608の資料19ページ](https://quarter-dev.info/archives/yamaha/YM2608_Applicatin_Manual.pdf#page=19)に従い、2Dh〜2Fhのアドレス指定時に切り替えます。タイマー、割り込み、ADPCM-Bのメモリと再生、外部WAVのリズム、PCM86、MIDIは引き続きNP2側で処理します。fmgenを選んだ場合は従来のOPNA経路を使います。

- Apple Siliconでは出力レートの変換にNEONを使います。Blackman窓のFIRフィルターは256相、32〜512タップ、係数はQ15です。32タップのFMでは、全位相について各レーンの係数の絶対値の和が65,536未満なら、32ビットで部分積を加算し、最後に64ビットで合計します。それ以外は最初から64ビットで加算します。フィルターの履歴を上書きするおそれがある低い出力レートでは、1フレームずつ変換します。
- 左右のFM入力がフィルターの全区間で等しいときだけ、片側の結果を共有します。SSGは固定音量の矩形波で3チャンネルの8通りの合成値を使い、ノイズや音量変化があるときは出力が変わり得る時点でymfm-fixの処理を呼びます。変化が頻繁なら毎クロック処理します。変化が少ない場合は、音量が一定だった区間を直近の16個まで記録し、区間ごとにフィルター係数をまとめて掛けます。丸めは合計後の1回だけです。ステートの復元時にこの記録を破棄します。
- OPNの正弦波は、ymfm-fixの減衰表から位相と音量に対応する振幅をあらかじめ計算します。最初のチップの作成時にコア当たり約1.68 MiBを確保し、同じコアの各音源で共有します。OPL3では各オペレーターの波形を使います。
- 1回の処理は次のレジスター書き込みや内部更新を越えない最大128クロックです。音量変化の可能性がある最初のクロックを求め、その直前まで同じ振幅表を使います。位相とフィードバックは毎回更新し、音量が変化するタイミングではymfm-fixの処理に戻します。OPNAのLFOはAMとPMが一定のときだけ位相増分を共有します。
- OPNのLFOが停止し、チャンネル情報の更新がない間は、エンベロープのカウンターを進める時点を計算します。全チャンネルが無音になりフィードバックも消えた後は、次の書き込み、タイマーAの割り込み、復元、内部更新まで無音の判定を再利用できます。出力フィルターに残った音は最後まで再生します。SSGのノイズが聞こえない間も、768バイトの表を使って発生器を224段ずつ進めます。ほかのチャンネルの位相を参照するOPL3の打楽器は元の合成順序を保ちます。
- タイマーAで発音するCSMモードでは、音量を絞った状態でもキーを離す時点がずれないようにしています。保存、復元、長い無音区間の処理を挟んでも、1サンプルずつ連続して合成した場合と一致することを確認します。
- フィルターの履歴と位相はFMの2,520ブロックとSSGの1,280区間で、SSGのノイズとエンベロープは3,072区間で1フレームごとの処理と照合しました。位相の下位10ビット、カウンターが一周する位置、無音のチップに演奏中のステートを読み込む場合も検査します。
- [両機種での試験](../../Tests/NP2KitTests/YMFMTests.swift)では、86とSpeak Board、86と118を同時に使います。86の分周比を変えても118側の音程が維持されることを、保存・復元の前後で検査します。WaveStarのミキサー、PCM86の左右出力と音量、保存後に変更したADPCM音量も確認します。Libretroでは2個目の音源だけを鳴らし、マスターとFMの消音と復帰を確認します。
- 86＋ちびおとでは、FM・SSG・ADPCM・リズム・PCM86の5パートを同時に鳴らした録音と、各パートを単独で録音して足し合わせた値が、両機種・両エンジンですべてのサンプルで一致しました。
- FMの音量変化を制御するSSG-EGでは、[開発元のYM2608実測記録](https://github.com/madscient/ymfm-fix/blob/7c4ea3ad08693ca853f82a27ca3fc9792aecfcc5/doc/fork/upstream-review.md#L320-L356)をもとに、発音中の設定変更と減衰後の保持を検査します。08h→0Chなど3通りで音量変化の向きが切り替わり、08h→08hでは変わりませんでした。0Dhで100回発音すると、保持中に無音になったのは22回です。どの音が消えるかは書き込みのタイミングに依存します。
- [波形と発音タイミングの検査](../../Tests/YMFMFix/tables.cpp)ではYM2203とYM2608それぞれで位相と減衰量の全1,048,576通りを照合します。両チップとYMF262で、カウンターが一周する前後に音量を変え得る最初のクロックも確認します。
- 試聴ディスクの出力先を変え、21構成の33ポートを両機種・両エンジンで録音しました。132件すべてで音程、左右の出力、SSGとFMの比率を検査し、クリッピングはありませんでした。別にSSG・リズム・ADPCMの有無を調べ、搭載時20件は発音し、非搭載時28件は無音でした。
- `Scripts/test-fmgen`は上流と最適化後の16,777,216サンプルと16,384個の内部状態を比較します。SSGは初期位相を64条件で確認し、全16種のエンベロープを別のインスタンスに復元します。
- Spark BoardやPX系で使うYM3438では、キャリアを加算するごとに9ビット出力の範囲を適用します。DACを有効にすると、6チャンネル目のFMの位相は進み続け、左右の出力にはDACが入ります。符号付き9ビットの全512通りを、左・右・両側・消音の4通りで検査し、98,304フレームすべてがymfm-fixの公開`generate()`と同じ出力になりました。DACを切った後の6チャンネル目の位相とフィードバックも比較します。
- さらに、ゲストからYM3438のDACに書き込み、パン、左右反転、ボードの組み合わせを変えて144本を録音しました。各録音の最後の22,050ステレオフレーム、計3,175,200フレームで左右の値が期待通りでした。Swiftのテストでも、状態を保存・復元した後の出力を確認します。
- fmgenを選んだ場合は旧版（`b92eedf`）に0032だけを適用したものと、ymfm-fixを選んだ場合は標準版と、追加版のPCMを比べました。単音、6音、矩形波、合奏、試聴曲で両機種とも一致しました。各比較は合計9,768,960ステレオフレームです。
- `Scripts/test-ymfm`はymfm-fixの公開`generate()`と、上記のDAC専用試験に加えて8条件、計108,000フレームを照合します。さらに最適化前後のPCMと保存状態を8,000〜384,000 Hzの試験を含めてバイト単位で比較します。Apple SiliconとRosettaでそれぞれ参照版と最適化版を動かしたところ、4通りともPCMと保存状態の計53,020,972バイトが一致しました。アプリで選べる出力レートは[設定](settings.md)を参照してください。

```sh
Scripts/test-ymfm --sanitize
Scripts/test-ymfm --stress
Scripts/test-ymfm --guards
Scripts/test-ymfm --universal    # Apple SiliconとRosettaで4通りのPCMと保存状態を比較
Scripts/test-ymfm --time
Scripts/test-ymfm --breakdown
Scripts/test-ymfm --variants
Scripts/benchmark-sound
Scripts/benchmark-sound --core pc9821 --repeat 7 --frames 4800 --show-samples
Scripts/test-core-patch --sound-patch "$work/NP2kai-ymfm-fix.patch" --case fm --case mixed --case cpu-check
Scripts/test-core-patch --sound-patch "$work/NP2kai-ymfm-fix.patch" --case fm --case mixed --case cpu-check --sdl3 --fmgen
```

最後の2行では、それぞれ`--sdl3`の有無でSDL3とLibretro、`--fmgen`の有無で合成エンジンを切り替えられます。各比較では同じ音源を使います。音色やレベルの異なる2つの音源同士にPCMの一致は求めません。

旧版との比較には[標準設定の測定スクリプト](../../Scripts/benchmark-defaults)を使います。NP2Aの `b92eedf` と、その時点で参照していたNP2kai・NeiroKitのコミットがローカルのGit履歴に必要です。作業中のディレクトリの内容をそのまま使い、旧版は一時ディレクトリに取り出します。どの版も先に650フレーム分の画面、仮想時刻、音声サンプル数の一致を確認します。

```sh
Scripts/benchmark-defaults --all-rates > /tmp/np2a-defaults.tsv
```

`--stress`では、レジスター書き込みと発音の間でもステートを保存し、別のチップに読み戻します。4種類のチップと7種類のレートで7,168区間、合計12,957,596フレームを調べました。1サンプルずつ合成した場合と出力が一致し、参照版と最適化版の音声と保存状態は130,476,256バイトすべてが一致しました。

## Apple Siliconでの実測

Apple M4 Maxで合成処理だけを取り出すと、44,100 HzのYM2608で単音が37.95倍、6音が8.37倍、6音とSSGの合奏が7.26倍でした。音色と音程を変えながら6音を順に弾き直す試験（`phrase`）では5.00倍、YM3438の6音は6.31倍、5音とDACは5.30倍、YMF262の18音は5.00倍でした。比較対象は同じymfm-fixで、レート変換、音量、クロックの条件は同じです。

同じYM2608のSSGでは、ノイズ（`noise`）が13.45倍、音量が変わる矩形波（`envelope`）が20.23倍、両方を使う場合（`noise-env`）が11.15倍でした。ノイズと音量の変化を最短周期にした条件（`dense`）は6.65倍でした。

次の表にはPC-9821のゲストCPUとミキサーも含みます。86を使い、起動後の4,800フレームを44,100 Hzで処理した時間です。各7回の中央値を使用し、実行順は毎回入れ替えました。倍率の基準はそれぞれのエンジンの最適化前です。試聴曲は音色と音程を切り替えながら繰り返し演奏し、ゲストが画面の同期を待つ処理も含みます。CPUには両側で0047までの高速化をすべて適用し、音源の最適化だけを切り替えました。

| 負荷 | ymfm-fix 前 → 後 (ms) | 倍率 | fmgen 前 → 後 (ms) | 倍率 |
| --- | ---: | ---: | ---: | ---: |
| FM 1音 | 480.96 → 26.69 | 18.021× | 31.59 → 27.07 | 1.167× |
| FM 3音 | 608.30 → 58.60 | 10.381× | 75.15 → 75.88 | 0.990× |
| FM 6音 | 704.37 → 99.22 | 7.099× | 144.03 → 144.35 | 0.998× |
| FM 6音＋LFO | 789.17 → 122.43 | 6.446× | 161.55 → 161.55 | 1.000× |
| 一部を減衰 | 706.71 → 97.06 | 7.281× | 178.86 → 133.03 | 1.344× |
| SSG 1音 | 442.45 → 17.27 | 25.627× | 19.84 → 19.86 | 0.999× |
| FM 6音＋SSG | 706.14 → 109.22 | 6.465× | 158.87 → 158.49 | 1.002× |
| 試聴曲の連続演奏 | 502.55 → 49.13 | 10.230× | 47.96 → 46.26 | 1.037× |

fmgen自身の最適化の効果は発音数や減衰量によって異なります。1倍を下回る行は所要時間が増えています。[全65条件のTSV](../sound-bench-m4-max.tsv)の`1s`は合成1秒あたりの所要時間、`4800f`はコアの4,800フレーム分です。

### 標準設定で旧版と比較

旧版（`b92eedf`）と今回の標準版を、どちらも音源を指定せずに測定しました。旧版はfmgen、今回はymfm-fixです。NeiroKitはそれぞれ0.15.0と0.19.0をリンクし、この試験ではMIDI音源に演奏データを送りません。CPUとミキサーを含む全体の差です。86、CPU倍率8、44,100 Hzで、起動後の4,800フレームを7回ずつ、実行順を変えて処理しました。PC-9801には80286を使用しました。

| 負荷 | PC-9821 旧 → 新 (ms) | 倍率 | PC-9801 旧 → 新 (ms) | 倍率 |
| --- | ---: | ---: | ---: | ---: |
| FM 1音 | 36.89 → 27.89 | 1.323× | 31.71 → 27.67 | 1.146× |
| SSG 1音 | 26.38 → 17.31 | 1.524× | 19.92 → 17.11 | 1.164× |
| FM 6音 | 151.07 → 96.11 | 1.572× | 145.71 → 98.63 | 1.477× |
| FM 6音＋SSG | 165.07 → 109.87 | 1.502× | 159.49 → 110.02 | 1.450× |
| 試聴曲 | 952.60 → 49.72 | 19.158× | 52.17 → 49.56 | 1.053× |

1倍未満は処理時間が増えた条件です。音色と音量は異なります。音声のサンプル数、ゲストの仮想時刻と進行量は各条件で揃えました。[全試行のTSV](../sound-defaults-m4-max.tsv)には、旧版で内蔵音源を選んだ場合と、今回のfmgen併用版で両音源を使った場合も収録しています。

<details>
<summary>ほかの出力レートでの倍率</summary>

| 機種 | Hz | FM 1音 | SSG 1音 | FM 6音 | FM 6音＋SSG | 試聴曲 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| PC-9821 | 11,025 | 0.564× | 1.357× | 0.435× | 0.447× | 20.892× |
| PC-9821 | 22,050 | 0.835× | 1.446× | 0.798× | 0.809× | 20.651× |
| PC-9821 | 48,000 | 1.378× | 1.412× | 1.620× | 1.579× | 18.332× |
| PC-9821 | 88,200 | 1.739× | 1.613× | 2.539× | 2.549× | 15.172× |
| PC-9821 | 96,000 | 1.810× | 1.627× | 2.891× | 2.729× | 14.990× |
| PC-9801 | 11,025 | 0.359× | 0.681× | 0.384× | 0.392× | 0.498× |
| PC-9801 | 22,050 | 0.634× | 0.908× | 0.731× | 0.740× | 0.712× |
| PC-9801 | 48,000 | 1.197× | 1.100× | 1.575× | 1.537× | 1.075× |
| PC-9801 | 88,200 | 1.618× | 1.394× | 2.493× | 2.399× | 1.451× |
| PC-9801 | 96,000 | 1.689× | 1.439× | 2.678× | 2.558× | 1.520× |

</details>

出力レートが低いほど、FMの再生でfmgenが有利になります。fmgenの[合成ループ](https://github.com/AZO234/NP2kai/blob/5939e0c6d5985c4c08fc70f289a83290e5d3e6f7/sound/fmgen/fmgen_opna.cpp#L1355-L1382)は出力サンプルごとに1回動きます。ymfm-fixは86の通常設定で毎秒約55,467回（7,987,200 ÷ 144）合成してから[出力レートに変換](../../Sources/NP2Core/ymfm/np2_rate.h)します。例えば11,025 HzでもFMの合成回数は変わりません。

試聴曲ではゲストが画面の同期を待ちます。PC-9801には従来から `io/gdc.c` の `SEARCH_SYNC` があります。PC-9821では[0038](../../Patches/NP2kai/0038-perf-vsync.patch)から、条件を満たす待ちループで、イベントまでの周回分をまとめて計上します。旧標準版との演奏時間の差にはこのCPU処理が含まれます。音源を固定した[コアの比較](performance.md)と、両側に0038を適用した上の音源別の表で、それぞれの影響を確認できます。
