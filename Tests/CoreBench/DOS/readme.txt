N98 7   PC-9800 DOS 検証プログラム
Copyright (c) 2027 shunnag  MIT License

実行例
  N98                   CPU、メモリ、GDC の同期を検査
  N98 > RESULT.TXT       画面出力を保存 (同名の出力先は上書き)
  N98 /F /G /W           下記オプションを組み合わせる

PC-98 の DOS で実行してください。通常はオプションを付けずに始めます。
N98 自体は既定ではファイルを書きません。DOS や ROM は含みません。
  /F  動作する 80287 以降の x87 があるときだけ指定します。
  /P  動作する 80387 以降の x87 が必要です。/F の後に剰余、指数、
      18 桁 BCD、円周率の丸めを検査します。
  /W  DOS 3 以降。現在のディレクトリに N98TEST.TMP を新規作成し、
      64 KiB を書き、再度開いて全体を照合します。
      16 か所の境界と末尾を順不同で読み直してから削除します。
      同名ファイルがあると失敗します。書き込み用の作業ディスクで
      試してください。強制終了した場合はファイルが残り得ます。
  /D  固定ディスクから起動した DOS 用。INT 1Bh の拡張 SENSE (84h)
      と相対アドレスに対応する機種で使います。書き込みはしません。
      先頭を 2 通りで読み、先頭と最終セクタを VERIFY します。
      最終トラックの範囲外も指定し、エラー時の AH を END に表示。
      DA は起動装置、B+C+HS はセクタ長、シリンダ数、ヘッド数、
      1 トラックのセクタ数を 4、4、2、2 桁で並べたものです。
      FD 起動では HDD skip と出ます。/W とは独立しています。
  /R  1 トラック 8 セクタ、1 セクタ 1024 バイトの標準 2HD で起動し、
      同じ FD を入れたまま実行してください。読み取り専用です。
      先頭の面の ID を 17 回読み、面ごとのデータと両面を一度に
      読んだ結果を比較します。照合 (VERIFY) でメモリが変化しない
      こと、片面の末尾を 1 バイト超すと失敗することも調べます。
      HD+CHRN は照合後の ST0 のヘッドビットと次の ID を表します。
      標準は 0000010103、END は 30。固定ディスクでは FDD skip。
      ID 異常は AH、CX、DX を表示します。/W は別に書き込みます。
  /G  640 x 400 ドットの標準プレーン画面に切り替えます。画面外の
      青プレーン 8 バイトで GDC を検査します。画面モードと一部の
      描画設定は元に戻りません。テキスト DOS から実行してください。
  /L  /G と、斜線の途中で止めて次の点を打つ試験をします。青の
      末尾 768 バイトを退避し、検査後に戻します。
  /C  16 色、EGC と 09A0h の状態読み出しに対応する PC-9821 用。
      標準のテキスト DOS で、チャージャが停止し EGC が互換モードの
      ときだけ使用します。/G と、モード変更の禁止、プレーンの保護を
      検査します。第 7 版は拡張モード解除前に 04A0h へ FFF0h を書き、
      この設定を残します。実機で /C に旧版を使わないでください。
      各プレーンの表示範囲外 1 ワードを復元してチャージャを切ります。
      タイル設定は残ります。状態を読めないと /C の描画前に失敗します。
  /X  /G に加えて uPD72020 の WMASK を検査します。実機は対応機種
      に限ります。最後に書き込み保護を解除し、通常の形式に戻します。

SHIFT は CL の 0～255 を使い、レジスタと奇数番地のワードを
キャリー付きで回転します。first は最初に不一致が出た回数です。
FFFF なら一致です。PUSH SP の差から次の動作を想定します。
  差 0002 (V30)     RCL32=0028 SHL33=0000 SAR255=FFFF sum=3D67
  差 0000 (286 以降) RCL32=0081 SHL33=0002 SAR255=FFFF sum=FE74

出力は 16 進数です。t は ARTIC (307200 Hz) の経過カウントです。
N/A は計時できない場合です。約 54.6 秒で一周します。
SYNC の high は 8 周期中に垂直同期が立っていた合計カウントです。
SCAN の H と V は 8000h 回のうち該当ビットが立っていた回数です。
左 4 桁が 60h、右 4 桁が A0h です。読み取りの位相で変わります。
正常終了 0、検査の不一致または I/O エラー 1、引数やメモリ不足 2。
比較の際は機種、CPU、GDC と周波数、画面モード、DOS、常駐ソフト、
ディスクの種類、オプションと出力全体を記録してください。

N98 without options runs read-only CPU, RAM and display timing probes.
SHIFT checks all CL counts against a one-bit model. The first
mismatching count appears in first. FFFF means both rotations match.
Expect sum=3D67 on a V30 and FE74 on a 286 or later.
/F requires a working 287 or newer. /P adds 387+ tests for remainders,
exponents, packed decimal and pi. It includes the /F checks.
/W creates a new 64 KiB N98TEST.TMP in the current DOS directory,
checks the file sequentially, seeks and reads again, then removes it.
/D checks a fixed boot disk via INT 1Bh (extended SENSE, absolute
and relative READ, VERIFY and one out-of-range VERIFY). It never
writes. FD boot skips this check. END gives AH on the expected error.
/R reads the boot 2HD floppy (8 x 1024 bytes per track). Leave it
inserted. Checks 17 IDs, single vs multi-track reads, VERIFY and
a transfer one byte past the track. Expect HD+CHRN=0000010103 with
END=30. Fixed disks skip /R. Only /W creates a file.
/G changes video mode to planar 640 x 400 and tests off-screen VRAM.
/L adds a partial line and a chained dot. /C adds EGC mode and plane
checks for a PC-9821 with 16 colours and 09A0h readback. Both include /G.
Use /C only from standard text DOS with the charger off and EGC in
compatible mode. Version 7 writes FFF0h to 04A0h before clearing Ex.
The mask and tile data persist. Avoid /C on hardware with earlier kits.
/X also changes the uPD72020 write mask. Display settings may persist.
Times are hexadecimal 307200 Hz ARTIC ticks. See the full guide at
https://github.com/shunnag/NP2A/blob/main/Docs/en/dos.md
