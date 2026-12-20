# PC-98 版 Linux で複数 CPU の動作を確かめる

[Linux/98 の 2.4.7 用パッチ](https://www.kmc.gr.jp/projects/linux98/v2.4/index.html)を、対応する [Linux 2.4.7](https://cdn.kernel.org/pub/linux/kernel/v2.4/) に適用する。独自のカーネル修正は行わない。PC-98、Pentium Pro、SMP、ローカル APIC、I/O APIC、GDC 端末を有効化している。1 枚のディスクで 1、2、4、8 CPU を順に起動できる。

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

`--cache` だけを指定すれば保存済みの入力からオフラインで再ビルドする。`--disk` では QEMU も不要。アプリで試す場合は PC-9821、内蔵 BIOS、`RS (IA-32)`、メモリ 32 MiB、倍率 16、希望する CPU 数を選び、FDD 1 に作成した HDM を挿してリセットする。操作は不要。結果が出たら試験プログラムは待機する。ディスクを外してからリセットすると普段の起動に戻せる。

## 何を検証するか

- OS は BIOS ROM 内の MP テーブルと `NEC98` バスを認識し、追加 CPU を自力で起動する。ホスト側でも起動数、オンライン状態、CPU 間割り込みを確認する。
- [init.c](init.c) が `/proc/cpuinfo` の数と CPUID の数を照合し、その 2 倍の子プロセスを作る。子がユーザーモードで読んだ APIC ID の和集合を検査する。8 CPU なら `CPL3 mask = 255` が必要。
- 親子の同一仮想アドレスで 4 ページのコピーオンライト、整数計算の既知解、プロセス切り替えをまたぐ x87、XMM7、MXCSR を検査する。各 CPU の `/proc/interrupts` で `LOC` のタイマー割り込みも確認する。1 CPU の構成は APIC を使わない。
- ローダーは 640×400 の通常モードに合わせて起動パラメーターの行数を 25 にする。この版の `arch/i386/boot/pc9800/bootsect.S` は 0501h のハイレゾビットが 0 だと `AX=0A10h` で INT 18h を呼び、`setup.S` が 30 行と判断することがある。実際に 8 CPU で合格表示が画面外に出た。試験では `TIOCGWINSZ` で 80 桁 25 行も確認する。
- GDC テキスト VRAM 内の `RS LINUX98 PASS CPUs=` と上記の値を読み、同じ CPU 数・クロックで各フレームの記録と最終メモリの検査値を比較する。`--schedulers` は逐次、同一ホストスレッドでの一括処理、GCD、専用スレッド、自動を比較する。標準倍率で複数 CPU の並列指定時にはユーザーモードの並列処理も必須とする。自動指定では、並列化の費用が見合わない区間は逐次実行する。

## 構築と制約

[入力一覧](inputs.txt) に取得元と SHA-256 を記載した。古い [Debian](https://www.debian.org/distrib/archive.html) の i386 用 GCC 2.95 などはホストへインストールしない。ビルド時だけ、Alpine のカーネルと一時 RAM ファイルシステムを使い、ディスクもネットワークも接続しない QEMU の i386 環境で [build.sh](build.sh) を実行する。起動検証を実行するのは NP2A-RS。カーネル、ツール、ディスクをリポジトリや配布アプリに含めない。生成したイメージはローカル試験用で、Linux/98 等の第三者コードを含む。

Linux/98 のブートセクタが BIOS の INT 1Bh と INT 1Fh で読み込む範囲を広げ、起動ヘッダーの `code32_start` で [load.S](load.S) に制御を渡す。この小さなローダーが ROMFS を 6 MiB に移して元の展開ルーチンを呼ぶ。ルートは `/dev/ram0`。フロッピーを直接ルートとして試した際は、この版の `drivers/block/floppy.c` が 0090h からの飛び飛びの I/O ポートを `request_region(..., -5, ...)` で予約し、1 ポートずつ解放して失敗した。`kernel/resource.c` は予約時と同じ範囲・属性を要求する。再オープン時は `Floppy io-port 0x0090 in use` で停止した。このため標準の試験ではカーネル内の FD ドライバーを無効にした。試験範囲には BIOS による FD 起動を含み、Linux の FD ドライバー、HDD インストール、一般的なディストリビューションの稼働は含まない。

倍率 1 の約 2.46 MHz では 2 CPU 起動中に `arch/i386/kernel/smpboot.c` の `synchronize_tsc_bp` から `div64` に入ってゼロ除算を確認した。`one_usec` を 4 クロック単位で切り捨て、4 MHz 未満では 0 になり得る。倍率 2、8、16、96 で動作を確認した。このカーネルで SMP を試す場合は倍率 2 以上を推奨する。
