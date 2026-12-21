# RSから本流へ移す

[操作](README.md) · [コア](core.md) · [測定結果](results.md) · [試験](tests.md) · [上流へのパッチ一覧](../../Patches/NP2kai/README.md)

基点はNP2Aの `5e0a191d63ecf1c2509d573658003520283ba30e` です。実験ブランチのコミット済みの内容から、[書き出しツール](../../Scripts/export-rs)が目的別の差分を作ります。ローカルの `main`、作業ファイル、通常のインデックスには触れません。

## どれを選ぶか

| 目的 | 一式のファイル名 | 取り込まれる範囲 |
| --- | --- | --- |
| 従来のCPUのまま修正を取り込む | `fixes.patch` | 下表から必要な組だけを選べます。RSの実行ループは入りません。 |
| 研究部分を試す | `modules.patch` | 単体試験付きの研究モジュール。通常のアプリの動作・ビルドは変わりません。 |
| ライブラリでRSを試す | `core.patch` | RSとマシン側の変更、C API、Swift側の対応、試験。既定は従来のCPUです。 |
| 設定画面も含める | `settings.patch` | `core` に実行方式・CPU数などの画面とヘルプを追加。アプリ名・設定場所・署名・自動更新は本流のままです。 |
| 実験機全体を再現する | `full.patch` | 版番号、アプリ名、別の設定場所、署名設定、資料を含むRSブランチのファイルツリーそのもの。自動更新・リリースは停止します。 |

**1つの作業ツリーには1本**を適用します。各パッチは同じ基点から作ります。複数のパッチを順に当てると、同じ変更が重複することがあります。複数の項目が必要なら `--component` を繰り返して1本にまとめます。`core` はすでに修正と研究モジュールを含み、`settings` は `core` を含みます。`fixes` と `modules` は一式を書き出したときの集合名です。

## まず小さな変更を試す

RSのリポジトリで実行します。下の例は一意の作業場所を作ります。ほかの組み合わせは別の作業場所で繰り返します。

```sh
git status --short
git submodule update --init Vendor/NP2kai Vendor/ymfm-fix Vendor/NeiroKit
base=5e0a191d63ecf1c2509d573658003520283ba30e
trial=$(mktemp -d)
Scripts/export-rs --component timer --component audio-clock --output "$trial/clock.patch"
git worktree add --detach "$trial/NP2A" "$base"
(
    set -e
    cd "$trial/NP2A"
    git apply --check --index --whitespace=nowarn "$trial/clock.patch"
    git apply --index --whitespace=nowarn "$trial/clock.patch"
    git diff --cached --stat
    git submodule update --init Vendor/NP2kai Vendor/ymfm-fix Vendor/NeiroKit
    Scripts/patch-upstream --check
    Scripts/gen-core-api --check
    swift test -c release
)
```

`--whitespace=nowarn` は上流のCRLFと元の字下げを保持します。適用の失敗はエラーです。複数の変更が同じ上流ファイルに触れても、実験ブランチの生成済みファイルを丸ごと持ち込むことはありません。指定したパッチを番号順に基点に当て直し、追加ソースの列挙と相対includeの置換を再現し、[対応表](../../Patches/NP2kai/README.md)も更新します。

取り込むと決めたら、この検証用の作業ツリーで別ブランチを作り、内容を確認してコミットします。本流が先に進んでいれば、そのコミットを最新の本流から分けた統合用ブランチに移して再検証します。NP2kaiの版やパッチ番号が変わった場合は、`Patches/NP2kai` 側の差分と `Package.swift` の対象一覧を先に合わせ、`Scripts/patch-upstream` で再生成してから `--check` します。生成物だけを手で修正すると次の更新時に戻ってしまいます。

## 単独で取り込める修正

