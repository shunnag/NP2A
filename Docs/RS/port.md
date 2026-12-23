# RSから本流へ移す

[操作](README.md) · [ビルド16の結果](build16.md) · [コア](core.md) · [測定結果](results.md) · [試験](tests.md) · [上流へのパッチ一覧](../../Patches/NP2kai/README.md)

基点は[NP2A 0.86.104.260905.16](https://github.com/shunnag/NP2A/releases/tag/v0.86.104.260905.16) の `a8e6414dad714412e35fa638d8dd48d11ce7db3d` です。RSの統合コミットの第1親がこのリリース、第2親が[移行前のRS](https://github.com/shunnag/NP2A/tree/dd450a655244584750fa03c1caafbac46006df48)です。双方の履歴を保ち、リリースとの差分だけを取り出せます。

依存関係はビルド16と同じNP2kai `5939e0c`、NeiroKit 0.34.0、ymfm-fix `7c4ea3a` です。[x87の丸めと境界試験](../ja/x87.md#丸めの範囲)、シームレスマウス、PCI・Cirrusの保存と復元、画面出力、IDE初期化、[早送りと音声の再開](windows2000-performance.md#早送りと音声)はすでに本流に入っています。ビルド15向けの `x87`、`devices`、`playback`、`desktop` は[当時のブランチ](https://github.com/shunnag/NP2A/blob/dd450a655244584750fa03c1caafbac46006df48/Docs/RS/port.md)に残しました。

## どれを選ぶか

| 目的 | 一式のファイル名 | 取り込まれる範囲 |
| --- | --- | --- |
| 研究部分を試す | `modules.patch` | 単体試験付きの研究モジュール。通常のアプリの動作・ビルドは変わりません。 |
| 本流でPCIの修正だけ試す | `pci.patch` | 同型機器の検索、Type 00hヘッダー、ファンクションの選択とレジスタ書き込みの修正。検証用のビルド手順と回帰試験を含みます。RSや実験用のカードには依存しません。 |
| 早送りの最後の画面を確実に表示する | `frames.patch` | PC-9801・PC-9821共通の描画処理と回帰試験。RS、PCIの変更は含みません。 |
| Cirrusのカーソル移動時の負荷を下げる | `cirrus.patch` | 共通の画面変換と実デバイスの回帰試験。CPU、PCI、ドライバはそのままです。 |
| SSEの転送とMMX・SSE2のシフトを直す | `sse.patch` | 共通のIA-32命令と単体試験。RSやWindowsのディスクは不要です。 |
| PITの期限を早めたときの時刻の逆行を直す | `clock.patch` | 従来のIA-32のRDTSCとPC-9821用の起動セクタ試験。 |
| ライブラリでRSを試す | `core.patch` | RSとマシン側の変更、C API、Swift側の対応、試験。既定は従来のCPUです。 |
| 設定画面も含める | `settings.patch` | `core` に実行方式・CPU数などの画面とヘルプを追加。アプリ名・設定場所・署名・自動更新は本流のままです。 |
| 実験機全体を再現する | `full.patch` | 版番号、アプリ名、別の設定場所、署名設定、資料を含むRSブランチのファイルツリーそのもの。自動更新・リリースは停止します。 |

[書き出しツール](../../Scripts/export-rs)はコミット済みの `HEAD` を対象にします。各パッチは同じ基点から適用します。複数の項目を取り込む場合は `--component` を繰り返して1本にまとめます。`core` は研究モジュールを含み、`settings` は `core` を含みます。

`core` と `settings` には、手元の計測ログを読む `Scripts/report-rs` を含めます。測定表の原本、画像、それらを使う `Scripts/report-rs-fpu` と `Scripts/check-rs-win2000-samples` はRSブランチか `full` で使えます。RSを有効にするときは [isolation.S](../../Sources/NP2Core/rs/isolation.S) も一緒に取り込んでください。Releaseでのリンク時最適化をPC-9821の内部で完結させるために必要です。

[0118](../../Patches/NP2kai/0118-perf-cirrus-packed.patch) はCirrusの通常の画素に収まる16・32ビット書き込みをまとめて処理します。RSのCPUには依存しません。NP21/Wで使う場合は[別の差分と境界試験](../../Patches/NP21W/README.md#cirrusの画素書き込みの判定をまとめる)があります。

[0119](../../Patches/NP2kai/0119-rs-xe10-copy.patch) と [0120](../../Patches/NP2kai/0120-rs-xe10-dtlb.patch) は、RSのデータTLBを使ってRAMからXe10への転送をまとめます。片方のCPUが待機中に他方の転送を続ける処理もRSの実行順に依存します。これらは`core`・`settings`・`full`に含め、`devices`と`desktop`には含めません。[画素と実行順を照合した結果](windows2000-performance.md#xe10の画素転送と2-cpu)には、0118からの改善も含まれます。

**IDEの動作変更**　[0117](../../Patches/NP2kai/0117-ide-init.patch) はNP21/W rev108β7と同じ初期値を使います。メディアのないCDドライブを先頭にしたとき、コントローラ初期化 `8300h` の戻り値が変わります。ドライブ別の検出 `8400h` は従来どおりです。[確認方法と結果](windows2000-performance.md#ide初期化と本流との比較)もご覧ください。

RS専用の0107と0112〜0116は `core` に含めました。Windows 2000用のNPDISP、npstor、NPCLIP、NPJOY、読み取り専用のHostdrvを接続します。`settings` を選ぶと入力・表示・ドライブ・共有ドライブなどの設定、Mac側の権限と明示的なテキストの受け渡しも利用できます。ドライバは[個別に用意](windows2000-desktop.md)します。NP21/W rev108β7用には[保存状態、NTディレクトリ、NPDISP、Cirrus用の独立した差分](../../Patches/NP21W/README.md)を用意しました。

[Windows 2000のコマンドライン起動](windows2000-desktop.md#コマンドラインから起動する)はアプリの起動処理とファイルのアクセス権を扱います。`full`だけに含め、本流の起動処理と自動更新を保つ部分移植からは外しています。過去のCPUやデバイスと比較する `--baseline` には該当するコミットの履歴が必要です。

```sh
Scripts/test-rs-export --build core
Scripts/test-rs-export --build settings
```

### 画面転送を取り出す場合

[0125](../../Patches/NP2kai/0125-rs-nd2-movsd.patch) はRSの文字列命令とNPDISPの線形フレームバッファの両方を使います。`core`、`settings`、`full` の各差分はこの経路を含みます。[転送の条件](windows2000-nd2.md#公開版ドライバを使ったまま画面転送を軽くする)と[ページ単位の比較試験](../../Tests/RS/ND2/span.inc)も確認してください。`nd2` 単体はCPUを組み込まずに表示側の処理だけを試せます。

[0128](../../Patches/NP2kai/0128-rs-voodoo2-movsd.patch) も `core`、`settings`、`full` に含めます。RSの `REP MOVSD` と[仮想Voodoo2のPCI書き込み](../../Sources/NP2Core/rs/voodoo2/upload.h)を一緒に試す変更です。通常のMMIOやほかの機器にこの転送方法を適用しないでください。[クロックと両カードを照合する試験](../../Tests/RS/Voodoo2/upload-live.inc)は `full` に含めます。

[RS2Dの試作](windows2000-rs2d.md)と[Voodoo2の検証環境](voodoo2.md)は `full` で再現できます。`core` と `settings` は仮想Voodoo2本体とMetalを含みます。ゲストのRS3D・RSV2、試験用コアの計測、RS2D、[Direct3D 7 HAL](windows2000-xpdm.md)、[Direct3D 8 HALとT&L](windows2000-dx8.md)、[PC/AT用DOSソフトのGlide試験](glide-at.md)は `full` だけに含めます。[NP21/W用の提案](../../Patches/NP21W/README.md)は対象の上流ソースと検証方法が異なります。

## まず小さな変更を試す

Windows 2000を使わずに本流で評価しやすいのは、同型カードを区別する [PCI BIOSと構成ヘッダー](windows2000-pci.md)、早送り終了時の最終画面、[Cirrusのカーソル再描画](windows2000-performance.md)です。`pci`、`frames`、`cirrus` は単独で試せます。NP21/W向けには[同じPCI問題とNTマウス、専用ディスプレイの個別パッチ](../../Patches/NP21W/README.md)があります。

専用ディスプレイは `nd2` の単体試験から始め、[Windowsの画素との比較](windows2000-nd2.md)を行います。ホイールは [0122](../../Patches/NP2kai/0122-rs-seamless-wheel.patch) と [0124](../../Patches/NP2kai/0124-rs-wheel-latency.patch) に加え、Macの入力処理と[ゲストのフィルタ](windows2000-wheel.md)が必要です。PC-9801や従来のシームレスマウスの操作を変えずに一組ずつ評価できます。[Voodoo2の実験](voodoo2.md)は `pci` に含まれません。

PCIだけを移す場合は次の2つをRSのクローンで実行します。[0121](../../Patches/NP2kai/0121-pci-find.patch) は同じIDの2台目を区別し、[0123](../../Patches/NP2kai/0123-pci-header.patch) は割り込み設定の位置を直します。0123には両コアのヘッダー検索順と検査スクリプトも必要です。[0127](../../Patches/NP2kai/0127-pci-function.patch) は未実装のファンクションへの応答を止め、PCI BIOSとポートI/Oで同じレジスタ保護と書き込み通知を使います。ゲストに見えるPCI設定が変わるため、PCI機器を使う環境ではコールドブートで試してください。

```sh
Scripts/test-rs-export --build pci
Scripts/export-rs --component pci --output /tmp/np2a-pci.patch
Scripts/test-rs-export --build frames
Scripts/export-rs --component frames --output /tmp/np2a-frames.patch
Scripts/test-rs-export --build sse
Scripts/test-rs-export --build clock
Scripts/export-rs --component sse --output /tmp/np2a-sse.patch
Scripts/test-rs-export --build cirrus
Scripts/export-rs --component cirrus --output /tmp/np2a-cirrus.patch
```

`sse` は [0129](../../Patches/NP2kai/0129-ia32-sse-alias.patch) の `UNPCKLPS` と `SHUFPD`、[0130](../../Patches/NP2kai/0130-ia32-movss.patch) の `MOVSS`、[0131](../../Patches/NP2kai/0131-ia32-packed-shift.patch) のMMX・SSE2シフトを修正します。本流への適用後は `Scripts/test-core-sse`、RSと組み合わせた場合は `Scripts/test-rs-cpu --case MEDIA --case MEDIAPAGES --case SHIFTS` と同じコマンドの `--reference` 付きでも試せます。NP21/W向けの[並べ替えと転送](../../Patches/NP21W/README.md#同一レジスタの並べ替え)と[シフト](../../Patches/NP21W/README.md#パック整数のシフト)も同じ入力を使います。

`clock` は [0132](../../Patches/NP2kai/0132-ia32-pit-tsc.patch) と[起動セクタ試験](../../Tests/CoreBench/pit-interval.S)を移します。従来のIA-32でPITを書き換えた直後の `RDTSC` が、次の割り込み期限までの短縮分を二重に数えていました。2.4576 MHz、8倍のビルド16で時刻が164,265カウント逆行し、`CONSTTSC` を変えても再現しました。修正後は実行区間の終了時と同じ計算で仮加算分を精算します。周波数・経過時間の倍率は変えていません。RS独自の時刻読み出しは修正前にもこの試験を通ります。

`Scripts/test-core-clocks` はPITチャネル0に16を設定し、書き込み直後と512回のループ後を64組比較します。2種類の基準クロック、8倍と32倍、両方の `CONSTTSC` を試します。単独のパッチから確認するには `Scripts/test-rs-export --build clock` を使います。

`core` と `settings` は `pci`、`frames`、`cirrus`、`sse`、`clock` を省きます。Voodoo2をWindowsで評価するときは機器の重複検出を防ぐために `--component settings --component pci` を指定します。一緒に使う場合は `--component pci --component frames --component cirrus --component settings` のようにまとめます。NP21/Wのソースに適用する場合は、[専用の差分と試験](../../Patches/NP21W/README.md)を使ってください。

`cirrus` ではVRAMが変化していない行に限り、移動前のカーソルがあった画素だけを戻し、現在のカーソルを描きます。[描画結果の照合と計時](experiments/cirrus-cursor.md)はRS側で実行できます。

`frames` の対象は、早送りで画面の取り込みを8ミリ秒ごとに間引く間、最後の更新を取りこぼす場合です。コアの画面を読むと変更フラグが消えます。間引いたときは未反映という情報だけを残し、次の転送時、通常速度への復帰時、一時停止・指定フレームへの到達時に最新の画面を取得します。画面サイズの変更はすぐに反映し、更新がない限り再転送しません。試験では連続する更新の直後に静止する場合と、8ミリ秒が経過する前に早送りを終える場合を扱います。

RSのクローンで、デコーダと割り込み制御を一緒に取り出す例です。Git履歴を浅く取得した場合は先に基点までの履歴を取得してください。検証用の作業ツリーだけを変更します。

```sh
git status --short
base=v0.86.104.260905.16
git merge-base --is-ancestor "$base" HEAD
trial=$(mktemp -d)
Scripts/export-rs --component isa --component apic --output "$trial/cpu.patch"
git worktree add --detach "$trial/NP2A" "$base"
(
    set -e
    cd "$trial/NP2A"
    git apply --check --index --whitespace=nowarn "$trial/cpu.patch"
    git apply --index --whitespace=nowarn "$trial/cpu.patch"
    git diff --cached --stat
    git submodule update --init Vendor/NP2kai Vendor/ymfm-fix Vendor/NeiroKit
    Scripts/test-rs-isa
    Scripts/test-rs-apic
    Scripts/test-rs-workers
)
```

`--whitespace=nowarn` は上流のCRLFと元の字下げを保持します。適用時の競合はエラーです。本流に移すときは検証用の作業ツリーでブランチを作り、差分を確認してコミットします。本流が進んでいる場合はそのコミットを最新の本流から分けた統合用ブランチに移し、改めて検証します。

## 研究部分を単体で試す

| `--component` | 依存関係と試験 |
| --- | --- |
| `isa` | デコード、算術、フラグ、比較。`Scripts/test-rs-isa` |
| `host` | JITのメモリ管理、Hypervisor.framework、TSO。`Scripts/test-rs-host` と `Scripts/test-rs-ordering` |
| `jit` | `isa` と `host` を含みます。`Scripts/test-rs-translate`、`Scripts/test-rs-regions`、`Scripts/test-rs-simd` |
| `floating` | `jit` を含み、NP2kai内のSoftFloatを使います。`Scripts/test-rs-floating` |
| `apic` | 割り込み制御、MPテーブル、ワーカースレッド。`Scripts/test-rs-apic` と `Scripts/test-rs-workers` |
| `boost` | フレーム時間と演算量の調整。`Scripts/test-rs-boost` |
| `nd2` | Windows 2000用NPDISPのレジスタ、32ビット画面、画像転送、[文字、線、色の合成とポインタ](windows2000-nd2.md)。ページ変換はコールバックです。単体試験は `Scripts/test-rs-nd2 --sanitize`。MacやWindows、ドライバへの依存はありません。 |
| `clip` | Windows 2000用NPCLIPのUTF-16転送。OSのクリップボードを使わずに `Scripts/test-rs-clip --sanitize` で試せます。 |

これらは実験用ソースと試験を切り出したものです。例えば `apic` だけではPC-98から追加CPUは見えません。複数CPUをマシンに接続するにはCPU状態・割り込み・タイマー・保存状態をまとめて扱う `core` が必要です。[Windows 2000の自動検出](windows2000.md)に使うAPICのバイト読み出し（0102）と、1 CPUでの任意のAPIC（0103）も `core` で有効になります。設定画面も必要なら `settings` を選びます。

## CPUと設定画面

PC-9821の初期設定と復元先は、移植する範囲で分けています。

- RSアプリと `settings`（`NP2A_RS=1`）は、`CoreCatalog.appDefaults` を各画面の復元先にします。初回起動とWindows 2000の構成確認も同じ `RSWindows2000` を使います。設定ファイルにPC-9821のセクションがあれば、1 CPUの指定も未指定の項目も上書きしません。
- `core` 単独、本流のビルド、PC-9801、比較測定用のコアでは従来の値を使います。コアの初期値や読み込み途中のINIの補完には `CoreCatalog.defaults` を使い、アプリの初期設定と区別します。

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

`Scripts/test-rs-*` は試験用にRSの有無を明示してビルドします。部分移植では `NP2A_RS=1` のときだけRSが有効になります。実験ブランチ本体は既定で有効です。RSのC APIを使う呼出し側も同時に更新し、初期化前に機能フラグを確認します。PC-9801にRSのシンボルが混入していないか確認してください。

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
Scripts/export-rs --bundle out/RS-patches-16
(cd out/RS-patches-16 && shasum -a 256 -c SHA256SUMS)
Scripts/test-rs-export --combinations
Scripts/test-rs-export --build modules
Scripts/test-rs-export --build core --build settings
Scripts/test-rs-release --all-cores
```

- `--bundle` は新しいディレクトリに17本の差分（研究モジュール8本、PCI・画面更新・Cirrus・SSE・時計の単独修正5本、一式4本）と、説明、SHA-256を保存します。既存の出力を上書きしません。
- [書き出し](../../Scripts/export-rs)には一時インデックスと一時オブジェクト領域を使用します。生成したパッチを基点に再適用し、GitのツリーIDを照合します。`full` は画像や実行権限を含めてRSのコミットと同じツリーであることも確認します。
- PCIとRSの分離時には、`Package.swift` の `patchedSources` をファイル名の集合として扱います。0123のPCIヘッダーと0124のマウスが隣り合うため、行ごとのマージではコア単独の書き出しで競合しました。現在はこの一覧だけを元のコミットと同じ状態にしてから差分を適用し、対象外の項目を戻します。再適用した一覧を実際のファイルと照合し、単独、併用のどちらでもマウス、割り込み制御、PCIの項目が過不足なく選ばれているか検査します。
- [移植試験](../../Scripts/test-rs-export)の `--combinations` は8モジュールの全255通りでファイルごとの差分を照合し、本流のパッチや共通化した演算ヘッダーが変わっていないことも確かめます。`--build all` は8つの単体と一式を試し、`core` と `settings` の各々をRS無効・有効の両方でビルドしてテストします。`settings` のMacアプリは起動しません。
- [公開版との比較](tests.md#公開版と直接比較する)にはリリース時のテストプログラム、ディスク、依存関係を使います。`Scripts/export-core-patch` はNP2kai単体向けなので、RSのフックを除外します。

次のリリースを基点にするときは、旧RSの先端を保ったまま新しいタグから統合し、`Scripts/export-rs` の `BASE` と `VERSION` を更新します。本流で採用済みの処理を重ねず、NP2kaiのパッチからソースを再生成し、上の検証をやり直します。
