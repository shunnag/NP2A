# PC-98 版 Linux で複数 CPU の動作を確かめる

[Linux/98 の 2.4.7 用パッチ](https://www.kmc.gr.jp/projects/linux98/v2.4/index.html)を、対応する [Linux 2.4.7](https://cdn.kernel.org/pub/linux/kernel/v2.4/) に適用する。標準の試験では独自のカーネル修正を加えない。比較用の `--keep-idle` は後述する。PC-98、Pentium Pro、SMP、ローカル APIC、I/O APIC、GDC 端末を有効化している。1 枚のディスクで 1、2、4、8 CPU を順に起動できる。

## 実行

Mac では NP2A-RS のビルド環境、Python 3、`qemu-system-i386` が必要。ネット接続が要るのは `--fetch` で欠けた入力を取得するときだけ。ディスクの保存先は新規ファイルを指定する。

```sh
mkdir -p out/RS-tests
Scripts/test-rs-linux98 --fetch --cache out/RS-tests/linux-inputs \
  --write-disk out/RS-tests/linux98.hdm

# 同じディスクを使って異なる CPU の実行順序を比較
Scripts/test-rs-linux98 --disk out/RS-tests/linux98.hdm --schedulers

# Hypervisor.framework と TSO が使える Mac で実行経路を比較
Scripts/test-rs-linux98 --disk out/RS-tests/linux98.hdm --cpus 2 --cpus 8 \
  --mode auto --mode hvf --mode tso
```

`--cache` だけを指定すれば保存済みの入力からオフラインで再ビルドする。`--disk` では QEMU も不要。アプリで試す場合は PC-9821、内蔵 BIOS、`RS-CPU (IA-32)`、メモリ 32 MiB、倍率 16、希望する CPU 数を選び、FDD 1 に作成した HDM を挿してリセットする。操作は不要。結果が出たら試験プログラムは待機する。ディスクを外してからリセットすると普段の起動に戻せる。

## 何を検証するか

- OS は BIOS ROM 内の MP テーブルと `NEC98` バスを認識し、追加 CPU を自力で起動する。ホスト側でも起動数、オンライン状態、CPU 間割り込みを確認する。
- [init.c](init.c) が `/proc/cpuinfo` の数と CPUID の数を照合し、その 2 倍の子プロセスを作る。子がユーザーモードで読んだ APIC ID の和集合を検査する。8 CPU なら `CPL3 mask = 255` が必要。
- 親子の同一仮想アドレスで 4 ページのコピーオンライト、整数計算の既知解、プロセス切り替えをまたぐ x87、XMM7、MXCSR を検査する。各 CPU の `/proc/interrupts` で `LOC` のタイマー割り込みも確認する。1 CPU の構成は APIC を使わない。
- ローダーは 640×400 の通常モードに合わせて起動パラメーターの行数を 25 にする。この版の `arch/i386/boot/pc9800/bootsect.S` は 0501h のハイレゾビットが 0 だと `AX=0A10h` で INT 18h を呼び、`setup.S` が 30 行と判断することがある。実際に 8 CPU で合格表示が画面外に出た。試験では `TIOCGWINSZ` で 80 桁 25 行も確認する。
- GDC テキスト VRAM 内の `RS LINUX98 PASS CPUs=` と上記の値を読み、同じ CPU 数・クロックで各フレームの記録と最終メモリの検査値を比較する。`--schedulers` は逐次、同一ホストスレッドでの一括処理、GCD、専用スレッド、自動を比較する。標準倍率で複数 CPU の並列指定時にはユーザーモードの並列処理も必須とする。自動指定では、並列化の費用が見合わない区間は逐次実行する。

## 同じ量のPCM処理を分担する

`--pcm` を付けたディスクでは通常の試験に先立ち、[16個の子プロセス](pcm.inc)で別々のPCMデータを処理する。CPU数にかかわらず、1プロセスが符号付き16ビットの2,048サンプルに64回、同じフィルタをかける。全体で2,097,152サンプル分になる。実際に音を出す処理は含まない。

| 選択 | 各サンプルの計算 | 調べる動作 |
| --- | --- | --- |
| `--pcm` または `--pcm fir` | 現在値と直前2点に係数 `[1, 2, 1] / 4` を掛けて加算し、負の無限大方向に丸める | i386アセンブリの規則的なループ |
| `--pcm limiter` | 現在値の2倍から前の値を引き、−32768〜32767に制限 | Cから生成した条件分岐で処理時間が変わるループ |
| `--pcm median` | 現在値と直前2点の中央値 | Cから生成した複数の分岐と合流を持つループ |

各回の先頭では足りない過去の値を0とする。フィルタはディスク作成時に選ぶ。保存したディスクを再利用するときも同じ指定にする。

```sh
Scripts/test-rs-linux98 --pcm --cache out/RS-tests/linux-inputs \
  --write-disk out/RS-tests/Linux98-PCM.hdm
Scripts/test-rs-linux98 --pcm --disk out/RS-tests/Linux98-PCM.hdm \
  --schedulers --repeat 5
Scripts/test-rs-linux98 --pcm median --cache out/RS-tests/linux-inputs \
  --write-disk out/RS-tests/Linux98-Median.hdm
Scripts/test-rs-linux98 --pcm median --disk out/RS-tests/Linux98-Median.hdm \
  --schedulers --repeat 5
```

- 各プロセスは同じ仮想アドレスに置いた2ページを交互に読み書きする。親の値が変わっていないこと、各プロセスの最終サンプル全体から求めた32ビットの照合値が[別実装の計算結果](build.py)に合うこと、全CPUで処理したことを確認する。
- `PCM jobs` 行の `ticks` はゲストの `times(2)` で、プロセスの作成から最後の回収までを測る。`mask` は処理開始時に読み取ったAPIC IDの和集合を10進表記したもの。処理中の割り込みやCPUの切り替えも含む。
- スクリプトの `median` はMacでの所要時間。開始と終了をテキストVRAMで検出し、両端の画面を含む `run_frame` の時間だけを合計する。起動、試験コードによる照合、ログ出力を除く。両端にそれぞれ最大1フレーム分の前後の処理が入る。CPUブーストや高倍率でフィルタ処理が数フレームに収まる場合は誤差が大きい。
- `parallel user streams` は全試験中にユーザーモードでアドレスが変わる処理をまとめて実行した回数のうち、Macで並列実行に渡した回数を示す。`filter graphs` は開始・終了を含む区間に限定し、ユーザーモードでデータページを使う分岐処理のうち、並列実行に渡して結果を確定した件数と確定した総数を示す。どちらもLinuxで起動したCPU数や同時に動いたMacのコア数とは異なる。`--schedulers` ではタイマー、CPU、RAM、画像、音声がフレームごとに一致することも確認する。

## 構築と制約

[入力一覧](inputs.txt) に取得元と SHA-256 を記載した。古い [Debian](https://www.debian.org/distrib/archive.html) の i386 用 GCC 2.95 などはホストへインストールしない。ビルド時だけ、Alpine のカーネルと一時 RAM ファイルシステムを使い、ディスクもネットワークも接続しない QEMU の i386 環境で [build.sh](build.sh) を実行する。起動検証を実行するのは NP2A-RS。カーネル、ツール、ディスクをリポジトリや配布アプリに含めない。生成したイメージはローカル試験用で、Linux/98 等の第三者コードを含む。

Linux/98 のブートセクタが BIOS の INT 1Bh と INT 1Fh で読み込む範囲を広げ、起動ヘッダーの `code32_start` で [load.S](load.S) に制御を渡す。この小さなローダーが ROMFS を 6 MiB に移して元の展開ルーチンを呼ぶ。ルートは `/dev/ram0`。フロッピーを直接ルートとして試した際は、この版の `drivers/block/floppy.c` が 0090h からの飛び飛びの I/O ポートを `request_region(..., -5, ...)` で予約し、1 ポートずつ解放して失敗した。`kernel/resource.c` は予約時と同じ範囲・属性を要求する。再オープン時は `Floppy io-port 0x0090 in use` で停止した。このため標準の試験ではカーネル内の FD ドライバーを無効にした。試験範囲には BIOS による FD 起動を含み、Linux の FD ドライバー、HDD インストール、一般的なディストリビューションの稼働は含まない。

倍率 1 の約 2.46 MHz では 2 CPU 起動中に `arch/i386/kernel/smpboot.c` の `synchronize_tsc_bp` から `div64` に入ってゼロ除算を確認した。`one_usec` を 4 クロック単位で切り捨て、4 MHz 未満では 0 になり得る。倍率 2、8、16、96 で動作を確認した。このカーネルで SMP を試す場合は倍率 2 以上を推奨する。

## 高い倍率での再現と切り分け

2.4576 MHz 基準で倍率 407、2 CPU の起動時に `Freeing unused kernel memory` の直後に CPU 0 が `c019edd0` で停止した。自動、インタープリタ、逐次スケジューリングのいずれも 240 フレームだった。`System.map` でこの位置は `init_idle` であり、起動後に解放される `[c0198000, c01a4000)` に含まれていた。診断ビルドで CPU 1 が `free_initmem` に入った後、CPU 0 が `cpu_idle` 経由で `init_idle` を呼んだときには先頭 12 バイトがゼロに変わっていた。

Linux 2.4.7 の `init/main.c` はこの競合を避けるため `rest_init` を通常のテキスト領域に置くが、`arch/i386/kernel/process.c` の `cpu_idle` から呼ぶ `kernel/sched.c` の `init_idle` には `__init` が付いている。[Kip Walker の LKML への報告](https://lkml.iu.edu/0203.0/1036.html) は MIPS の事例で、x86 への影響にも言及している。比較用オプションはこの属性だけをビルド用の一時コピーで外す。`System.map` で関数が解放範囲から外れたことを必ず確認する。RS でゲストの命令やメモリを書き換える処理はない。

```sh
# どちらも同じ入力、検査プログラム、CPU 数と倍率で試す
Scripts/test-rs-linux98 --disk out/RS-tests/linux98.hdm --cpus 2 --multiplier 407
Scripts/test-rs-linux98 --cache out/RS-tests/linux-inputs --keep-idle \
  --cpus 2 --multiplier 407 --write-disk out/RS-tests/linux98-keep-idle.hdm
```

7fb7dac の検証では比較用カーネルの `init_idle` は `c01109a8` に移動し、倍率 204、256、320、384、407、501、512 の各 1、2、4、8 CPU が合格した。競合は割り込みと実行順序に依存するため、上記の停止が別の版で同じ倍率に出るとは限らない。通常は標準カーネルの倍率 16 で試す。

同じ倍率 407 の 1 CPU では別の問題が発生した。`MOVD` の直後にタスクが切り替わり、`CR0.TS=1` のまま `STMXCSR` が直前のプロセスの `1f80h` を保存した。`FIST` が起こした `#NM` の後に本来の `3f80h` に戻っていた。`0074` で `STMXCSR` と `LDMXCSR` が正しい時点で例外を出すよう修正した。`Scripts/test-rs-cpu` の `LAZY` では、同じ命令の再試行、保存先が先に変更されないこと、予約ビット、OSFXSR と EM も検査する。