| `--component` | 上流パッチ番号 | 確認したい点 |
| --- | --- | --- |
| `simd-fixes` | 0050–0052、0094 | SIMDのメモリ転送、MMXのタグ、XMMのPMOVMSKBとPALIGNRの境界 |
| `ia32-fixes` | 0053–0055、0067、0088 | WAIT、16ビットのXLATとビット操作、BOUNDとENTER、レジスタの未使用領域 |
| `timer` | 0060 | 高分解能タイマーの復元後の発火時刻と位相 |
| `ram-page` | 0068 | 通常RAMの最終ページとテキストVRAMの境界 |
| `clock-products` | 0070 | 高い倍率でのシリアル、MIDI、タイムスタンプの積 |
| `audio-clock` | 0071 | サンプル数・BEEPの周期の丸め |
| `long-waits` | 0072 | ディスク交換など長い待ち時間 |
| `clock-range` | 0073 | 設定倍率の上限とゲストからの切り替え |
| `mxcsr` | 0074 | タスク切替後のSIMD状態の所有権 |
| `simd-fault` | 0077 | `#XM` のスタックと再開位置 |
| `egc-fill` | 0078 | EGCの塗りつぶしとラッチの一致。IA-32だけに `NP2A_EGC_FILL` を追加 |
| `ide-byte` | 0080 | 別名やTLB経由でも物理 `0457h` の既存の扱いを維持 |
| `pcmp` | 0083 | SSE4.2の文字列比較。`Scripts/test-rs-pcmp` で位置・マスク・フラグを確認 |
| `task` | 0084–0087 | I/O許可マップと仮想8086の割り込み、SMSW、286形式タスクへの切り替え |
| `system` | 0091–0092 | CR・DRの判定と古いCPUのテストレジスタ。一緒に移す診断用の配列は通常のメモリ変換には使いません。 |
| `sse41` | 0050、0093 | SSE4.1の読み書き幅、PTEST、ブレンド、差分。`simd-fixes` と同時指定しても0050は1回だけ適用 |
| `step` | 0095 | TFを設定した直後の停止位置とREP命令の残り回数。追加CPUを使う `core` では0096も入ります。 |
| `halt` | 0098 | 前置バイトを伴うHLTの復帰位置、待機中の書き換えと割り込み。TFの一般的な判定には `step` も併用 |
| `rep-pages` | 0099 | REP MOVS・STOS転送時の連続ページ検査。IA-32だけに `NP2A_REP_PAGES` を追加 |
| `x87` | 0100 | ゼロの正規化で起きる未定義シフトを修正。独立したbinary80演算とその試験を同梱 |
| `reset-tsc` | 0104 | IA-32のCPUリセット直後からRDTSCが増えることを確認。RSやAPICの導入は不要 |

各組には対応する上流差分・生成物・必要なビルド定義が入ります。`pcmp`、`sse41`、`system` のいずれかを選ぶと、選んだ組が使うヘッダーだけが [IA-32の移植用ファイル一覧](../port-contract.txt) に加わります。`Scripts/port-contract --check ia32` で確認できます。通常の `Scripts/export-core-patch` はRS専用の変更を含めません。RS固有の試験を本流に常設したい場合は `core` 側も確認してください。保存形式、例外処理や時間換算を変える修正では、既存の本流版で作った状態・実ソフトでの確認を追加してください。

### 公開版 .13 に x87 の修正を移す

`.13` には表の `rep-pages` までが入っています。新しい単独修正を移す際は、適用先の履歴を指定して差分を作ります。`main` が先に進んでいる場合も、検証したいコミットを `--base` に渡せます。指定先に同じ番号のパッチがある場合やNP2kaiの版が異なる場合は停止します。

```sh
trial=$(mktemp -d)
base=v0.86.104.260905.13
Scripts/export-rs --base "$base" --component x87 --output "$trial/x87.patch"
git worktree add --detach "$trial/NP2A" "$base"
(
    set -e
    cd "$trial/NP2A"
    git submodule update --init Vendor/NP2kai Vendor/ymfm-fix Vendor/NeiroKit
    git apply --check "$trial/x87.patch"
    git apply "$trial/x87.patch"
    Scripts/patch-upstream --check
    Scripts/test-rs-x87
    swift test -c release
)
```

