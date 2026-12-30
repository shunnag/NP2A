# RSから本流へ移す

[操作](README.md) · [ビルド17の結果](build17.md) · [コア](core.md) · [測定結果](results.md) · [試験](tests.md) · [上流へのパッチ一覧](../../Patches/NP2kai/README.md)

基点は[NP2A 0.86.104.260905.17](https://github.com/shunnag/NP2A/releases/tag/v0.86.104.260905.17) の `befdca29352f8840b96681558cbd757640d0a86f` です。統合コミット `dda3fc8` の第1親がこのリリース、第2親が移行前のRS `3780c88` です。双方の履歴を保ち、リリースとの差分だけを取り出せます。

依存先は両ブランチともNP2kai `5939e0c`、NeiroKit 0.48.0、ymfm-fix `7c4ea3a` です。ビルド16向けの `pci`、`frames`、`cirrus`、`sse`、`clock` は今回すべて本流に入ったため、追加の適用は不要です。古い基点に移す場合は `git show 3780c88:Docs/RS/port.md` でビルド16用の手順を確認できます。

## どれを選ぶか

[RS-Mix](windows2000-mix.md) は RS の表示用レジスタに追加したオプション音源です。
ホストのレジスタと再生処理、Windows 2000 用のソース、ビルド手順を
`core`、`settings`、`full` にまとめています。単独の `wss.patch` は引き続き
Mate-X PCM 用で、RS-Mix の機能やゲスト用ドライバを含みません。

| 目的 | 一式のファイル名 | 取り込まれる範囲 |
| --- | --- | --- |
| 研究部分を試す | `modules.patch` | 単体試験付きの研究モジュール。通常のアプリの動作・ビルドは変わりません。 |
| WSSの再生を修正する | `wss.patch` | 従来の両CPUコアで動く音源の修正とデバイス試験。RSのCPUやゲスト用の追加ドライバに依存しません。 |
| CDの読み取りを修正する | `atapi.patch` | READ CD、READ CD MSF、ISOトラックの範囲と合成イメージを使う試験。 |
| SCSI 起動時のキー判定を修正する | `scsi.patch` | SCSI HDD だけで起動したときの Tab 判定と、両コアで動く起動試験。 |
| DOS 3 で作成した共有ファイルに書き込めるようにする | `hostdrv.patch` | DOS 用の作成処理と検査。Windows NT 用の共有機能は含みません。 |
| IA-32 の例外からの再開を修正する | `resume.patch` | 従来の CPU コア用の再開フラグの修正と、例外と割り込みの合成ディスク試験。 |
| 高速システムコールを修正する | `sysenter.patch` | `resume` と Neko Processor II 用の SYSENTER・SYSEXIT、特権レベルの切り替え試験。 |
| 命令の実行前に停止する | `exec-break.patch` | `sysenter` と DR0〜DR3 による命令ブレークポイント、タスク切り替え、再開の試験。 |
| ライブラリでRSを試す | `core.patch` | RSとマシン側の変更、C API、Swift側の対応、試験。既定は従来のCPUです。 |
| 設定画面も含める | `settings.patch` | `core` に実行方式・CPU数などの画面とヘルプを追加。アプリ名・設定場所・署名・自動更新は本流のままです。 |
| 実験機全体を再現する | `full.patch` | 版番号、アプリ名、別の設定場所、署名設定、資料を含むRSブランチのファイルツリーそのもの。自動更新・リリースは停止します。 |

[書き出しツール](../../Scripts/export-rs)はコミット済みの `HEAD` を対象にします。各パッチは同じ基点から適用します。複数の項目を取り込む場合は `--component` を繰り返して1本にまとめます。`core` は研究モジュールを含み、`settings` は `core` を含みます。

`core` と `settings` は、`exec-break` の修正と試験、RS 固有の実行経路での再開処理を含みます。
単独の `resume` は本流で採用した [0138](../../Patches/NP2kai/0138-ia32-resume-flag.patch) と
[0139](../../Patches/NP2kai/0139-ia32-resume-compare.patch) を使います。NP21/W rev108β8 と
[Intel SDM Vol. 3B の 19.3.1.1 節](https://cdrdv2-public.intel.com/843857/253669-sdm-vol-3b-dec-24.pdf#page=153)
を参照し、フォルトや REP 途中の割り込みで保存する RF と、最後の反復やソフトウェア割り込みでの RF を区別しました。
`Scripts/test-core-clocks` が [保護モードの起動ディスク](../../Tests/CoreBench/resume.S) を 2 通り組み立て、
例外で保存した EFLAGS、再開先、実際にタイマーが割り込んだときの処理を調べます。

`sysenter` は `resume` と同じシステム命令のソースを更新するため、`resume` に
[0140](../../Patches/NP2kai/0140-ia32-sysenter.patch) を加えた形で取り出します。
NP21/W rev108β7 と [Intel SDM Vol. 2B](https://www.intel.com/content/dam/www/public/us/en/documents/manuals/64-ia-32-architectures-software-developer-vol-2b-manual.pdf#page=673)
を参照しました。[起動試験](../../Tests/CoreBench/sep.S)は仮想8086モードを含む呼び出し元から
32 ビットのスタックへ切り替え、復帰後のセレクター、例外の原因と保存位置を確認します。
`wss` と `atapi` を合わせた 3 項目の書き出しは main の `8cf46db2` と一致します。

`exec-break` は `sysenter` に [0143](../../Patches/NP2kai/0143-ia32-exec-break.patch) を加えます。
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

## ビルド17と共有する修正を確かめる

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
base=v0.86.104.260905.17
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
| `nd2` | Windows 2000用NPDISPのレジスタ、32ビット画面、画像転送、[文字、線、色の合成とポインタ](windows2000-nd2.md)。ページ変換はコールバックです。浮動小数点の画像転送などで共有するヘッダーも同梱します。単体試験は `Scripts/test-rs-nd2 --sanitize`、書き出した差分からのビルドは `Scripts/test-rs-export --build nd2` です。Windows の導入やドライバは不要です。 |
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

## 本流でWSSの修正だけを試す

`Scripts/export-rs --component wss` は、[0135](../../Patches/NP2kai/0135-wss-play-count.patch) と
[0136](../../Patches/NP2kai/0136-wss-interpolate.patch) を公開版のファイル一覧に追加します。
再生カウントと割り込みの扱いは [CS4231Aの仕様書](https://www.dosdays.co.uk/media/crystal/CS4231A_datasheet.pdf#page=27) に合わせました。
`Scripts/test-core-devices` でDMAとPIOの完了位置、割り込みのマスクと解除、PCMの補間と高音量時の出力を確認できます。
`core` と `settings` には含めません。一緒に取り込むときは `--component wss` を追加します。
`full` には両方が入ります。

## 本流でCD読み取りの修正だけを試す

`Scripts/export-rs --component atapi` は[0137](../../Patches/NP2kai/0137-atapi-read-cd.patch)、[0141](../../Patches/NP2kai/0141-atapi-cd-parity.patch)と合成イメージによる試験を公開版に加えます。[MMC-3のREAD CD](https://dropje.13thmonkey.org/13thmonkey.org/documentation/SCSI/mmc3r10g.pdf#page=192)と[NP21/W rev108β8](https://simk98.github.io/np21w/version.html)を参照しました。Mode 1でユーザーデータの先頭を8バイト飛ばす問題と、2セクタ目で選択フィールドが失われる問題を修正しました。読み取りに失敗したときはゲストにエラーを返します。2048バイト単位のISOからは記録されているユーザーデータを読みます。ヘッダや訂正符号は補いません。

`Scripts/test-core-devices` はデータと音声のトラックを含むCUE、2352バイト単位の生イメージ、2048バイト単位のISOを一時的に作り、先頭から末尾までのバイト列、DRQ、次のセクタ、EDC と P・Q の異常、読み出し中の取り出しを確認します。C2ポインタやサブチャネルは扱いません。

`USECDECC` が有効なとき、READ CD と READ CD MSF で読み取った Mode 1 と XA Form 1 の
EDC と P・Q パリティを検査します。[ECMA-130 付録 A](https://ecma-international.org/wp-content/uploads/ECMA-130_2nd_edition_june_1996.pdf#page=35)
の検査行列を使い、Q には記録された P も含めます。XA Form 1 ではアドレスとモードの 4 バイトを
検査時だけ 0 として扱います。エラー時はそのセクタを渡さず `MEDIUM ERROR / 11h` を返します。
訂正やディスクへの書き戻しは行いません。検査を切った場合の生データと音声の転送は従来通りです。
試験ではデータが正しくても P か Q だけが壊れた場合、同じ列の 2 バイトを変えて XOR が一致する場合、
EDC の対象外の予約領域だけを変えた場合も確認します。

`core` や `settings` と組み合わせるには `--component atapi` を追加します。`wss`、`atapi`、`sysenter` を合わせると main の `8cf46db2` と同じツリーになります。

### SCSI HDD だけで起動する場合の Tab

`Scripts/export-rs --component scsi` は [0142](../../Patches/NP2kai/0142-scsi-boot-keys.patch) と
[起動直後に Tab を調べる IPL](../../Tests/CoreBench/scsi-boot.S) を取り出します。
[NP21/W rev108β7](https://simk98.github.io/np21w/version.html) と同様に、起動直後に Tab または
Return を押しているとき、ディスクの BIOS 呼び出しでキーボード割り込みが処理される機会を作ります。
SASI、IDE と待ち回数を共有します。無効なユニットの指定と初期化は回数に含めません。

[機器試験](../../Scripts/test-core-devices)では空の HDI に IPL を置き、32 倍の両コアで
Tab の有無を変えて SCSI ID 0 から起動します。最初の INT 1Bh から戻った直後の
BIOS のキー状態を読みます。待ち回数、SENSE、押し続けた Tab と Return の扱いは
[BIOS の単体試験](../../Tests/CoreBench/Devices/ide.inc)で確認します。
`wss`、`atapi`、`scsi`、`sysenter` を一緒に取り出すと main の `1c99b924` と一致します。
同じデバイス 3 項目に `exec-break` を合わせると main の `18a4121f` と一致します。

### DOS 3 の共有フォルダで作成直後に書き込めない場合

`Scripts/export-rs --component hostdrv` で [0144](../../Patches/NP2kai/0144-hostdrv-dos3-create.patch) と
[両コアの試験](../../Tests/CoreBench/Devices/hostdrv.inc)を取り出せます。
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
DOS 3 の修正も含めたいときは `--component hostdrv` を追加します。
Windows 2000 の共有はどちらでも読み取り専用です。
`wss`、`atapi`、`scsi`、`hostdrv`、`exec-break` を合わせると main の `d5c3939d` と一致します。

## 書き出しと検証の仕組み

```sh
Scripts/export-rs --bundle out/RS-patches-17
(cd out/RS-patches-17 && shasum -a 256 -c SHA256SUMS)
Scripts/test-rs-export --combinations
Scripts/test-rs-export --build modules
Scripts/test-rs-export --build wss
Scripts/test-rs-export --build atapi
Scripts/test-rs-export --build scsi
Scripts/test-rs-export --build hostdrv
Scripts/test-rs-export --build resume
Scripts/test-rs-export --build sysenter
Scripts/test-rs-export --build exec-break
Scripts/test-rs-export --build core --build settings
Scripts/test-rs-release --all-cores
```

- `--bundle` は新しいディレクトリに19本の差分（研究モジュール8本、一式11本）と説明、SHA-256を保存します。既存の出力を上書きしません。
- [書き出し](../../Scripts/export-rs)には一時インデックスと一時オブジェクト領域を使用します。生成したパッチを基点に再適用し、GitのツリーIDを照合します。`full` は画像や実行権限を含めてRSのコミットと同じツリーであることも確認します。
- 差分を適用した `Package.swift` の `patchedSources` を実際のファイルと照合します。公開版の全パッチと共通ファイルを保ち、RSで追加するマウス・割り込み制御と検査用コードがそろうことを確認します。`system_inst.c` は書き出した[CR4の警告判定](../../Patches/NP2kai/0134-rs-cr4-pages.patch)だけを逆適用し、内容と実行権限が公開版に戻ることを確認します。
- [移植試験](../../Scripts/test-rs-export)の `--combinations` は8モジュールの全255通りでファイルごとの差分を照合し、本流のパッチや共通化した演算ヘッダーが変わっていないことも確かめます。`--build all` は8つの単体と一式を試し、`core` と `settings` の各々をRS無効・有効の両方でビルドしてテストします。`settings` のMacアプリは起動しません。
- [公開版との比較](tests.md#公開版と直接比較する)にはリリース時のテストプログラム、ディスク、依存関係を使います。`Scripts/export-core-patch` はNP2kai単体向けなので、RSのフックを除外します。

次のリリースを基点にするときは、旧RSの先端を保ったまま新しいタグから統合し、`Scripts/export-rs` の `BASE` と `VERSION` を更新します。本流で採用済みの処理を重ねず、NP2kaiのパッチからソースを再生成し、上の検証をやり直します。
