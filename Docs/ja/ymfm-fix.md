# ymfm-fixを更新するときの手順と高速化の設計

[開発資料](../README.md) · [English](../en/ymfm-fix.md) · [実験記録と見送った案](ymfm-experiments.md) · [ボードと音量](sound.md)

この資料は[ymfm-fix `0f445d2`](https://github.com/madscient/ymfm-fix/tree/0f445d2e0701e339e2cf90096bd357e986ae6b3e)とNP2kai `5939e0c` を組み合わせた時点の記録です。次の更新では、[0027の依存リビジョン](../../Patches/NP2kai/0027-ymfm-fix.patch)を起点にしてください。NP2kai側での配線と、ymfm-fixの合成処理を分けて調べます。

ビルド24公開後、上流で[サステインへの移行判定](https://github.com/madscient/ymfm-fix/commit/e06771d986bb21ba89960a0ee8bc3133c02fda4d)が変わりました。減衰値の下位を OPN 系では 4 ビット、OPL3 では 5 ビット落とし、キャッシュした設定値と比較します。[一括処理](../../Sources/NP2Core/ymfm/np2_fm.h)も同じ範囲で区切ります。設定値を飛び越したときは減衰を続けます。

[境界値試験](../../Tests/YMFMFix/tables.cpp)は YM2203・YM2608・YMF262 のレジスタ `80h` に 16 通りを書き、各 1,024 通りの減衰値を調べます。設定値 15 は 31 に読み替えます。通常試験と長時間試験で、ビルド24のライブラリと更新候補の PCM と保存データが一致しました。

[ビルド24で取り込んだ変更](https://github.com/madscient/ymfm-fix/compare/ba57f8d0383743455a31e82f42673f73223fbaf9...5d523b096b9ec43bd7521aa340048920a6c25067)では、OPM・OPZの位相変調用キャッシュが増え、共通の無音判定と音量計算も変わりました。NP2Aで使うOPN系とOPL3では `eg_shift` と `op_volume_offset` はともに0です。一括処理ではこの前提を使います。次回は両方の値とヘッダーの再生成を確認してください。新旧のライブラリで通常試験と長時間試験を繰り返し、PCMと保存状態が一致しました。

上流の[遅い減衰レート](https://github.com/madscient/ymfm-fix/commit/00bb76f236280f43ea961f48b55a14110a8abbea)と[サステインへの移行](https://github.com/madscient/ymfm-fix/commit/cec31155896733936ff80d3085ff6f5c6ceff94c)に合わせました。FMチャンネルに渡すカウンターは分周用の下位2ビットに加えて、OPN系では12ビット、OPL3では16ビットに制限します。ADPCM-Aと保存状態には全幅の値を残します。減衰中に設定値を書き換えた場合は、音量が指定の範囲に入ったときだけサステインに移ります。

ビルド21の参照先には [YM2414 のキーオンの修正](https://github.com/madscient/ymfm-fix/commit/9f91943) が入っています。レジスタ `08h` のビット 4 と 5 に対する演算子の割り当てが変わりました。ビルド20からの変更は `src` 内では `ymfm_opz.cpp` と `ymfm_opz.h` のみです。NP2A が使う OPN 系と OPL3 の実装、保存形式、クロック設定に変更はありません。

ビルド20では [YM2414 のタイマー B の変更](https://github.com/madscient/ymfm-fix/commit/2a20bd9) を含む版に更新しました。この機種の音源ボードは YM2414 を使いません。共通の分周値は 16 のままで、OPZ の実装だけが 32 を返します。

ビルド19では、上流の [YM2608 復元時の分周設定](https://github.com/madscient/ymfm-fix/commit/1f41aba) を取り込みました。NP2A のアダプターも YM2203 と YM2608 の分周値を検証し、復元時にレート変換を設定します。両経路で一致することを `Scripts/test-ymfm --stress` で確認します。同じ上流更新に含まれる YM2610 の保存項目追加は、NP2A が使う音源のステート形式には影響しません。

ビルド18では [CSMの実測記録](https://github.com/madscient/ymfm-fix/blob/eda2226b07c931233e52b6c1ce38f2edc64c3f6d/doc/fork/upstream-review.md#L360-L428)に合わせて、タイマーAの開始時とオーバーフロー時に1クロックだけキーオンします。`csm_clock` はタイマー動作中にCSMを有効にした場合、実効アタックレートの境界、開始直後の保存と復元も検査します。OPNの位相リセット中とOPL3の位相・エンベロープを操作するテストモードでは、無音の演算子も1クロックずつ進めます。OPL3の低い音域では位相増分の丸め方が変わっています。

ビルド15で取り込んだ `7c4ea3a` までの変更は、主にYMF278BのPCM処理です。NP2Aは `ymfm_pcm.cpp` をコンパイルしますが、PC-98のYM2608などを鳴らす経路ではこのチップを使いません。[従来の測定値](ymfm-experiments.md)は測定時の `f20308e` のままです。

**同じ上流版を使い、最適化を切っても入れても、出力とその先の発音が一致すること**を基準にします。上流が発音を修正した場合、以前のPCMと異なること自体はあり得ます。音量を絞ったまま進む位相や、次の書き込みで聞こえる残響も検査します。

## 更新作業

### 1. 変更範囲を絞る

NP2Aのルートで、作業用のクリーンなチェックアウトを使います。最初に現行版で `Scripts/test-ymfm` を通します。`Scripts/check-dependencies` はリモートとインデックスと作業ツリーを比べます。`Scripts/bump-upstream` が更新するのはNP2kai側です。

```sh
chip=Vendor/ymfm-fix
old=$(git rev-parse ":$chip")
git -C "$chip" rev-parse HEAD
git -C "$chip" fetch origin main
next=$(git -C "$chip" rev-parse FETCH_HEAD)
git -C "$chip" log --oneline "$old..$next"
git -C "$chip" diff --stat "$old" "$next"
git -C "$chip" diff -W "$old" "$next" -- src/ymfm_fm.h src/ymfm_fm.ipp
git -C "$chip" diff -W "$old" "$next" -- 'src/ymfm_opn.*' 'src/ymfm_opl.*' 'src/ymfm_ssg.*'
```

HEADと `old` が違えば、どの差分を試しているか先に確認します。`-W` で関数全体を表示すると、変更行の前後で呼び出し順や丸め位置が変わった場合も分かります。`ymfm.h`、PCM、ADPCM、追加ファイル、ライセンスの変更も最初の一覧で確認します。

| 上流で変わった箇所 | NP2A側で照合する箇所 | 見落としやすい違い | 主な検査関数 |
| --- | --- | --- | --- |
| `ymfm_fm.ipp` の `fm_engine_base::clock`、`prepare`、`save_restore` | `Preparation`、`Device::transfer`、`timer_a` | 更新の直前と直後、書き込み直後の準備、CSMのキーオフ | `csm_clock`、`channel_blocks`、`stress` |
| `fm_operator::clock`、`clock_envelope`、`clock_ssg_eg_state` | `fixed_span`、`Sustained`、OPNA用の特殊化 | 音量が変わるクロック、状態遷移、位相の再開 | `check_operator_tables`、`envelopes`、`ssg_eg` |
| `attenuation_to_volume`、`abs_sin_attenuation`、`compute_volume` | `Levels`、`opn_sine`、`Slot::sample` | 符号、無音の境界、位相の下位ビット | `check_operator_tables`、`sustained` |
| `fm_channel::clock`、`output_2op`、`output_4op` | `carriers`、`Sustained::mix`、`silent_channels` | 演算子の順番、フィードバック、各加算時の飽和 | `channel_blocks`、`wake`、`opn2_dac` |
| `ymfm_opn.cpp` の `clock_noise_and_lfo`、`compute_phase_step`、`cache_operator_data` | `modulated`、`advance_opn`、`Device::transfer` | AM/PMの変化、位相増分の特殊値、LFO無効時の値 | `channel_blocks`、`sustained`、`resume_idle` |
| 各チップの `generate`、`clock_fm_and_adpcm`、`update_prescale` | `Device::fm_tick`、`multiplex`、`write_reg`、`Rates` | DAC、左右の経路、分周比、ADPCMの二重発音 | `reference`、`opn2_dac`、`pan`、`YMFMTests` |
| `ymfm_ssg.cpp` の `clock`、`output` と `ymfm_ssg.h` | `advance_counters`、`fixed_tones`、`changing_runs` | 周期0、途中で周期を縮めた最初の変化、複数の同時変化 | `silent_clock`、`tone_edges`、`noise_boundaries` |
| `ymfm_opl.cpp`、`ymfm_fm.ipp` の `output_rhythm_ch*`、`keyonoff` | `opl_generate`、`released`、OPL3用のキー処理 | 楽器間での位相参照、4演算子の再割り当て、再発音 | `opl`、`opl_parity` |
| クロック、音声の型、出力範囲、サンプル数 | `Filter`、`Stream`、`Device::mix_to` | 飽和と丸め、履歴の上書き、パン変更直後の左右差 | `filters`、`filter_batches`、`ssg_windows`、`stereo_tail`、`ssg_dc` |

参照先は[上流の共通FM処理](https://github.com/madscient/ymfm-fix/blob/0f445d2e0701e339e2cf90096bd357e986ae6b3e/src/ymfm_fm.ipp)、[OPN](https://github.com/madscient/ymfm-fix/blob/0f445d2e0701e339e2cf90096bd357e986ae6b3e/src/ymfm_opn.cpp)、[OPL](https://github.com/madscient/ymfm-fix/blob/0f445d2e0701e339e2cf90096bd357e986ae6b3e/src/ymfm_opl.cpp)、[SSG](https://github.com/madscient/ymfm-fix/blob/0f445d2e0701e339e2cf90096bd357e986ae6b3e/src/ymfm_ssg.cpp)、[アダプター](../../Sources/NP2Core/ymfm/)、[単体試験](../../Tests/YMFMFix/check.cpp)、[全数照合](../../Tests/YMFMFix/tables.cpp)、[NP2Aの統合試験](../../Tests/NP2KitTests/YMFMTests.swift)です。表は関数名で追えるようにしています。

### 2. 作業中の版を動かさずに試す

```sh
Scripts/test-ymfm --candidate "$next"
Scripts/test-ymfm --candidate "$next" --stress
```

[試験スクリプト](../../Scripts/test-ymfm)は、取得済みのコミットから `src` を一時展開します。参照版が読む原本を残し、最適化版は候補のヘッダーから作り直します。手元のアダプターも一時コピーに置くので、引用符でインクルードしたときに隣の古いヘッダーを拾いません。作業ツリー、サブモジュールのHEAD、インデックスはそのままです。`--candidate` なしでは生成物と依存先の不一致をビルド前に検出します。

`--candidate` にはローカルのコミットIDや `FETCH_HEAD` が使えます。未コミットの依存先の編集は含みません。`--ymfm-dir` は別のymfm-fixチェックアウト、`--upstream` は音源パッチを適用した別のNP2kaiを指します。依存先の候補で合成処理の見通しが立ったら、次の手順で本体のビルドを検証します。

#### 実際の変更で試した例

[`1c51411` から `f20308e` の間](https://github.com/madscient/ymfm-fix/compare/1c514115c9940bdef321194d1ac5ed1e0845e104...f20308e15af506bfc3f6f30e14484b330acee89b)に、上流は `ssg_inverted` と `ssg_inverted_ignoring_key` の定義を `ymfm_fm.ipp` から `ymfm_fm.h` へ移しました。古い `np2_operators.h` が残っていると、実装側から定義がなくなったのに、最適化版が読むヘッダーには宣言しかありません。差分パッチ自体はどちらにも適用できます。

2つのコミットで `--candidate` を実行したところ、それぞれの参照版と最適化版で53,020,972バイトが一致しました。意図的に古いヘッダーを残したテスト用コピーでは、通常実行がビルド前に停止し、`--candidate` はコピーを変更せずに完了しました。

### 3. 差分を当て直す

`switch` は作業用サブモジュールのチェックアウトを変更します。`apply --check` は適用できるかの確認だけです。

```sh
git -C "$chip" switch --detach "$next"
git -C "$chip" apply --check "$PWD"/Patches/ymfm-fix/*.patch
cmp "$chip/LICENSE" Notices/ymfm-fix.txt
Scripts/patch-upstream --check
```

ライセンスが変わった場合は内容を精査し、[同梱文](../../Notices/ymfm-fix.txt)と[一覧](../../THIRD-PARTY-NOTICES.md)を更新します。`patch-upstream --check` が報告する「パッチの衝突」と「生成済みのコピーが古い」は次のように区別します。

[0001](../../Patches/ymfm-fix/0001-ssg-silent-clock.patch)は `ssg_engine` にカウンター更新用のメソッドと、一時的に使う型を宣言します。[0002](../../Patches/ymfm-fix/0002-fm-constant-level.patch)は `fm_operator` と `fm_channel` の位相やフィードバックに `Sustained` からアクセスできるようにします。どちらもチップのインスタンスにフィールドを追加しません。

- 原本は `Vendor/ymfm-fix` に残します。[生成処理](../../Scripts/patch-upstream)が呼び出す [`np2a_ymfm_headers`](../../Scripts/lib/ymfm.sh) がヘッダーの一時コピーにパッチを当て、`np2_ssg.h` と `np2_operators.h` を生成します。衝突時は差分ファイルを直します。生成物だけの不一致なら、原本の更新内容を確認してから `Scripts/patch-upstream` を実行し、生成結果をレビューします。
- `ymfm_opn.h` 等の前に生成ヘッダーを読み込みます。多重定義を避けるために上流と同じインクルードガード（`YMFM_SSG_H`、`YMFM_FM_H`）を使います。上流でガードが消えた場合やインクルードの順序が変わった場合は、各翻訳単位が同じクラス定義を見ているか確認します。
- [np2_ymfm.cpp](../../Sources/NP2Core/ymfm/np2_ymfm.cpp)にOPNとSSG、[np2_opl.cpp](../../Sources/NP2Core/ymfm/np2_opl.cpp)にOPL、[np2_ymfm_aux.cpp](../../Sources/NP2Core/ymfm/np2_ymfm_aux.cpp)にADPCMとPCMの実装を取り込みます。Clangが呼び出し元と本体を一緒に最適化でき、テンプレートの特殊化を実体化の前に宣言できます。取り込んだ `.cpp` を重複してコンパイルしないよう、[SwiftPM](../../Package.swift)と[上流向けビルド差分](../../Patches/NP2kai/build/ymfm-fix.patch)を一緒に確認します。
- 上流の処理を置き換えた箇所は、パッチに衝突がなくても新しい修正を取り込み損ねます。特に `np2_ymfm.cpp` の `template<>` と `np2_fm.h` の `Sustained` を上の表に沿って読み比べます。上流と同じ動作を確認できない経路は、該当する条件だけ元のクロック処理に戻してから調べます。

### 4. 正しさを確認してから固定する

```sh
Scripts/patch-upstream
Scripts/patch-upstream --check
Scripts/test-ymfm
Scripts/test-ymfm --sanitize
Scripts/test-ymfm --stress
Scripts/test-ymfm --guards
Scripts/test-ymfm --size
Scripts/test-ymfm --universal    # Apple Silicon、Rosetta のある環境で追加実行
Scripts/test-fmgen
Scripts/benchmark-sound
```

`Scripts/test-ymfm` は同じ依存リビジョンから2本を作ります。参照版は `NP2_YMFM_REFERENCE` と `NP2_YMFM_SCALAR` を定義し、元のヘッダーと1クロックずつの合成を使います。両版でPCMとチップの保存データを同じ順に書き出し、`cmp` で照合します。`--stress` は発音中、無音時、書き込みと次の発音との間も検査します。`--guards` では、判定を一つずつ壊した一時コピーで[12件の検出例](ymfm-experiments.md)を再現します。

**両版で共用する部分もあります。** レート変換の仕様、ボードのゲイン、OPL3の再発音処理などは2本の比較だけでは判断できません。[公開 `generate()` との照合](../../Tests/YMFMFix/check.cpp)、単音の周波数と振幅、[ゲストがポートを操作する試験](../../Tests/NP2KitTests/YMFMTests.swift)を併用します。上流の意図的な変化はその版の修正内容、実測資料、最小のレジスター列で確認します。以前の数値に合わせて係数を動かすと原因が分からなくなります。

次に、fmgenを追加したビルドから標準ビルドへ現在のテスト用ステートを引き渡します。2つの作業ディレクトリを分けて、設定の違うビルドが混ざるのを防ぎます。

```sh
work=$(mktemp -d)
mkdir "$work/states"
export NP2A_TEST_FMGEN_STATE="$work/states"
NP2A_FMGEN=1 swift test --scratch-path "$work/optional" \
  --filter 'YMFMTests|AudioRateTests|StateSaveSoundTests|BoardOptionsTests'
NP2A_FMGEN=0 swift test --scratch-path "$work/standard"
unset NP2A_TEST_FMGEN_STATE
Scripts/check-licenses "$work/standard/out/Products/Debug" "$work/optional/out/Products/Debug"
```

SwiftPMの出力先が違う場合は、`NP2Core.o` と `NP2Core98.o` がある各ディレクトリに読み替えます。

参照版と最適化版の双方で新しい挙動を確認できたら、`0027` の `Dependency: madscient/ymfm-fix` に `next` の完全なコミットIDを記録します。[音源ガイド](sound.md)の現在の版へのリンクと、特定の過去の実験を示すリンクを区別します。

```sh
patch="$work/NP2kai-ymfm-fix.patch"
Scripts/export-sound-patch --fmgen-optimisation > "$patch"
Scripts/test-core-patch --sound-patch "$patch"
Scripts/test-core-patch --sound-patch "$patch" --fmgen
Scripts/test-core-patch --sound-patch "$patch" --sdl3
Scripts/test-core-patch --sound-patch "$patch" --sdl3 --fmgen
```

CMake、Ninja、SDL3、SDL3_ttfを使います。書き出し時には `0027` と依存先のHEADが照合されます。上流へ適用する手順とビルド条件は[音源パッチ](sound.md)を参照してください。変更を取り込む際はサブモジュールの参照、`0027`、必要な差分、生成したヘッダーとテストを一緒に扱います。`Scripts/check-dependencies` で新しい版を照合するのは `git add Vendor/ymfm-fix` の後です。

速度を確認する段階で[4構成の比較と実験記録](ymfm-experiments.md)に進みます。チップの更新と最適化の変更を分け、同じ負荷で旧版の参照・最適化版、新版の参照・最適化版を測ると、変化の原因を切り分けられます。

## 高速化の設計

### 処理をまとめてよい範囲を先に決める

使う時間の単位は3つです。FMの1クロックはFMの合成1回、SSGの1クロックはSSGのカウンター更新1回、出力の1フレームは左右1組です。ベンチマークのゲスト画面の1フレームとは区別します。

86の通常設定ではマスターが7,987,200 Hz、FMがその1/144、SSGが1/32です。最高精度の合成で同じFM値を18回、同じSSG値を4回読み直す部分を省くため、各音源から値が更新される周期で取り出し、別々に出力レートまで変換します。これでFMとSSGの音量も独立に扱えます。

| 経路 | 合成と変換の順序 |
| --- | --- |
| FM | チップ別の合成 → FIRフィルター → 左右の振り分け・VR・音量 → ミキサー |
| SSG | 矩形波・ノイズの合成 → FIRフィルター → 直流除去・音量 → ミキサー |
| その他 | NP2kaiのADPCM-B・外部WAVのリズム・PCM86など → ミキサー |

レジスターを書き換える直前までの音をNP2kaiが確定します。音源ごとに必要なクロック数が違っても、同じ仮想時刻で止めます。

- `Stream::pending` は持ち越した位相を含め、必要なクロック数を整数で求めます。`window` は指定したクロック数に収まる出力フレームだけを選びます。短い呼び出しの次にはレジスター書き込みが入り得るため、余分な音を先に合成しません。
- YM2203のクロックも同じ基準で表します。YM2203とYM2608の分周変更はアドレス2Dh〜2Fhへのアクセスで反映し、FMの分母は144、72、48、SSGは32、16、8を使います。`select` が端数の位相を新しい周期に移します。YMF288に同じ切り替えはありません。
- タイマーと割り込みの時刻はNP2kaiが決め、CSMのタイマーAイベントをチップに渡します。ADPCM-Bのメモリ、外部WAVのリズム、PCM86、MIDIもNP2側で扱います。同じ書き込みで両エンジンが二重に発音しないか、[OPNAの接続](../../Sources/NP2Core/patched/sound/opna.c)と[分周の差分](../../Patches/NP2kai/0030-ymfm-prescaler.patch)を確認します。

### FMの更新とチャンネルの順番

中心は[np2_fm.h](../../Sources/NP2Core/ymfm/np2_fm.h)の `Preparation`、`ChannelBlock`、`Sustained` です。

4096という更新判定やエンベロープの進み方は上流の実装に依存します。一方、ブロック長128、最小12クロック、LFO使用時の最小18クロック、SSGの処理を切り替える16、32フレームは費用を抑えるためにNP2Aで選んだ値です。後者を調整するときも、前者の境界を越えないことをテストします。

1. **更新の境界を守る。** 上流は書き込みで `m_modified_channels` が立った時か、`m_prepare_count++ >= 4096` の時に各チャンネルを準備します。後置加算に注意してください。例えば開始値4095なら1クロックだけその手前です。`stable` が成り立たなければ元の順で進めます。静かな区間でもこの境界でキーが離れることがあります。
2. **共通状態を先に進める。** 境界をまたがない区間を最大128クロックずつ処理します。全チャンネルで共用するカウンター、変調、ノイズが各時点で確定すると、チャンネルごとに連続して計算できます。演算子やフィードバックを何度も読み直す費用を減らせます。12クロック未満は準備の費用を避けるため元のループに戻します。
3. **音量更新の可能性があるクロックの直前で止める。** OPNはエンベロープカウンターの下位2ビットが0、1、2と進みます。`first` から `n` クロック先は符号なし32ビットで `first + n + (n + (first & 3)) / 3` です。OPL3は毎回4を足します。上流の `clock_envelope` は、カウンターの上位ビットをレートに応じて左シフトし、下位11ビットがゼロの時だけ音量を変え得ます。周期はすべて2のべき乗なので、`fixed_span` は最速の演算子から全員に共通の安全な区間を求めます。音量更新のクロック自体は元の処理を通し、再び判定します。アタックの終端、減衰から持続への移行、SSG-EGの反転や再始動は先回りできません。4クロック未満の短い区間が続くときは通常処理に戻します。
4. **変わらない値だけを共有する。** `Sustained::mix` は波形表の行、位相増分、出力先を保持します。位相、変調、フィードバックの履歴は1クロックごとに進め、終了時に書き戻します。OPNの8アルゴリズムは `carriers` に集め、演算子間の右シフトとキャリアごとの加算・飽和を元の順で行います。先頭の3演算子が確実に無音で3クロック以上ある場合は、残るキャリアだけを計算し、ほかの位相を進めてフィードバックを空にできます。
5. **変調区間を上流の実装で求める。** OPNAのLFOが有効なら、18クロック以上の区間でレジスターのコピーを `clock_noise_and_lfo` に通し、AMとPMが両方変わらない長さを求めます。`compute_phase_step` をその区間で共有し、最後に `PHASE_STEP_DYNAMIC` を復元します。計算した位相増分が特殊値と一致したら、実際のPMを上流に渡す経路を使います。プレビュー用コピーが上流で副作用を持つようになれば、この方法を再検討します。
6. **無音でも時間を進める。** `silent_channels` が対象にするのは、全演算子がリリース完了か、持続中で音量が変化せず確実にゼロになるチャンネルです。SSG-EGと可変の位相増分を除外します。未反映の書き込み、残ったフィードバック、SSG-EGの反転方向などがあれば冒頭の3クロックを通常処理します。再利用する `resting` は書き込み、タイマーA、読み込みで破棄し、更新の境界では再判定します。フィルターの履歴が空になるまで出力処理を続けます。

境界の試験では、41,600 Hzの3,072フレームが通常分周のFMでちょうど4,096クロックになることを使います。`channel_blocks` は3,071、3,072、3,073フレームとその直後の1フレームを検査します。位相には別の落とし穴があります。`0x55555555 × 3 = 0xffffffff` は正しい32ビットの増分ですが、位相増分のキャッシュでは同じ値が「毎回計算する」という目印です。`Sustained::advance` は積をキャッシュへ格納せず、符号なしのまま位相へ足します。

ここでのSSG-EGはFM演算子の特殊エンベロープです。独立の矩形波を作るSSGとは検査も処理も違います。上流でSSG-EGが変わったら[実測に基づく試験](https://github.com/madscient/ymfm-fix/blob/0f445d2e0701e339e2cf90096bd357e986ae6b3e/doc/fork/upstream-review.md#L326-L358)と `ssg_eg` を先に見ます。

#### 例　12クロック目で通常処理に戻す理由

OPNで、ブロック直前のエンベロープカウンターが0、チャンネル内で最も速い演算子の実効レートが36とします。SSG-EGは無効で、アタックの終了などの状態遷移は保留されていないものとします。

上流の `clock_envelope` は3クロックごとに呼ばれます。引数はその時点のカウンターを右に2ビットシフトした値です。

| クロック | カウンター | 引数 | 左シフト後 | 下位11ビット |
| --- | --- | ---: | ---: | ---: |
| 1–3 | 1, 2, 4 | 1 | 512 | 512 |
| 4–6 | 5, 6, 8 | 2 | 1024 | 1024 |
| 7–9 | 9, 10, 12 | 3 | 1536 | 1536 |
| 10–12 | 13, 14, 16 | 4 | 2048 | 0 |

レート36なら左シフトは `36 >> 2 = 9` ビットです。1、2、3をシフトした値は下位11ビットがゼロになりません。初めてゼロになるのは `4 << 9 = 2048` の時です。`fixed_span` に渡す先頭の値は、1クロック進めた後の **1** です。その戻り値は **11** になります。最初の11クロックは同じ音量で位相とフィードバックを進め、12クロック目は上流で合成します。これで12番目の出力にはその時点の音量が反映されます。[表の検査](../../Tests/YMFMFix/tables.cpp)ではレート1〜63と32ビットの折り返し付近も1クロックずつ照合します。

### 振幅表とチップ固有の処理

- `Levels` は上流の `attenuation_to_volume` から変換表を作ります。13ビットの出力は13回右シフトするとゼロになるため、減衰量832（13 × 64）以降を無音として扱えます。この前提は減衰の単位、ビット幅、SSG-EG時のシフトに依存します。
- OPNは全演算子の正弦波が共通です。`opn_sine` は減衰量ごとに符号付きの1周期を作り、クロックごとの処理を1回の参照にします。最後の無音行を含む833行 ×（1,024点＋余白32点）× 2バイトで1,759,296バイトです。64バイトの余白は、異なる音量の行が同じキャッシュ位置を取り合うのを抑えるためです。コア内で共有します。位相は32ビットのまま進め、参照時だけ下位10ビットを落とします。
- YM2203は `roundtrip_fp` を通してから左右へ複製します。YM2608とYMF288では拡張モードと出力マスクを反映します。YM3438は `shift=5`、`limit=256` を上流と合わせ、DAC有効時にも第6チャンネルをクロックし、出力だけをパン指定に従って差し替えます。SSGを持たないチップです。
- OPL3は演算子ごとに波形が違うので、OPNの正弦波表を使いません。2演算子の安定区間だけ `Sustained` で合成し、4演算子の経路は上流の接続を使います。AM/PM使用時とリズムモードではチャンネル順の一括処理を避けます。打楽器では6〜8番チャンネルの位相を別の楽器が参照するため、無音判定からも除外します。
- `np2_opl.cpp` の `keyonoff` と `clock_keystate` はNP2kaiの同一サンプル内でのキーオフ→オンを扱います。`m_key_state == 2` を再発音待ちとして使うため、上流の同名フィールドやキー処理が変わったら、この特殊化がまだ必要か確認します。参照版にも含まれます。

### SSGの変化点とノイズ

`advance_counters` は区間の最終状態を、`fixed_tones` または `changing_runs` は途中の出力を求めます。出力に接続されていない発振器も進めておくことで、次のレジスター書き込みで接続されたときに正しい音が出ます。

| 条件 | 処理 | 残すべき性質 |
| --- | --- | --- |
| 16出力フレーム未満 | 毎クロック `clock`→`output` | 途中に書き込みが入っても先読みしない |
| 全音量ゼロ、直流分の丸め値がゼロ、履歴も空 | カウンターとフィルター位置だけ進める | 音量を戻した時の波形と位相 |
| 固定音量、聞こえるノイズなし | 上流から3音の高レベルを取り、8通りの和を作る | 合計してから `× 2 / 3`。複数の同時変化も処理する |
| ノイズ・音量変化あり | コピー上で出力が変わり得る時点を探し、そこで上流の合成を呼ぶ | 発生器3個、ノイズ、エンベロープのうち最も早い時点 |
| 変化が多い | 各周期 `p` について `256 / p` の整数和が64を超えたら毎クロック合成 | 変化点探索の費用を抑える。無視する変化はない |

周期を短くして進行中のカウントが新しい周期を超えた場合、次のクロックで1回だけ切り替わります。初期カウントを `min(count, period - 1)` にしてから進めます。周期0は1として扱い、ノイズのシフト間隔はその2倍です。繰り返さないエンベロープとホールド設定では、上流の `output` が状態を32で止める処理も反映します。

ノイズは17ビットのシフトレジスターで、ビット0と3の排他的論理和が次に入ります。14回分は新たに入ったビットをまだ参照しないので一度に計算できます。長い区間は、入力を6、6、5ビットに分け、それぞれを224回進めた表の結果を排他的論理和で合わせます。表は3 × 64 × 4 = 768バイトです。残りは14回ごと、最後は端数だけ進めます。上流でタップ位置や初期値が変われば、`noise_boundaries` と `silent_clock` で再確認します。

### 出力レート変換とApple Silicon

[np2_rate.h](../../Sources/NP2Core/ymfm/np2_rate.h)の `Filter` はBlackman窓とsinc関数から256相、32〜512タップの係数を作ります。Q15に丸めた後で中央の係数に差分を足し、各行の合計を32,768にします。履歴は512点のリングを2組持ち、折り返しでも連続領域を読めるようにします。

- **通常の積和**ではNEONで符号付き16ビットの入力と係数を8組ずつ乗算します。32ビットの積を64ビットに広げて加算し、端数処理は最後の `(sum + 16384) >> 15` に集めます。
- **FMの32タップ**では係数の添字を4で割った余りごとに絶対値を足します。256相の全レーンで合計が65,536未満なら、最大入力の絶対値32,768を掛けても2の31乗未満です。このときだけ32ビットの部分和を使い、水平加算で64ビットに広げます。1相でも範囲外なら通常の積和を使います。係数の合計だけでは負の係数による途中のあふれを判定できません。
- **左右の共有**はフィルターが読む全履歴と今回の区間で左右が同じと確定した場合に限ります。パンを中央に戻した直後には、以前の左右差が残ります。`batch` は入力点数とタップ数の和が512を超えれば、古い値を消す前に1フレームずつ変換します。
- **SSGの変化が少ない場合**は同じ値が続く区間を最大16個記録します。`step` を係数の累積和とすると、新しい値 `x` が先頭 `k` 点、残りが `y` の窓の積和は `32768 × y + (x - y) × step[k - 1]`です。変化が複数回あっても区間ごとに係数をまとめ、丸めは最後の1回です。
- `sparse` は通常のSSG分周（32）、1出力フレーム当たり1クロック以上、32出力フレーム以上の区間で使えます。必要な区間数の上限 `1 + Σ ceil(taps / p)` が `min(16, taps / 8)` 以内なら累積和を使えます。履歴が足りないときは通常の積和でつなぎます。直流除去では係数が偶数の場合だけ掛け算の前に2で割ります。奇数だと負のサンプルの丸めが変わります。

#### 例　SSGの合成とフィルターは別々に選ぶ

86の通常分周で44,100 Hz、256フレームを処理します。SSGは249,600 Hzなので、フィルター長は `24 × 249600 / 44100` を8の倍数に切り上げて136タップ、累積和を使う区間数の上限は16です。

| 音 | 有効な周期（SSGクロック） | 合成の選択 | フィルターの選択 |
| --- | --- | --- | --- |
| `ssg` | 125 | 固定音量の変化点を使う | 上限見積もり `1 + 2 = 3`。累積和を使える |
| `noise-env` | 125、24、91 | 密度 `2 + 10 + 2 = 14`。変化点を探す | `1 + 2 + 6 + 2 = 11`。累積和を使える |
| 固定音量の高速な3音 | 14、18、12 | 固定音量の変化点を使う | `1 + 10 + 8 + 12 = 31`。通常の積和 |
| `dense` | 4、2、1 | 密度 `64 + 128 + 256 = 448`。毎クロック合成 | 通常の積和 |

ノイズ周期のレジスター値12と0は、それぞれ24クロックと2クロックに対応します。変化点を使って合成しても、フィルターの窓に変化が多ければNEONの積和を使います。この2か所を区別すると、[実験記録](ymfm-experiments.md)の `edges-only` と `ssg-history` が別の費用を測っていることが分かります。

### ボードの音量を変えていないか

音量64の1キャリア（TL=0）をピーク約8,170にそろえます。チップの出力範囲が違うため、FMの倍率はYM2203、YM2608系、YM3438でそれぞれ2、4、3を使い、音量を掛けて128で割ります。SSGは15 Hzの直流除去後に音量と係数15または18を掛けて2,560で割ります。単音のピーク比の目安は86・118が25%、26K・Speak Boardが30%です。[根拠と配線の違い](sound.md)も確認します。

異常があれば、まず左右別にFMとSSGの単音を測り、次に2個目の音源、VR、パン、音量0と64、各パート単独と合奏を比べます。fmgenでは従来の音量カーブを保ちます。fmgenの最適化とSSGの復元に関する変更は[0028](../../Patches/NP2kai/0028-fmgen-quiet.patch)と[0032](../../Patches/NP2kai/0032-fmgen-psg-state.patch)に分けています。

86では[試聴ディスクの全6レートの測定値](../sound-86-rates.tsv)と、同じ区間の[音程と音量](../../Tests/CoreBench/measure-tone.py)を比べます。FMの基準は440.104 Hz、SSGは439.437 Hzです。fmgenには88,200 Hzで約10.7セント低くなる丸めがあり、音源間の差と最適化前後の差は分けて調べます。

### 差が出たとき

`cmp` が最初の違いを報告したら、同じコミットと同じ試験モードで `--locate` にバイト番号を渡します。次の例は[直流除去の丸めの事例](ymfm-experiments.md)です。

```sh
Scripts/test-ymfm --candidate HEAD --locate 39897969
```

`byte` は `cmp` と同じく先頭が1です。`record` はその条件で書き出したPCMまたは状態の通し番号で、1から始まります。`frame` と `channel` はそのPCM内で0から始まり、ステレオは左0・右1、YMF262は4出力です。`state offset` は保存したバイト列内の0始まりの位置です。`->` は保存後、別の出力レートに読み込んだことを示します。

`--stress` の結果なら `--stress` を付け、`--candidate` には検査したコミットIDを使います。テストの順序や保存サイズが変わると同じバイト番号が別の音を指します。古い番号は修正後の合否判定には使えません。最初に個別の検査式で止まった場合は、表示された関数と条件を先に確認します。

| 症状 | 先に見る場所 |
| --- | --- |
| 公開 `generate()` と合わない | チップ選択、分周、出力マスク、DAC置換、右シフト、加算途中の飽和 |
| 最適化版だけタイミングがずれる | `stable` の後置加算、`fixed_span` の最終クロック、変調区間の境界 |
| 長い無音や再発音の直後だけ違う | フィードバック3個、SSG-EGの方向、位相の下位10ビット、ノイズの継続、履歴の末尾 |
| 書き込み直後に保存すると変わる | `save_restore` のキャッシュ無効化。`prepare` を早く呼ぶとCSMのキーが離れるため、未反映の変更と次回更新の位置を保つ |
| arm64だけ、特定のレートだけで違う | `--breakdown` のどの比較で止まるか、係数の絶対値の和、履歴の折り返し、48,000 Hzの直流除去、1フレーム処理と一括処理の差 |
| 単体は合うがアプリでは違う | 同時に鳴っている別のチップ、ボード側ミキサー、`xspeaker`、VR、チップにない機能への書き込み |

最小の再現例ではチップ、分周、出力レート、レジスター列、書き込み間のフレーム数を固定します。同じ列を1フレームずつと一括で鳴らし、最初に差の出る位置とその次のキーオンまでを残します。[実験記録](ymfm-experiments.md)には速度比較の読み方、実際に見送った条件、再測定の手順があります。