従来のCPUで有効になるのは0100だけです。`x87_math.h` は単体試験から使えます。RSの命令デコードや三角関数の呼び出しを含む0101は `core` 側に分けました。[演算の仕組みと比較結果](x87.md)も参照してください。`--base` は移植用ヘッダーの追加を伴わない独立した修正用です。`core` や `--bundle` の基点は従来どおりです。

### .13 で時刻と新規ディスクも試す

インストーラ自身にPC-98の起動コードを書き込ませたい場合は、新規HDI・NHD作成時に起動セクタを空にできる差分を独立して移せます。既存のディスクには何もしません。`de00d67` のうち、RS用の書き出しスクリプトの変更を除きます。

```sh
trial=$(mktemp -d)
base=v0.86.104.260905.13
Scripts/export-rs --base "$base" --component x87 --component reset-tsc --output "$trial/cpu.patch"
git diff --binary --full-index de00d67^ de00d67 -- . ':!Scripts/export-rs' > "$trial/disk.patch"
git worktree add --detach "$trial/NP2A" "$base"
(
    set -e
    cd "$trial/NP2A"
    git submodule update --init Vendor/NP2kai Vendor/ymfm-fix Vendor/NeiroKit
    git apply --check "$trial/cpu.patch" "$trial/disk.patch"
    git apply "$trial/cpu.patch" "$trial/disk.patch"
    Scripts/patch-upstream --check
    Scripts/test-rs-x87
    swift test -c release
)
```

`main` の `a5b363c` のコピーに、この3つの変更を適用して確認しました。NeiroKitは適用先の版を使い、Swiftの269件、演算と変換の4,901,100件、設定表とコアAPIの照合に合格しました。別途、同じ本流のコピーで [RESETTSC](../../Tests/RS/reset-tsc.S) が0104の適用前に失敗し、適用後に成功することを確認しました。いずれの差分にもRSのCPU本体やWindowsのファイルは含まれません。

## 研究部分を単体で試す

| `--component` | 依存関係と試験 |
| --- | --- |
| `isa` | デコード、算術、フラグ、比較。`Scripts/test-rs-isa` |
| `host` | JITのメモリ管理、Hypervisor.framework、TSO。`Scripts/test-rs-host` と `Scripts/test-rs-ordering` |
| `jit` | `isa` と `host` を含みます。`Scripts/test-rs-translate`、`Scripts/test-rs-regions`、`Scripts/test-rs-simd` |
| `floating` | `jit` を含み、NP2kai内のSoftFloatを使います。`Scripts/test-rs-floating` |
| `apic` | 割り込み制御、MPテーブル、ワーカースレッド。`Scripts/test-rs-apic` と `Scripts/test-rs-workers` |
| `boost` | フレーム時間と演算量の調整。`Scripts/test-rs-boost` |

これらは実験用ソースと試験を切り出したものです。例えば `apic` だけではPC-98から追加CPUは見えません。複数CPUをマシンに接続するにはCPU状態・割り込み・タイマー・保存状態をまとめて扱う `core` が必要です。[Windows 2000の自動検出](windows2000.md)に使うAPICのバイト読み出し（0102）と、1 CPUでの任意のAPIC（0103）も `core` で有効になります。後者の設定を画面に表示するには `settings` も選びます。

## CPUと設定画面

上の手順で `--component settings` または `--component core` を選んだ作業ツリーで実行します。

```sh
NP2A_RS=0 swift test -c release --scratch-path .build/legacy
NP2A_RS=1 swift test -c release --scratch-path .build/with-rs
Scripts/check-settings-map
Scripts/test-rs-cpu
Scripts/test-rs-smp --states
Scripts/test-rs-display --cpus 4
Scripts/test-rs-helpers --cpus 2 --cpus 8
```

`Scripts/test-rs-*` は試験用にRSの有無を明示してビルドします。通常のSwiftPMビルドはオプトインです。実験ブランチ本体のデフォルトとは逆です。RSのC APIを使う呼出し側も同時に更新し、初期化前に機能フラグを確認します。PC-9801にRSのシンボルが混入していないか確認してください。

