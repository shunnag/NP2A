N98 12  PC-9800 DOS 検証プログラム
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
  /V  第 10 版から。チャージャを切った標準プレーンのテキスト DOS 用。
      画面外 VRAM を使う表示や常駐ソフトは避け、中断しないでください。
      青の 7D7Eh-7F81h (516 バイト) を退避して、転送と復元を照合。
      /E 併用時は /C と同じ対応機種・開始条件で 4 面を使用します。
      タイルと EGC の設定は残ります。画面モードは切り替えません。
      VR は順に転送なし、RAM 同士、RAM から青、青同士、青の塗りつぶし。
      /E では TDW、RMW、EGC も続きます。各 128 ワードを 256 回。
      base は計時の負担。設定・解除を除く合計時間から引いていません。
      check はこの順のビット (0-7)、restore は復元後の不一致。正常は 00。
      第 11 版で RAM 計時が 000100h などのときの N/A 誤表示を修正。
      第 10 版で N/A が出た場合はこの版で測り直してください。
  /G  640 x 400 ドットの標準プレーン画面に切り替えます。画面外の
      青プレーン 8 バイトで GDC を検査します。画面モードと一部の
      描画設定は元に戻りません。テキスト DOS から実行してください。
  /L  /G と、斜線の途中で止めて次の点を打つ試験をします。青の
      末尾 768 バイトを退避し、検査後に戻します。
  /H  第 9 版から。/G と、GDC の縦送りを調べます。標準テキスト
      DOS でチャージャを切って使います。青プレーン末尾 768 バイト
      を戻して再読します。図形文字の拡大を解除し、描画設定は残ります。
      DGD の各行は左が 0、右が 1。FIGD、GCHRD、WDAT では先頭から
      0, 20, 40, 80 ワード先の順に 4 語を表示します。RDAT は読み出した
      2 語です。2 語目が 4242, 2424, 1818 なら縦送りは順に 20, 40, 80。
      @ に続く 6 桁は次のアドレス、4 桁はマスク。+ は観測位置以外で
      変化した語数です。RDAT は入力全体を調べます。値は合否の対象外。
  /C  16 色、EGC と 09A0h の状態読み出しに対応する PC-9821 用。
      標準のテキスト DOS で、チャージャが停止し EGC が互換モードの
      ときだけ使用します。/G と、モード変更の禁止、プレーンの保護を
      検査します。第 7 版から拡張モード解除前に 04A0h へ FFF0h を書き、
      この設定を残します。実機で /C に旧版を使わないでください。
      各プレーンの表示範囲外 1 ワードを復元してチャージャを切ります。
      タイル設定は残ります。状態を読めないと /C の描画前に失敗します。
  /E  第 8 版から。/C と同じ対応機種・開始条件でのみ使います。
      /G は実行せず、CPU から EGC の先読みを検査します。
      640 x 400 の表示範囲外を各プレーン 32 バイト退避して復元し、
      チャージャを切ります。EGC のレジスタ設定は残ります。
      NP2A では EGC first=C35A rows=694B2ACFBD4413F8 ctrl=2D5A3CA7。
      青の値を表示し、4 プレーンを照合します。不一致時は青・赤・
      緑・輝度各 16 ワードを通した先頭からの番号と値を示します。
  /B  第 8 版から。/C と同じ条件で /C に加えて GDC から EGC への
      転送を観察します。/E と同じ範囲も復元します。設定は残ります。
      第 12 版の BUS は 68 画素と 84 画素の結果を / で区切ります。
      各組は最初の結果と、続けて CPU で書いた 5 または 6 ワード。
      NP2A では後続の 4 番目と 5 番目がそれぞれ 00F0 です。
      青と違う面は p01 赤、p02 緑、p03 輝度として追加します。
      実機で違う値が出ても検査は続行します。
      表示が流れる場合は未使用の名前を選び、出力を保存してください。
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
/H adds four DGD pairs to /G. Start in text DOS with the charger off.
Restores and rechecks 768 blue bytes. Resets zoom. Save all four lines.
The left and right samples use DGD=0 and 1. Each shows the words at
offsets 0, 20, 40 and 80 (two returned words for RDAT), then @address
and mask, then +changed words outside the four offsets (all words for
RDAT). Values are observations. No stride is required for N98:OK.
/L adds a partial line and a chained dot. /C adds EGC mode and plane
checks for a PC-9821 with 16 colours and 09A0h readback. Both include /G.
Use /C only from standard text DOS with the charger off and EGC in
compatible mode. N98 7 and later write FFF0h to 04A0h before clearing
Ex. The mask and tile data persist. Avoid /C with earlier kits.
/V (version 10) requires standard planar text DOS and the charger off.
Avoid off-screen VRAM users. Do not interrupt. It saves and restores
516 bytes at 7D7Eh-7F81h on blue. Add /E only under its prerequisites
to exercise all four planes. Tile and EGC settings persist.
VR shows empty, RAM copy, RAM to blue, blue copy and blue fill.
With /E it also reports TDW, RMW and EGC. Each transfer uses 256
blocks of 128 words. Raw times exclude setup and include overhead.
check bits 0-7 follow that order. restore flags failed restoration.
Both should be 00. N98 checks overlap on two ARTIC word ports.
N98 11 fixes spurious N/A for RAM totals such as 000100h.
If N98 10 reported N/A, repeat the measurement with this version.
/E (version 8) requires the same hardware and initial state as /C.
It checks aligned CPU transfers and EGC prefetch without running /G.
It restores 32 off-screen bytes per plane, leaves the charger off
and changes EGC registers. The output shows blue. On a mismatch,
word is the first differing index across B, R, G, I (16 words each).
/B includes /C and requires the same hardware and starting state.
It also uses and restores the /E region. EGC settings persist.
BUS separates the 68- and 84-pixel trials with a slash. Each group
shows the first result followed by five or six CPU writes. Planes
that differ from blue are p01 red, p02 green and p03 intensity.
Use redirection to a new file for long output. BUS is observational.
/X also changes the uPD72020 write mask. Display settings may persist.
Times are hexadecimal 307200 Hz ARTIC ticks. See the full guide at
https://github.com/shunnag/NP2A/blob/main/Docs/en/dos.md
