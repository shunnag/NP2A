# RSから本流へ移す

[操作](README.md) · [ビルド24の結果](build24.md) · [コア](core.md) · [測定結果](results.md) · [試験](tests.md) · [上流へのパッチ一覧](../../Patches/NP2kai/README.md)

基点は [NP2A 0.86.104.260905.24](https://github.com/shunnag/NP2A/releases/tag/v0.86.104.260905.24) の `ca946a285c21d0570fa1d1f56593d7fb9bb7c7c5` です。統合コミットの第1親がこのリリース、第2親が[移行前のRS](https://github.com/shunnag/NP2A/commit/30c6439539e11ee89421a4b18a1e862adb909e7b)（`30c64395`）です。

ビルド24と RS の依存先は NP2kai `5939e0c`、NeiroKit 0.52.0、ymfm-fix `5d523b0` です。
ビルド24には [80286 のセグメント末尾](../upstream-reports/20-i286-segment-end.md)や [x87](../upstream-reports/22-x87-instructions.md)、[固定ディスク](../upstream-reports/26-fixed-disk.md)、[GDC の図形](../upstream-reports/24-gdc-figures.md)・[テキスト](../upstream-reports/30-attribute-scanout.md)の修正が入っています。
RS では [0126](../../Patches/NP2kai/0126-rs-voodoo2.md) で Voodoo2 を接続し、[9001](../../Patches/NP2kai/9001-rs-voodoo2-retrace.md) で同期信号を渡します。共通の [0163](../../Patches/NP2kai/0163-gdc-vsync-pulse.md) は公開版と同じです。ビルド22用の差分は[移行前の版](https://github.com/shunnag/NP2A/blob/30c6439539e11ee89421a4b18a1e862adb909e7b/Docs/RS/port.md)で再現できます。

[9002](../../Patches/NP2kai/9002-rs-x87-status.md) は [0183](../../Patches/NP2kai/0183-ia32-x87-compare-flags.md) の比較と [0188](../../Patches/NP2kai/0188-ia32-x87-store-rounding.md) までの保存処理を RS から呼び出すための差分です。移植先に独自のメモリアクセス経路がなければ、通常の変換には共通パッチだけを使えます。

[パッチ一覧](../../Patches/NP2kai/README.md#パッチ一覧)の「解説」から各変更の効果と試し方を確認できます。RS 固有のパッチを追加するときも[共通の書式](../../Patches/NP2kai/README.md#解説の書式)を使います。
`Scripts/test-rs-export` は本流のパッチと解説に意図しない変更がないか、RS の差分と解説が一緒に移植されるかを検査します。

## どれを選ぶか

[RS-Mix](windows2000-mix.md) は RS の表示用レジスタに追加したオプション音源です。
ホストのレジスタと再生処理、Windows 2000 用のソース、ビルド手順を
`core`、`settings`、`full` にまとめています。Mate-X PCMの再生と割り込みの修正は基点で利用できます。

| 目的 | 一式のファイル名 | 取り込まれる範囲 |
| --- | --- | --- |
| 研究部分を試す | `modules.patch` | 単体試験付きの研究モジュール。通常のアプリの動作・ビルドは変わりません。 |
| ライブラリでRSを試す | `core.patch` | RSとマシン側の変更、C API、Swift側の対応、試験。既定は従来のCPUです。 |
| 設定画面も含める | `settings.patch` | `core` に実行方式・CPU数などの画面とヘルプを追加。アプリ名・設定場所・署名・自動更新は本流のままです。 |
| 実験機全体を再現する | `full.patch` | 版番号、アプリ名、別の設定場所、署名設定、資料を含むRSブランチのファイルツリーそのもの。自動更新・リリースは停止します。 |

[書き出しツール](../../Scripts/export-rs)はコミット済みの `HEAD` を対象にします。各パッチは同じ基点から適用します。複数の項目を取り込む場合は `--component` を繰り返して1本にまとめます。`core` は研究モジュールを含み、`settings` は `core` を含みます。

ビルド18の例外再開処理には [0138](../../Patches/NP2kai/0138-ia32-resume-flag.patch) と
[0139](../../Patches/NP2kai/0139-ia32-resume-compare.patch) を使います。NP21/W rev108β8 と
[Intel SDM Vol. 3B の 19.3.1.1 節](https://cdrdv2-public.intel.com/843857/253669-sdm-vol-3b-dec-24.pdf#page=153)
を参照し、フォルトや REP 途中の割り込みで保存する RF と、最後の反復やソフトウェア割り込みでの RF を区別しました。
`Scripts/test-core-clocks` が [保護モードの起動ディスク](../../Tests/CoreBench/resume.S) を 2 通り組み立て、
例外で保存した EFLAGS、再開先、実際にタイマーが割り込んだときの処理を調べます。

SYSENTER と SYSEXIT の修正は [0140](../../Patches/NP2kai/0140-ia32-sysenter.patch) です。
NP21/W rev108β7 と [Intel SDM Vol. 2B](https://www.intel.com/content/dam/www/public/us/en/documents/manuals/64-ia-32-architectures-software-developer-vol-2b-manual.pdf#page=673)
を参照しました。[起動試験](../../Tests/CoreBench/sep.S)は仮想8086モードを含む呼び出し元から
32 ビットのスタックへ切り替え、復帰後のセレクター、例外の原因と保存位置を確認します。

命令の実行前に停止する処理は [0143](../../Patches/NP2kai/0143-ia32-exec-break.patch) です。
NP21/W rev108β8 と [Intel SDM Vol. 3B §19.3.1.1](https://cdrdv2-public.intel.com/843857/253669-sdm-vol-3b-dec-24.pdf#page=153)
を参照しました。[起動試験](../../Tests/CoreBench/exec-break.S)では CS のベースを変え、
同じ命令を 2 箇所で指定したときの DR6、退避された EIP と再開フラグ、スタックセグメントの
読み込み直後と STI 直後の違いを確認します。長い REP、タスク切り替え、再開直後の
シングルステップも検査します。データと I/O へのアクセスによる停止は対象外です。

`core` と `settings` では [0145](../../Patches/NP2kai/0145-rs-exec-break.patch) と
RS の実行ループの変更も適用します。[複数 CPU の試験](../../Tests/RS/smp-trace.inc)は
共通の 8 命令のうち各 CPU に異なる 1 命令を指定し、1 回ずつ停止してから REP の
各反復を追跡します。

`core` と `settings` には、手元の計測ログを読む `Scripts/report-rs` を含めます。測定表の原本、画像、それらを使う `Scripts/report-rs-fpu` と `Scripts/check-rs-win2000-samples` はRSブランチか `full` で使えます。RSを有効にするときは [isolation.S](../../Sources/NP2Core/rs/isolation.S) も一緒に取り込んでください。Releaseでのリンク時最適化をPC-9821の内部で完結させるために必要です。

[0118](../../Patches/NP2kai/0118-perf-cirrus-packed.patch) はCirrusの通常の画素に収まる16・32ビット書き込みをまとめて処理します。RSのCPUには依存しません。NP21/Wで使う場合は[別の差分と境界試験](../../Patches/NP21W/README.md#cirrusの画素書き込みの判定をまとめる)があります。

[0119](../../Patches/NP2kai/0119-rs-xe10-copy.patch) と [0120](../../Patches/NP2kai/0120-rs-xe10-dtlb.patch) は、RSのデータTLBを使ってRAMからXe10への転送をまとめます。片方のCPUが待機中に他方の転送を続ける処理もRSの実行順に依存します。これらは`core`・`settings`・`full`に含め、`devices`と`desktop`には含めません。[画素と実行順を照合した結果](windows2000-performance.md#xe10の画素転送と2-cpu)には、0118からの改善も含まれます。

**IDEの動作変更**　[0117](../../Patches/NP2kai/0117-ide-init.patch) はNP21/W rev108β7と同じ初期値を使います。メディアのないCDドライブを先頭にしたとき、コントローラ初期化 `8300h` の戻り値が変わります。ドライブ別の検出 `8400h` は従来どおりです。[確認方法と結果](windows2000-performance.md#ide初期化と本流との比較)もご覧ください。

RS専用の0107と0112〜0116は `core` に含めました。Windows 2000用のNPDISP、npstor、NPCLIP、NPJOY、読み取り専用のHostdrvを接続します。`settings` を選ぶと入力・表示・ドライブ・共有ドライブなどの設定、Mac側の権限と明示的なテキストの受け渡しも利用できます。ドライバは[個別に用意](windows2000-desktop.md)します。

NP21/W rev108β8 と β7 には[保存状態、NT ディレクトリ、NPDISP、Cirrus などの提案用パッチ](../../Patches/NP21W/README.md)を用意しました。
本体に同梱されたソース ZIP の名前が同じため、ハッシュで版を識別してください。
Windows 2000 のドライバについては [NPDISP 0.4 の対応範囲](windows2000-nd2.md)と
[86 音源用 WDM 0.7 の導入と終了時間の測定](windows2000-desktop.md)を参照してください。

[Windows 2000のコマンドライン起動](windows2000-desktop.md#コマンドラインから起動する)はアプリの起動処理とファイルのアクセス権を扱います。`full`だけに含め、本流の起動処理と自動更新を保つ部分移植からは外しています。過去のCPUやデバイスと比較する `--baseline` には該当するコミットの履歴が必要です。

```sh
Scripts/test-rs-export --build core
Scripts/test-rs-export --build settings
```

### 画面転送を取り出す場合

[0125](../../Patches/NP2kai/0125-rs-nd2-movsd.patch) はRSの文字列命令とNPDISPの線形フレームバッファの両方を使います。`core`、`settings`、`full` の各差分はこの経路を含みます。[転送の条件](windows2000-nd2.md#公開版ドライバを使ったまま画面転送を軽くする)と[ページ単位の比較試験](../../Tests/RS/ND2/span.inc)も確認してください。`nd2` 単体はCPUを組み込まずに表示側の処理だけを試せます。

[0128](../../Patches/NP2kai/0128-rs-voodoo2-movsd.patch) も `core`、`settings`、`full` に含めます。RSの `REP MOVSD` と[仮想Voodoo2のPCI書き込み](../../Sources/NP2Core/rs/voodoo2/upload.h)を一緒に試す変更です。通常のMMIOやほかの機器にこの転送方法を適用しないでください。[クロックと両カードを照合する試験](../../Tests/RS/Voodoo2/upload-live.inc)は `full` に含めます。

[RS2Dの試作](windows2000-rs2d.md)と[Voodoo2の検証環境](voodoo2.md)は `full` で再現できます。`core` と `settings` は仮想Voodoo2本体とMetalを含みます。ゲストのRS3D・RSV2、試験用コアの計測、RS2D、[Direct3D 7 HAL](windows2000-xpdm.md)、[Direct3D 8 HALとT&L](windows2000-dx8.md)、[PC/AT用DOSソフトのGlide試験](glide-at.md)は `full` だけに含めます。[NP21/W用の提案](../../Patches/NP21W/README.md)は対象の上流ソースと検証方法が異なります。

## ビルド17から共有している修正を確かめる

[PCI BIOSと構成ヘッダー](windows2000-pci.md)は [0121](../../Patches/NP2kai/0121-pci-find.patch) で同じIDの2台目を区別し、[0123](../../Patches/NP2kai/0123-pci-header.patch) で割り込み情報の位置を修正しています。[0127](../../Patches/NP2kai/0127-pci-function.patch) は未実装のファンクションへの応答を止め、PCI BIOSからも機器の書き込み制限と通知を使います。

専用ディスプレイは `nd2` の単体試験から始め、[Windowsの画素との比較](windows2000-nd2.md)を行います。ホイールは [0122](../../Patches/NP2kai/0122-rs-seamless-wheel.patch) と [0124](../../Patches/NP2kai/0124-rs-wheel-latency.patch) に加え、Macの入力処理と[ゲストのフィルタ](windows2000-wheel.md)が必要です。PC-9801や従来のシームレスマウスの操作を変えずに一組ずつ評価できます。

両ブランチで次の試験を利用できます。最後のコマンドは比較用にビルド16のGit履歴が必要です。

```sh
Scripts/test-core-devices
Scripts/test-core-sse
Scripts/test-core-clocks
swift test -c release --filter FramePublisherTests
Scripts/benchmark-cirrus-scanout --asan
```

[0129](../../Patches/NP2kai/0129-ia32-sse-alias.patch) の `UNPCKLPS` と `SHUFPD`、[0130](../../Patches/NP2kai/0130-ia32-movss.patch) の `MOVSS`、[0131](../../Patches/NP2kai/0131-ia32-packed-shift.patch) のMMX・SSE2シフトを検査します。RSでは `Scripts/test-rs-cpu --case MEDIA --case MEDIAPAGES --case SHIFTS` と同じコマンドの `--reference` 付きでも試せます。NP21/W向けの[並べ替えと転送](../../Patches/NP21W/README.md#同一レジスタの並べ替え)と[シフト](../../Patches/NP21W/README.md#パック整数のシフト)も同じ入力を使います。

[0132](../../Patches/NP2kai/0132-ia32-pit-tsc.patch) は[起動セクタ試験](../../Tests/CoreBench/pit-interval.S)と一緒に本流に入りました。従来のIA-32でPITを書き換えた直後の `RDTSC` が、次の割り込み期限までの短縮分を二重に数えていました。2.4576 MHz、8倍のビルド16で時刻が164,265カウント逆行し、`CONSTTSC` を変えても再現しました。修正後は実行区間の終了時と同じ計算で仮加算分を精算します。周波数・経過時間の倍率は変えていません。RS独自の時刻読み出しは修正前にもこの試験を通ります。

`Scripts/test-core-clocks` はPITチャネル0に16を設定し、書き込み直後と512回のループ後を64組比較します。2種類の基準クロック、8倍と32倍、両方の `CONSTTSC` を試します。

CirrusではVRAMが変化していない行に限り、移動前のカーソルがあった画素だけを戻し、現在のカーソルを描きます。[描画結果の照合と計時](experiments/cirrus-cursor.md)は両ブランチで実行できます。

画面更新の回帰試験では、早送りで画面の取り込みを8ミリ秒ごとに間引く間、最後の更新を取りこぼす場合を扱います。コアの画面を読むと変更フラグが消えます。間引いたときは未反映という情報だけを残し、次の転送時、通常速度への復帰時、一時停止・指定フレームへの到達時に最新の画面を取得します。画面サイズの変更はすぐに反映し、更新がない限り再転送しません。試験では連続する更新の直後に静止する場合と、8ミリ秒が経過する前に早送りを終える場合を扱います。

RSのクローンで、デコーダと割り込み制御を一緒に取り出す例です。Git履歴を浅く取得した場合は先に基点までの履歴を取得してください。検証用の作業ツリーだけを変更します。

```sh
git status --short
base=v0.86.104.260905.24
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
| `nd2` | Windows 2000用NPDISPのレジスタ、32ビット画面、画像転送、[文字、線、色の合成とポインタ](windows2000-nd2.md)。ページ変換はコールバックです。画像転送用の共通ヘッダーと `apic` でも使う補助スレッドを同梱します。[大きな DIB](windows2000-nd2.md#大きな-dib-を-4-分割して転送する) は `Scripts/test-rs-nd2 --benchmark-upload-jobs` で比較できます。単体試験は `Scripts/test-rs-nd2 --sanitize`、書き出した差分からのビルドは `Scripts/test-rs-export --build nd2` です。Windows の導入やドライバは不要です。 |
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

## ビルド18で共有するデバイスの修正を確かめる

### WSSのPCM再生

[0135](../../Patches/NP2kai/0135-wss-play-count.patch) と [0136](../../Patches/NP2kai/0136-wss-interpolate.patch) は両コアで共通です。
再生カウントと割り込みの扱いは [CS4231Aの仕様書](https://www.dosdays.co.uk/media/crystal/CS4231A_datasheet.pdf#page=27) に合わせました。
`Scripts/test-core-devices` でDMAとPIOの完了位置、割り込みのマスクと解除、PCMの補間と高音量時の出力を確認できます。

### CD-ROMの読み取り

[0137](../../Patches/NP2kai/0137-atapi-read-cd.patch)、[0141](../../Patches/NP2kai/0141-atapi-cd-parity.patch)を合成イメージで検査します。[MMC-3のREAD CD](https://dropje.13thmonkey.org/13thmonkey.org/documentation/SCSI/mmc3r10g.pdf#page=192)と[NP21/W rev108β8](https://simk98.github.io/np21w/version.html)を参照しました。Mode 1でユーザーデータの先頭を8バイト飛ばす問題と、2セクタ目で選択フィールドが失われる問題を修正しました。読み取りに失敗したときはゲストにエラーを返します。2048バイト単位のISOからは記録されているユーザーデータを読みます。ヘッダや訂正符号は補いません。

`Scripts/test-core-devices` はデータと音声のトラックを含むCUE、2352バイト単位の生イメージ、2048バイト単位のISOを一時的に作り、先頭から末尾までのバイト列、DRQ、次のセクタ、EDC と P・Q の異常、読み出し中の取り出しを確認します。C2ポインタやサブチャネルは扱いません。

`USECDECC` が有効なとき、READ CD と READ CD MSF で読み取った Mode 1 と XA Form 1 の
EDC と P・Q パリティを検査します。[ECMA-130 付録 A](https://ecma-international.org/wp-content/uploads/ECMA-130_2nd_edition_june_1996.pdf#page=35)
の検査行列を使い、Q には記録された P も含めます。XA Form 1 ではアドレスとモードの 4 バイトを
検査時だけ 0 として扱います。エラー時はそのセクタを渡さず `MEDIUM ERROR / 11h` を返します。
訂正やディスクへの書き戻しは行いません。検査を切った場合の生データと音声の転送は従来通りです。
試験ではデータが正しくても P か Q だけが壊れた場合、同じ列の 2 バイトを変えて XOR が一致する場合、
EDC の対象外の予約領域だけを変えた場合も確認します。

### SCSI HDD だけで起動する場合の Tab

[0142](../../Patches/NP2kai/0142-scsi-boot-keys.patch) を [起動直後に Tab を調べる IPL](../../Tests/CoreBench/scsi-boot.S) で検査します。
[NP21/W rev108β7](https://simk98.github.io/np21w/version.html) と同様に、起動直後に Tab または
Return を押しているとき、ディスクの BIOS 呼び出しでキーボード割り込みが処理される機会を作ります。
SASI、IDE と待ち回数を共有します。無効なユニットの指定と初期化は回数に含めません。

[機器試験](../../Scripts/test-core-devices)では空の HDI に IPL を置き、32 倍の両コアで
Tab の有無を変えて SCSI ID 0 から起動します。最初の INT 1Bh から戻った直後の
BIOS のキー状態を読みます。待ち回数、SENSE、押し続けた Tab と Return の扱いは
[BIOS の単体試験](../../Tests/CoreBench/Devices/ide.inc)で確認します。

### DOS 3 の共有フォルダで作成直後に書き込めない場合

[0144](../../Patches/NP2kai/0144-hostdrv-dos3-create.patch) を [両コアの試験](../../Tests/CoreBench/Devices/hostdrv.inc)で検査します。
[NP21/W rev108β6 の変更](https://simk98.github.io/np21w/version.html)を β8 の配布ソースで照合しました。
DOS 3 でファイルを作成できても、システムファイル表のアクセスモードが 0 のままでは
直後の書き込みがエラー 5 になります。作成が成功し、FCB を使わず、アクセス指定が 0 の
場合に限り、作成したハンドルと同じ読み書き可能なモードを記録します。

両コアのメモリに DOS 3.3 と 5 のデータ領域とレジスタ退避領域を組み立て、共有処理を呼びます。
未修正の DOS 3.3 相当の条件ではモード `0000h` と `0008h` のどちらも書き込みが失敗しました。
修正後は一時フォルダへの 4 バイトの書き込み、クローズ、読み直し、Mac 側の内容を確認します。
共有先が読み取り専用の場合、開いた後に許可を外した場合、既存ファイルを読み取り専用で
開いた場合にも書き込みを拒否します。実際の DOS 3.3 の起動を伴わない合成試験です。

`core` と `settings` では同じソースファイルに Windows NT 共有用の
[0116](../../Patches/NP2kai/0116-rs-hostdrive.patch) が適用されています。
Windows 2000 の共有は読み取り専用です。

## 書き出しと検証の仕組み

```sh
Scripts/export-rs --bundle out/RS-patches-18
(cd out/RS-patches-18 && shasum -a 256 -c SHA256SUMS)
Scripts/test-rs-export --combinations
Scripts/test-rs-export --build modules
Scripts/test-rs-export --build core --build settings
Scripts/test-rs-release --all-cores
```

- `--bundle` は新しいディレクトリに12本の差分（研究モジュール8本、一式4本）と説明、SHA-256を保存します。既存の出力を上書きしません。
- [書き出し](../../Scripts/export-rs)には一時インデックスと一時オブジェクト領域を使用します。生成したパッチを基点に再適用し、GitのツリーIDを照合します。`full` は画像や実行権限を含めてRSのコミットと同じツリーであることも確認します。
- 差分を適用した `Package.swift` の `patchedSources` を実際のファイルと照合します。公開版の全パッチと共通ファイルを保ち、RSで追加するマウス・割り込み制御と検査用コードがそろうことを確認します。`system_inst.c` では[CR4の警告判定](../../Patches/NP2kai/0134-rs-cr4-pages.patch)、`hostdrv.c` では[Windows NT用の変更](../../Patches/NP2kai/0116-rs-hostdrive.patch)だけを逆適用し、内容と実行権限が公開版に戻ることを確認します。
- [移植試験](../../Scripts/test-rs-export)の `--combinations` は8モジュールの全255通りでファイルごとの差分を照合し、本流のパッチや共通化した演算ヘッダーが変わっていないことも確かめます。`--build all` は8つの単体と一式を試し、`core` と `settings` の各々をRS無効・有効の両方でビルドしてテストします。`settings` のMacアプリは起動しません。
- [公開版との比較](tests.md#公開版と直接比較する)にはリリース時のテストプログラム、ディスク、依存関係を使います。`Scripts/export-core-patch` はNP2kai単体向けなので、RSのフックを除外します。

`Scripts/export-rs` の `SHARED_TIP` は、公開版の依存を保ったまま `main` から取り込んだ変更を照合するコミットです。共通のパッチは [一覧](../../Patches/NP2kai/README.md) と [適用順](../../Patches/NP2kai/review.md) の各行を番号ごとに照合します。RS の追加行を挟んでも、共通の種別や説明が変われば検出できます。

ビルド22以降は F12 の解除とキーの同時押しの修正が入っています。`core` は公開版の入力設定と `App/` を保ちます。RS の入力設定も試すには `settings` を選びます。NPJOY のスティックはどちらも連続値を送ります。

ビルド24以後の共通部分は [19f4b597](https://github.com/shunnag/NP2A/commit/19f4b5972d114df966ce6af4f8b5ba8e2411cd2e) です。main の [b845b269](https://github.com/shunnag/NP2A/commit/b845b269b4f4ac358d56d4a4d4ca8ae9ccd509d9) から、公開時の音源を保つため `ymfm-fix` の更新（`eaf2f973`）だけを除きました。`core`、`settings`、`full` には [GDC の行幅修正](../../Patches/NP2kai/0226-gdc-sync-pitch.md)、[帰線境界の読み取り](../../Patches/NP2kai/0229-gdc-raster-edge.md)、[同期前後の検査](../ja/display-evidence.md#μpd7220ad-の出力波形)、[N98 第12版の転送計測](../ja/dos.md#同じ語数で-ram-と-vram-を比べる)と G98 第4版のソース、[N98 第8～12版のログ比較](../ja/dos.md#実機の観測値を-np2a-と比べる)、[VSIRRCHK の照合手順](../ja/dos.md#vsirrchk-で同期と割り込み要求を比べる)と [ReC98 の転送試験](../ja/dos.md#rec98-で-egc-と-grcg-の所要時間を比べる)を含めます。外部の実行ファイルやディスクは含みません。`Scripts/test-core-dos` から RS 専用のオプションとビルド引数を除いた内容が main と一致することも検査します。

保守用スクリプトと文書、診断画面は公開版にある限り再出力しません。公開後に `SHARED_TIP` を進めると、確認したコミットから実行権限も含めて差分を取り出します。診断画面と操作ガイドの変更は `settings` と `full` で確認します。

次のリリースを基点にするときは、旧RSの先端を保ったまま新しいタグから統合し、`Scripts/export-rs` の `BASE` と `VERSION` を更新します。`SHARED_TIP` も同じコミットにそろえ、基点との差がなくなったファイルを `Scripts/export-rs` の選択から外します。本流で採用済みの処理を重ねず、NP2kaiのパッチからソースを再生成し、上の検証をやり直します。