`--build core` と `--build settings` は書き出したソースだけで、Windowsの計測記録の照合処理を検査し、[CPU Labのx87用ディスク](README.md#cpu-labでx87を試す)を作成します。どちらにもWindowsのディスクは不要です。

`core` だけを基点に移した状態でも、[垂直同期の試験](timing.md#自分のディスクで調べる)と[命令表を呼ぶ回数の計測](tests.md#命令表を呼ぶ回数)を実行できます。上記の最後の2行は自作のディスクを生成します。手元では最後の行に `--disk-dir "$DISKS" --guest CPU-Lab --guest Linux98 --guest xv6` を付け、[用意したディスク](smp.md)のフォルダを指定しました。Xcode付属のPython 3.9で2・8 CPUの計24回を実行し、6条件の結果が[RS本体の同じ行](measurements/helpers.tsv)と一致しました。RSのアプリIDを必要とする画面試験は `full` にだけ入ります。

`settings` は本流のアプリ名を使います。`NP2A_RS=1 Scripts/build-mac` でコンパイルだけを試せます。通常の本流版のコンテナを使うため、別の設定で起動したいときは実験ブランチのアプリを使います。Hardened RuntimeでJITや仮想化を許可する場合には、必要に応じて `com.apple.security.cs.allow-jit` と `com.apple.security.hypervisor` を署名対象で検討します。部分移植はこれらの権限を自動追加しません。[権限なしの動作](host.md)も確認してください。

## 旧RSと比較するときの履歴

`full.patch` はファイル一式を復元できます。過去のCPUと比較する[演算試験](x87.md#再現方法と互換性の範囲)や[Windows上の計時](windows2000.md#ゲスト内の計算だけをmacで計時する)にはGitの履歴も使います。最終計測と同じ組み合わせを指定する場合は、旧RS `161632b` と新RS `63779cb` のツリーを参照します。履歴のないソース一式から試す場合は、別の場所に `NP2A-RS` をクローンし、そこから測定してください。

```sh
git clone --branch NP2A-RS https://github.com/shunnag/NP2A.git NP2A-RS-study
cd NP2A-RS-study
git submodule update --init Vendor/NP2kai Vendor/ymfm-fix Vendor/NeiroKit
git cat-file -e '161632b^{tree}'
git cat-file -e '63779cb^{tree}'
```

## 書き出しと検証の仕組み

```sh
Scripts/export-rs --bundle out/RS-patches
(cd out/RS-patches && shasum -a 256 -c SHA256SUMS)
Scripts/test-rs-export
Scripts/test-rs-export --combinations
Scripts/test-rs-export --build task --build ia32-fixes
Scripts/test-rs-export --build all
```

出力先は新しいディレクトリを指定します。作成した `README.txt` にパッチ数と内訳が載ります。移植試験では、このページの修正名とモジュール名が書き出しツールの選択肢に一致することも確認します。各パッチの先頭に基点と取り出し元のコミットIDが入ります。検証には別のGitインデックスとオブジェクト置き場を使い、作った差分を基点に再適用してツリーIDを照合します。`full` ではRS先端のツリーIDとも照合します。Gitの履歴、未コミットのファイル、サブモジュールの中身、検証用ディスク、アプリはパッチに入りません。

`--combinations` は、独立した修正と研究モジュールから2項目を選ぶすべての組、1項目だけを外す各組、全部を選んだ組を試します。各組み合わせを基点に適用し、変更ファイルの集合、個別の差分、重複する上流パッチの本数、取り込むヘッダーを検査します。例えば `simd-fixes` と `sse41` を選んでも0050は1本だけです。組み合わせ数と検査したファイル差分の総数は最後の行に出ます。ビルドする対象は `--build` で選びます。

[移植試験](../../Scripts/test-rs-export)は、ビルド対象を `--build pcmp` などの修正名、`isolated`（独立した修正を1組ずつ）、`fixes`（修正一式）、`modules`（各モジュールと一式）、`core`、`settings` から選べます。`all` はこの5群をまとめて検証します。複数の項目を選んで移すときは、実際に使う組み合わせでもビルドしてください。`full` はツリー一致を確認し、RSブランチで[通常のアプリ検証](tests.md)を行います。
