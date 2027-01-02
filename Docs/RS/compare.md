# RSの速度を再測定する

[実測結果](results.md) · [正しさの検証](tests.md) · [複数CPU](smp.md) · [Appleシリコン](host.md) · [移植](port.md)

目的によって計る時間が違います。ソフトが同じタイミングで動くことを確かめる試験と、最短で計算を終わらせる試験を分けています。

| 知りたいこと | 使うデータ | 比べる値 |
| --- | --- | --- |
| 同じPC-98の動作をMacがどれだけ軽く処理できるか | `core`、`video`、`systems`、[手持ちのディスク](timing.md#同じ描画でcpuの処理時間を比較する) | 同じゲストフレーム数でのホスト所要時間 |
| アプリで普通に再生したときに軽いか | `benchmark-app --rs` | 同じ実時間の再生に費やしたプロセスCPU時間、音声と描画の統計 |
| 同じプログラムが計算を終えるまでの時間 | `loops`、`hvf`、`zlib` | 処理量を固定したホスト所要時間 |
| 仕事を分割する効果 | `smp`、`pcm-*` | 全CPUの完了までのホスト所要時間、同じCPU数で直列に実行した場合との差 |
| CPUブーストでゲーム内の計算待ちが減るか | `boost` | ゲストの経過フレーム数。ホスト所要時間も別に確認 |

## 一括計測

Appleシリコンでフル版のXcodeを選び、[ビルドに必要なサブモジュール](../../README.md#macで試す)を準備します。測定中は他のビルドや大きな負荷を止めます。出力先は新しいディレクトリにします。

```sh
export DEVELOPER_DIR=/Applications/Xcode.app/Contents/Developer
Scripts/benchmark-rs-suite --quick --output out/check
Scripts/benchmark-rs-suite --output out/measurement
(cd out/measurement && shasum -a 256 -c SHA256SUMS)
```

[一括スクリプト](../../Scripts/benchmark-rs-suite)は毎回、一時領域で2本のReleaseビルドを作ります。基準の `np2a` または `before` は同じツリーでRSを外した従来コアです。以前からの最適化、両方で使える不具合修正、ymfm-fix、周辺機器は両方に入ります。[0078と0099](core.md#pc-98のバスと命令の境界)は、通常のこのブランチではRSビルドだけに有効なEGCとREP転送の高速化です。これらを含む構成全体の比較です。公開時点のコアとの比較には別の[公開版試験](tests.md#公開版と直接比較する)を使います。

- 引数を省略した試験に外部のOSイメージは不要です。`--quick` は動作確認用で、試行1回、項目・反復数を減らします。
- 通常はループとzlibを各7回、それ以外は各5回行い、順序を交互に変えます。各列の中央値を比べます。ばらつきは各行の下か、縦線の後の個別試行で確認できます。
- `manifest.json` にGitの先端、ソースの未コミット変更の有無、依存のリビジョン、CPU、開発ツール、オプション、入力と結果のSHA-256を保存します。`SHA256SUMS` は集計と各ログの書き換え・コピー漏れを調べるためのものです。別の試行の所要時間は変わります。
- 計測用アプリの設置やユーザーの設定変更はありません。デバイスを含む試験は、実時間に合わせる待ちを入れず、画面・音源・割り込みを動かして計ります。

### 追加の入力と方式

```sh
media=out/media
mkdir -p "$media"
curl -fL https://zlib.net/fossils/zlib-1.4.tar.gz -o "$media/zlib-1.4.tar.gz"

# OSとPCMは下記のディスクを用意できた場合に指定する
Scripts/benchmark-rs-suite --output out/measurement-full \
  --systems "$media" --pcm out/RS-tests --zlib "$media/zlib-1.4.tar.gz" \
  --vm --rosetta --qemu
```

| オプション | 用意するもの |
| --- | --- |
| `--systems` | [FreeDOS(98)とELKS](../ja/performance.md#osを起動して比較する)の `fd98_2hd.img`、`fd98_hd_250m.hdi`、`fd1232-pc98.img`。3本を検査し、HDIはIDEとSCSIの2通りで一時コピーを起動します。 |
| `--pcm` | [Linux/98の準備](smp.md#linux98を動かす)で `--pcm median`、`--pcm limiter`、`--pcm fir` を別々に使い、順に `Linux98-Median.hdm`、`Linux98-Limiter.hdm`、`Linux98-PCM.hdm` を作ります。 |
| `--zlib` | [zlib 1.4](https://zlib.net/fossils/zlib-1.4.tar.gz)の指定バージョン、`ld.lld` またはRustの `rust-lld`。アーカイブを展開する前にSHA-256を検査します。 |
| `--vm` | 通常の直接実行に加え、[Hypervisor.framework](host.md)のTSOなし・ありの両方を要求します。TSOを利用できないMacでは外します。 |
| `--rosetta` | Rosettaの使えるMac。ループだけを同じMacのx86_64プロセスでも実行します。 |
| `--qemu` | PATH上の `qemu-system-i386`。TCGで同じ計算をするPCを起動します。 |
| `--dosbox-x` | 下記の計測用DOSBox-Xの実行ファイル。指定しなければ使用しません。 |

## ブラウザで比べる

[集計ツール](../../Scripts/report-rs)は、入力の一覧とSHA-256、ログから読み直した試行値と中央値を照合し、単独で開けるHTMLを作ります。外部への通信はありません。出力先には新しいファイルを指定します。

```sh
mkdir -p out
Scripts/report-rs --release Docs/RS/measurements/release17.txt --output out/RS-17.html
Scripts/report-rs out/measurement --output out/check.html
Scripts/report-rs out/measurement-full --app out/rs-app.tsv \
  --release out/rs-release.txt --output out/NP2A-RS.html
```

最初の `Scripts/report-rs` は[ビルド17の記録](build17.md)だけを表示します。`--release` に `Scripts/test-rs-release --repeat 8 --show-samples > out/rs-release.txt` で作った自分の記録を指定することもできます。2つ目は一括計測の例です。3つ目は一括計測に `--app` でアプリ再生試験、`--release` で[公開版との比較](tests.md#公開版と直接比較する)を追加します。`--app` も単独で指定できます。

既定の比較では、公開時の GDC の検査が終わってから、0229 を両方に適用した組を計時します。比較表はこの組を「基準版」と表示します。過去の公開版の記録も引き続き読み込めます。

比較対象の版はそれぞれのログから読み取り、比較表の末尾に各ファイルのSHA-256を表示します。比較する2つの方式を選び、行を開くと測定値をすべて確認できます。棒の長さは行単位で正規化します。時間が増えた項目だけを表示することもできます。

## 1 CPUで何を計るか

### 決められたフレーム数を進める

[コア比較](../../Scripts/benchmark-core)では1 CPU、2.4576 MHz × 8、44,100 Hzで、計時前にゲストの実行結果を検査します。`core` は通常設定、`video` はVRAM待ちを4・6・8に設定し、表示同期、パレットのタイミング、走査線と液晶処理も有効にします。`mixed` と `pg-copy` は保存・復元を含む往復を検査します。診断だけの行は速度を集計しません。

```sh
Scripts/benchmark-core --rs --core pc9821 --case mixed --repeat 5 --show-samples
Scripts/benchmark-core --rs --core pc9821 --video-waits --repeat 5 --show-samples
```

`systems` はFDの起動から2,200フレームを計ります。IDEとSCSIでは各2,100フレームの実行結果と書き込んだディスク全体を照合し、時間は測りません。FreeDOSでのコマンド実行、ELKSでのログイン表示なども確認します。経過時間の比は、実行が異なるソフトを異なるフレーム数で走らせた場合の比とは区別してください。

### アプリの再生

```sh
Scripts/build-mac --test
Scripts/benchmark-app --rs --repeat 5 > out/rs-app.tsv
```

[アプリ比較](../../Scripts/benchmark-app)は、既にビルドした標準版と一時的に作る比較版の両方で、Metalの共有フレーム、96 kHzの音声、同じ自己試験用ディスクを使います。画面の更新とミュートした音声出力を実際に動かします。`cpu_s` はアプリの全スレッドで使ったCPU時間の合計、`elapsed_s` は経過時間です。GPUの時間や電力量は直接計っていません。

PC-9821で直接JITと1 CPUの使用を確認します。PC-9801では両方でRSが使われていないことを確認し、変動の目安とします。`framesNotShown` はエミュレータのフレームが個別に表示されなかった回数です。`droppedPresents`、音声の `underruns` や `droppedFrames` とは別の項目です。

### 同じ計算量で比べる

```sh
Scripts/benchmark-rs --mode auto --mode portable --repeat 7 --groups 64 --show-samples
Scripts/benchmark-rs --mode auto --mode hvf --mode tso --repeat 7 --groups 64 --show-samples
Scripts/benchmark-rs-zlib --source "$media/zlib-1.4.tar.gz" --repeat 7 --groups 32 --show-samples
Scripts/benchmark-rs-zlib --source "$media/zlib-1.4.tar.gz" --paging user --repeat 7 --groups 32
```

[ループ](../../Tests/RS/Work/loop.inc)は整数、RAM、符号による分岐、画素演算、シャッフル、平方根を含む浮動小数点、内積の7通りです。1組は65,536周です。最初の1組を準備に使い、以降の64組を計ります。画素演算はRAM上のSSE2の計算で、ゲーム画面全体の描画速度を表しません。

- 物理アドレス `26000h` にあるゲストの進捗に従って[ホスト側](../../Tests/CoreBench/main.c)で時間を計ります。試験はCPUのほか画面・音声・デバイスを含みます。フレーム終了時に観測するため、開始と終了にそれぞれ最大1フレームのずれがあります。
- 両ビルドのフレーム数、Cの参照実装とゲストのレジスタ・RAM・集計値を照合します。浮動小数点の3件では従来コアはIntel Core i Gen 1、RSはRS-CPU (IA-32) です。他は双方Intel Core i Gen 1です。`M iter/s` は毎秒の周回数を百万単位で示し、命令数やCPUクロックと異なります。
- [zlib](../../Scripts/benchmark-rs-zlib)は無変更の上流の計算部分をi486向けの独立したプログラムに組み込みます。レベル6、32 KiBの合成入力、圧縮後11,542バイトです。圧縮または展開の32回に加え、全バイトの往復検査、長さとAdler-32の計算を含めます。Appleシリコン向けのビルドとPythonでも照合します。
- ページングの選択は、無指定がフラット、`user` がCPL3、`kernel` がCPL0でWPあり、`super` がCPL0でWPなしです。4 KiBページで上位の仮想アドレスにプログラムとデータを置きます。カーネルや他のプロセスはありません。

### 4・8バイトの部分転送

```sh
Scripts/benchmark-rs --case lanes --case floating --groups 16 --repeat 3 --rosetta --qemu --show-samples
Scripts/benchmark-rs-smp --case lanes --cpus 2 --cpus 4 --groups 8 --fixed --repeat 1
```

`lanes` は2個の単精度と1組の値を `MOVSS`・`MOVLPS` で読み、`floating` と同じ計算をして `MOVSD`・`MOVHPS` で書きます。レジスタの幅は16バイトのままです。Arm64の単精度・倍精度ロードは残りのビットをゼロにし、`LD1` のレーン指定はもう片方を保ちます。メモリ窓と競合の検査では各アクセスの長さだけを使います。ページをまたぐ場合や保護で止まる場合に、16バイトのアクセスへまとめることはできません。

Apple M4 Maxの単一の実行例です。1,048,576周の中央値はNP2Aで150.648 ms、RSの自動実行で11.488 msでした。ゲストはともに117フレームです。QEMU TCGで32.355 ms、Rosettaで10.867 msでした。後二者にはPC-9821の機器処理を含みません。4通りとも12語と照合値 `DAD80CB7` が一致しました。

別にRSの変更前後を2,097,152周、前・後・後・前の順で3組比較しました。`lanes` は1,491.48 → 22.99 ms、対照の `floating` は12.66 → 12.37 msでした。旧版では短い転送のためループを分割していました。再測定はこの試験を残し、RSの `arm64_packed.h`・`trace.c`・`decode.c` だけを `f52e14d` の親と入れ替えた別ツリーを用います。AFP無効時の書き込みを伴うループでは同じ短縮は得られません。2・4 CPUの固定仕事量では出力と仮想フレーム数が直列スケジュールと一致し、実時間にはほぼ差がありませんでした。

Windows 2000の同一区間で2 CPU、80フレーム、MetalとCPUの同時照合を有効にした試行では、スカラ実行の命令数は351,936,582から346,953,816へ減り、画面・仮想HDD・保存状態はホスト由来の日時を除いて一致しました。上記の短いループの比率はWindows全体やゲームの高速化率を示しません。

## 複数CPUとブースト

```sh
Scripts/benchmark-rs-smp --fixed --groups 32 --repeat 5 --show-samples
Scripts/benchmark-rs-smp --fixed --case tree --case graph --case stream --case sparse --case table \
  --groups 32 --repeat 5 --show-samples
Scripts/benchmark-rs-boost --groups 32 --repeat 5 --show-samples
Scripts/test-rs-linux98 --pcm median --disk out/RS-tests/Linux98-Median.hdm --schedulers --repeat 5
```

- `--fixed` は入力の異なる8件の仕事を1・2・4・8 CPUに分けます。例えば2 CPUなら4件ずつです。`vs_1cpu` が全体の短縮率、`vs_serial` は同じ数のゲストCPUを1本のホストスレッドで順に動かした場合との比です。`--fixed` を外すと1 CPUにつき1件になるので、仕事量がCPU数に比例するスループット試験になります。
- `serial` と `auto` で完成した全件の結果と仮想フレーム数を比較します。`--scheduler batch --scheduler parallel --scheduler pool --scheduler auto` で中間の各方式も個別に調べられます。[実際に並列になる条件](smp.md#appleシリコンで同時に走らせる条件)はアクセスするRAMや割り込みに依存します。
- [Linux/98のPCM処理](../../Tests/RS/Linux98/README.md)は16プロセスに同じ総量を分担させます。画面に出る区間の印を使い、ブート時間を除きます。カーネルのスケジューリングを含みます。5種類の方式間で記録を照合し、複数CPUの同時実行回数も検査します。
- [ブーストの計測](../../Scripts/benchmark-rs-boost)は通常モードと同じ計算結果を確認し、ゲスト内のフレーム周期と音声サンプル数を検査します。44,100 Hzの出力を256サンプル単位で取り出すため、端数と丸めを合わせて最大257サンプルの差を許容します。仮想時間が大きく縮んでもMac側のCPUコストが同率で減るわけではありません。

## ほかの実行環境との比較

同じ命令列や結果を確認できても、周辺機器、CPUの設定、計時の単位は環境ごとに違います。外部の処理系に対して `vs NP2A` の倍率は表示しません。

### RosettaとQEMU

```sh
Scripts/benchmark-rs --rosetta --qemu --groups 64 --repeat 7 --show-samples
```

`x86-loop` はMac用のx86_64実行ファイルの[アセンブリ](../../Tests/RS/Work/host.S)から呼ぶループです。PC-98のデバイス、ゲストOS、メモリ保護や割り込みを含みません。64ビットのアドレスと32ビットのデータ演算を使います。ループ本体のバイト列がPC-98版と同じことをビルド時に確認します。

`qemu-tcg` は [QEMU](https://www.qemu.org/docs/master/system/target-i386.html)のPCで、CPUを `max`、メモリを32 MiBに設定し、TCGを使います。ループまたはzlib本体を含むROMを作成し、先頭の準備と最後の計算の間を[ポート出力](../../Tests/RS/tcg.py)で計時します。パイプの通知遅延が含まれます。PC-98のエミュレーションには使っていません。

### DOSBox-X

[指定した上流の版](https://github.com/joncampbell123/dosbox-x/tree/dosbox-x-v2026.12.01)のコピーに[計時と読み取り](../../Tests/RS/Work/dosbox-x.inc)を加えます。別途Autotools、pkg-config、SDL2などDOSBox-Xのビルド環境を用意します。ソースと生成物は別のディレクトリに保持します。

```sh
curl -fL https://codeload.github.com/joncampbell123/dosbox-x/tar.gz/refs/tags/dosbox-x-v2026.12.01 \
  -o "$media/dosbox-x.tar.gz"
python3 Tests/RS/Work/dosbox.py --source "$media/dosbox-x.tar.gz" --output out/dx
dx=out/dx/src/dosbox-x
Scripts/benchmark-rs --dosbox-x "$dx" --rosetta --qemu --groups 64 --repeat 7 --show-samples
Scripts/benchmark-rs-zlib --dosbox-x "$dx" --qemu --source "$media/zlib-1.4.tar.gz" \
  --groups 32 --repeat 7 --show-samples
```

[ビルドと起動設定](../../Tests/RS/Work/dosbox.py)はPC-98、Pentium 4、SSE2あり、`cycles=fixed 100000`、turbo、音声出力なしです。`dx-normal` は通常のインタープリタです。`dx-dynrec` はCPU動作方式を `dynamic` に指定し、Arm64版の動的変換が実際に選択されたことを検査します。単位はCPUの実行関数から戻ったときです。NP2Aのフレームとは異なります。

PC-9821用の起動ディスクをそのまま読み込みます。SSE4.1を使うシャッフルと内積は対象から外します。[オープニングの調査](timing.md)で使った一時的なハードディスクBIOS変更は、こちらには入れていません。

## 別のPC-98に持ち込む

### 起動ディスク

```sh
Scripts/benchmark-rs --groups 512 --write-disks out/RS-comparison
Scripts/benchmark-rs-zlib --source "$media/zlib-1.4.tar.gz" --groups 128 \
  --write-disks out/RS-comparison/zlib
```

1. 2HDのイメージを1枚だけFDD1に入れて起動します。CPUは1個にし、自動で速度を調整する機能は切っておきます。速度上限なしで比べる場合と同一クロックで比べる場合は記録を分けます。
2. 画面の `Running...` から `OK` までの時間をホスト側で計ります。準備を含むので、コア内部で計る表とは別の値です。自動計測できるときは、物理 `26000h` が `52530001h` になってから `26008h` が `9821h` になるまでを使います。終了時の `26004h` が照合値です。
3. ホストCPU・OS、エミュレータの版、使用した実行方式、倍率、画面・音声出力、ディスクのSHA-256、照合値、各試行の時間を記録します。CPUの機能が足りず終了しないときや `FAIL` になったときは速度の比較から外します。

| ファイル | 計算 | 上記の組数での照合値 |
| --- | --- | --- |
| `integer.hdm` | 整数と回転 | `A88E1FE1` |
| `ram.hdm` | RAMの読み書き | `C3727FE0` |
| `branch.hdm` | 符号分岐とCMOV | `6A701B08` |
| `pixels.hdm` | SSE2の画素演算 | `1012C81B` |
| `shuffle.hdm` | SSSE3とSSE4.1 | `B5161D69` |
| `floating.hdm` | SSE2の整数演算と単精度の積・和・平方根 | `B6B2513A` |
| `lanes.hdm` | 同じ計算で4・4・8バイトずつ読み、8バイトずつ保存 | `B6B2513A` |
| `dot.hdm` | SSE4.1の内積 | `562F6FC0` |
| `zlib/deflate.hdm` | 圧縮 | `64D4B5F7` |
| `zlib/inflate.hdm` | 展開 | `47288D6D` |

上の9枚はRSとCの参照計算の結果を照合済みです。`--groups` を変えたときは、作成時に表示された照合値を使います。zlibのディスクには同時に書き出す `zlib-LICENSE.txt` が対応します。

### Windows NTで比較するには

[NP21/Wの配布元](https://simk98.github.io/np21w/download.html)ではHAXM版の主な対象をWindows NT系ゲストとしています。[Intel HAXM](https://github.com/intel/haxm)でIntel CPUの仮想化支援を使う環境と、AppleシリコンでArm64への変換を行う環境の差があります。HAXM版とT98vmmでの実測値はありません。このMacでのCrossOverによる動作確認は、PC-98版Windows NTでの試験には数えません。

```sh
Scripts/benchmark-rs-win32 --output out/RS-comparison/Win32
```

- XcodeのClangと `lld-link` またはRustの `rust-lld` を使います。[作成スクリプト](../../Scripts/benchmark-rs-win32)は上のディスクの整数・RAM・分岐とループ本体の機械語が同じことを確認します。生成するEXEは32ビットのコンソール用です。Cランタイムへの依存はありません。
- **`RSWIN32.HDM` は起動用ではありません。** Windows NT起動後にデータディスクとして取り付けます。FAT12、1,232 KiBです。FDDからの読み出しが難しい場合は、同じディレクトリに書き出したEXEを使えます。Windows自体は付属しません。
- 同じ版のゲストOSと同じディスク内容で、コマンドプロンプトから `RSINT.EXE`、`RSRAM.EXE`、`RSJUMP.EXE` を1つずつ実行します。最後の1本はCPUIDでCMOVを確認できなければ `SKIP` します。既定値は1組65,536周 × 512組を16回です。全16回の出力を照合します。`README.TXT` に期待値が入ります。
- 浮動小数点は `RSX87.EXE` を実行します。PC-98の起動試験とQEMUで使う[同じ命令列](../../Tests/RS/x87-round.S)と[整数で求めた期待値](../../Tests/RS/x87-round.py)で精度3通りと丸め4方向を調べます。続けて、2スレッドに異なるFPU制御語を設定して検算します。
- 先頭に[Windowsの認識したCPU数](https://learn.microsoft.com/en-us/windows/win32/api/sysinfoapi/ns-sysinfoapi-system_info)と、システム全体・プロセスのCPUマスクを10進数で表示します。`processors=2 active_mask=3 process_mask=3` はCPU 0・1が両方使える状態です。利用できるCPUが複数あるときは、検算中だけ主スレッドと追加スレッドを先頭の2個に個別に固定し、計時前に主スレッドの設定を戻します。1個でも2スレッドの切り替えを試せます。Mac側で同時に何コア使ったかは、この表示からは分かりません。
- `RSX87.EXE` の計時区間は1スレッドです。`x = x × (1 + 2⁻¹⁰) + 1` を0から400回繰り返します。レジスタに保持すると `407E915E096F5F76`、毎回64ビットでメモリに書くと `407E915E096F5F75` になることと、制御語・例外・スタック位置を毎組確認します。既定値はこの組を512組 × 16回です。`OK 52539821` が成功を示します。`FAIL BAD00001` から `BAD00024` は丸めの検査位置、`1xx`・`2xx`・`480` はCPUの割り当てやスレッド操作、`3xx`・`4xx`・`5xx` はそれぞれ主スレッド、追加スレッド、計時中の失敗です。末尾の1はレジスタ、2はメモリ、3はFPU状態の不一致です。
- RSでは [`RSSMP.EXE`](windows2000.md#使えるcpuを1つずつ調べる) で、実行を許されたすべてのCPUでの検算とAPIC IDの照合ができます。RSX87の単一スレッドの計測とは独立です。
- [`RSCTX.EXE`](windows2000.md#同じcpu上で2つのスレッドを切り替える) はWindows 2000用の検査です。各CPUに2本ずつスレッドを割り当て、切り替えの前後でx87のレジスタと設定を照合します。SSEが使える場合はXMMとMXCSRも調べます。
- ホストで `BEGIN` から `OK` までを計ります。`guest_ms` はゲストの [GetTickCount](https://learn.microsoft.com/en-us/windows/win32/api/sysinfoapi/nf-sysinfoapi-gettickcount) の差です。エミュレータによってゲストの時計の進み方が異なるため、これだけで比較しないでください。

FAT12の整合性と全ファイルの読み戻しを確認しました。CrossOverの一時環境では整数3本と `RSX87.EXE` が既定の反復数で照合値と一致し、`RSCTX.EXE` も検査を通過しました。RS専用の `RSSMP.EXE` はPC-9800版Windows 2000内で検査します。[停止済みのHDIからMacで計る手順](windows2000.md#ゲスト内の計算だけをmacで計時する)と[1・2 CPUでの測定結果](windows2000.md#windowsでの測定結果)を参照してください。
