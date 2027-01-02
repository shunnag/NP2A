# EGC・GDC の修正は何を根拠にしたか

[パッチ番号と試験手順](../../Patches/NP2kai/review.md#画面入力) · [DOS 用の比較プログラム](dos.md)

NP2A 0.86.104.260905.24 とその後の表示関係を対象にしています。PC-98 本体での観測、GDC 単体の波形、NEC の仕様、技術書の解説、NP2A での再現試験を分けて記します。NP21/W とのソース比較や、NP2A の 108 構成の合格も、実機の動作とは区別します。

## 実機で観測された垂直同期

[NP21/W の実機調査・表 1](https://simk98.github.io/np21w/docs/vsync.html)からの抜粋です。割り込みを禁止した状態で GDC のステータスと割り込みコントローラの要求ビットを繰り返し読みます。数値はループの回数で、約 1 回の読み取り差があります。同じ行でどの値が近いかを見ます。割り込み処理が実際に始まる時刻や外部端子の波形は測っていません。

| 機種 | GDC ビット 5 が 1 になる | 0 に戻る | IRQ2 要求 | 割り込み位置 |
| --- | ---: | ---: | ---: | --- |
| BX2 | 4,963 | 5,045 | 4,963 | 開始 |
| Xa10/K（24 kHz） | 7,725 | 7,868 | 7,725 | 開始 |
| Xa10/C | 8,544 | 8,702 | 8,702 | 終了 |
| Xe10/4 | 11,030 | 11,224 | 11,225 | 終了 |

同期幅と割り込み位置の測定をもとに、[0163](../../Patches/NP2kai/0163-gdc-vsync-pulse.md) では垂直帰線のうち同期パルス中だけビット 5 を立て、報告の多い開始側で IRQ2 を要求します。ビルド 24 の後に [0227](../../Patches/NP2kai/0227-gdc-vsync-irq-edge.md) で、Xa10/C、Xe10/4、Xe10/C4 の報告に合わせた終了側も選べるようにしました。外部信号とビットの極性が逆という説明は、調査者が資料と測定を照合した結論です。24 kHz の NP2A では 440 行中 8 行で約 1.82% です。`N98` の `SYNC` はパルス幅の比較に使えますが、IRQ2 の位置は測りません。

### 同じプログラムによる修正前後の比較

上記調査で配布された `VSIRRCHK.COM` をそのまま使い、[FreeDOS(98) の一時複製](dos.md#vsirrchk-で同期と割り込み要求を比べる)で測定しました。次は NP2A の値です。24 kHz、IA-32 の 8 倍、μPD7220、2.5 MHz で、十六進の出力を十進に直しています。

| 版 | ビット 5 が 1 になる | 0 に戻る | IRQ2 要求 | 1 の間の読み取り割合 |
| --- | ---: | ---: | ---: | ---: |
| .23 | 2,775 | 3,034 | 2,775 | 8.54% |
| .24 | 3,001 | 3,052 | 3,001 | 1.67% |
| .24 ベースの RS（0.8.172 対応） | 3,001 | 3,052 | 3,001 | 1.67% |
| 0227 適用後、開始（標準） | 3,001 | 3,052 | 3,001 | 1.67% |
| 0227 適用後、終了 | 3,000 | 3,049 | 3,049 | 1.61% |

- **.23 から .24 で変わったのはパルス幅です。** 割合は `(LOW − HIGH) / LOW` です。実機報告では BX2 が 1.63%、Xa10/K が 1.82%。ループ内の分岐で 1 回にかかる時間は変わるので、正確な時間比やクロック精度の証明には使えません。
- .23、.24、.24 ベースの RS で IA-32・80286・V30、両 GDC、2.5・5 MHz、CPU 倍率 1、2、3、4、6、8、12、16、24、32、48、64、96 の 156 条件を調べました。割合は .23 の 8.51〜9.26% から .24 の 1.61〜1.86% に変わりました。.24 と RS は全条件で 3 項目の値が一致しました。
- **IRQ2 は修正前から開始側です。** .23 の IA-32・12 倍の 4 条件は HIGH より 1 回早く、ほかは同じ回でした。GDC の次に PIC を読むため、同じループの両読み取りの間に状態が変わることがあります。測っているのは PIC の要求で、CPU がハンドラに入る時刻や画面への出力遅延は分かりません。

### 同期終了時に IRQ2 を要求する

[移植時の注意と測定条件（英語）](../upstream-reports/32-gdc-irq-edge.md)

「画面」の「垂直同期割り込み（IRQ2）」で「同期終了時」を選ぶか、対象のマシンの INI に `VSIRQEND=true` を指定します。
既定値は「同期開始時」です。同期開始時に設定を読み、パルス中に変更した場合は次のパルスから反映します。
GDC の型番やゲストの機種 ID からは決めません。
[NP21/W rev108β8 の配布ソース](https://simk98.github.io/np21w/download.html)では、
`pccore.c` の `GDC_VSYNC_IRQ_ON_FALL` でビルド時に切り替えます。既定は 0（開始時）です。

- 同じ 156 条件で比べると、開始側では .24 とすべての読み取り値が一致しました。終了側は 152 条件で LOW と同じ回、残り 4 条件（IA-32 の 2 倍）では LOW の 1 回前に要求が出ました。
- [機器試験](../../Tests/CoreBench/Devices/gdc.inc)では、設定を変えても画面表示中、同期前、同期中、同期後の各区間のクロック数は同じです。同期中の設定変更と保存・復元も検査します。
- 同期中に 64h へ書いて再許可した場合は、次に指定の変化が来たときに IRQ2 を要求する実装です。この再許可のタイミングについては実機での裏付けがありません。

## μPD7220AD の出力波形

[PC-9801F の ROM にあった初期値の報告](https://diarywind.com/blog/e/nec-7220-init-params.html)と
[PC-98 から取り外した μPD7220AD の測定](https://diarywind.com/blog/e/nec-7220-sync-format.html)を参照しました。
後者は単体のチップをマスターとして動かし、同期信号と映像を消す信号をオシロスコープで比べたものです。
[NP2A の 24 kHz の初期値](../../Sources/NP2Core/patched/io/gdc.c)も同じ `10 4E 07 25 07 07 90 65` です。

| 区間 | 設定からの計算 | 測定報告 |
| --- | ---: | ---: |
| 水平同期の直前 | 10 文字分で 3.800 µs | 約 3.80 µs |
| 水平同期の直後 | 8 文字分で 3.040 µs | 写真のカーソル間隔 3.040 µs |
| 垂直同期の直後 | 25 行で 1.007 ms | 本文は約 1.01 ms、写真は 1.016 ms |

21.0526 MHz、1 文字 8 ドットで計算しました。1 行は表示 80、同期前 10、同期 8、同期後 8 の計 106 文字分で約 40.28 µs です。
水平の前後を区別すると、SYNC の第 5 引数は後ろの余白です。[0164](../../Patches/NP2kai/0164-gdc-blanking-clock.md) ではこの箇所の注記を訂正しました。
NP2A がステータスのビット 6 に反映するのは水平帰線の合計 26 文字分です。前後を入れ替えても合計は変わらず、個別の出力端子の波形を再現したとは言えません。

[走査の試験](../../Tests/CoreBench/Devices/gdc.inc)は、垂直方向の表示 400 行、同期前 7 行、同期 8 行、同期後 25 行の各境界が
フレーム先頭からの計算値と CPU の 1 クロック未満の差で一致するかを検査します。単体の波形から PC-98 の IRQ2 の位置、
μPD72020 の動作や EGC との連携は分かりません。

- NP2A で CPU の基準 2.4576 MHz、8 倍にしたとき、同期前、同期中、同期後は順に 5,543、6,335、19,799 クロックでした。同期後は約 1.007 ms です。
- 検査の感度を調べるため、一時ビルドで同期前後を 25 行と 7 行に入れ替えました。96 倍で同期幅は 76,025 クロックのままでしたが、新しい検査では同期開始と終了のずれを両方検出しました。

### 表示幅の変更中に保存した場合

[0228](../../Patches/NP2kai/0228-gdc-restore-clock.md) は、NP2A で同じ場面を続けた場合と、保存してから復元した場合の差を修正します。実機で SYNC の変更が反映される時点は未確認です。

- 上の 24 kHz・8 倍の条件で、垂直同期中に 62h・60h から表示を 80 文字から 78 文字に変更し、後ろの余白を 2 文字増やしました。1 行の長さは 106 文字のままです。
- 60h・A0h の両方で、6,335 クロック中 120 クロックでビット 6 が異なりました。最初の差は同期開始から 584 クロック後です。ビット 5 は一致しました。
- 修正後は 2 種の GDC と IRQ2 の両設定で差が消えました。[回帰試験](../../Tests/CoreBench/Devices/gdc.inc)では、続く画面で幅が 78 文字になること、μPD72020 で同時に指定した 440 行から 438 行への変更も反映されることを確認します。

### 帰線の境界で IN 命令が終わる場合

[NEC の説明書の付録 E](https://www.bitsavers.org/components/nec/uPD7220/uPD7220-uPD7220A_User_Manual_Dec85.pdf#page=83)では、
初代 μPD7220 のステータスビット 6 は水平帰線を示します。μPD7220A では SYNC の第6引数の VH で垂直帰線にも切り替えられます。
NP2A の機種設定は μPD7220 と μPD72020 の2種類で、μPD7220A 単独の設定はありません。

[0229](../../Patches/NP2kai/0229-gdc-raster-edge.md) では、同じクロックで 60h と A0h を各々2回読み、
内部イベントの処理前後で値が変わる問題を修正しました。IA-32 の IN 命令はポートを読む前にクロックを消費するため、
命令の途中で同期の境界に達することがあります。

- 垂直同期の開始と終了でビット 5 が食い違った回数は 216 回中 216 回から 0 回に減りました。
- μPD72020 で VH を 1 にすると、垂直帰線の開始と終了でビット 6 の食い違いが 120 回中 120 回から 0 回に減りました。

いずれも [NP2A 内の比較](../upstream-reports/34-gdc-raster-edge.md) です。実機の IN 命令がバスのどの時点で信号を取り込むかは未確認です。

FreeDOS(98) の `VSIRRCHK.COM` で、13 倍率、3 CPU、2 GDC、2 クロック、IRQ2 の両設定を比べました。
312 条件のうち 308 条件で 3 つの読み取り番号が一致しました。V30 の 96 倍で IRQ2 を同期終了にした 4 条件だけ、
同期開始の検出が 14659 回目から 14660 回目に変わり、IRQ2 と同期終了はともに 14918 回目のままでした。
この差は境界とちょうど一致する場合の判定だけを戻すと消えます。読み取り回数から実機の時間差は求められません。

## EGC と GRCG

- [0196・モード変更の禁止](../../Patches/NP2kai/0196-egc-mode-gate.md)　[NEC『PC-9800シリーズ テクニカルデータブック HARDWARE』193–194 頁](https://vtda.org/docs/computing/NEC/PC-9800TechnicalDataBookHARDWARE%2BOCR_1993.pdf#page=204)では、6Ah の変更許可中だけ拡張モードを切り替えられます。修正前は、禁止中の操作で読み戻し用の値だけが変わり、その後の正規の切り替えまで無視することがありました。[『PC-9801 Bible』表 3-3](https://vtda.org/books/Computing/Programming/PC-9801Bible_%E6%9D%B1%E4%BA%AC%E7%90%86%E7%A7%91%E5%A4%A7%E5%AD%A6.pdf#page=435)には 09A0h の選択値 07h が現在のモード、08h が変更許可とあります。
- [0195・プレーンの保護](../../Patches/NP2kai/0195-gdc-charger-planes.md)　[同データブック 191–193 頁](https://vtda.org/docs/computing/NEC/PC-9800TechnicalDataBookHARDWARE%2BOCR_1993.pdf#page=202)によると、7Ch の下位 4 ビットは 1 で対象の色面を無効にし、EGC の互換モードは GDC からも使えます。青を保護したときに元の `C35Ah` が `5A5Ah` に化けたのは NP2A の修正前の例です。初期の GRCG だけを搭載した基板にはそのまま当てはめられません。
- **未確認**　GDC から 1 ワードを書くときの EGC 内部シフトの進み方や、読み出しを伴う演算のバス上の値は、実機での切り分けが必要です。[『PC-9801 Bible』456 頁](https://vtda.org/books/Computing/Programming/PC-9801Bible_%E6%9D%B1%E4%BA%AC%E7%90%86%E7%A7%91%E5%A4%A7%E5%AD%A6.pdf#page=458)も拡張レジスタの説明に著者の推定を含むと断っています。

**実機での注意**　拡張モード解除の前に 04A0h へ FFF0h を設定する指定があります。旧版の `N98 /C` はこの操作を省いていたため、実機では第 7 版以降を使います。対象は EGC と 09A0h の状態読み出しがある PC-9821 で、標準のテキスト DOS、チャージャ停止、EGC 互換モードから始めます。[実装](../../Tests/CoreBench/DOS/figures.inc)は書き込み禁止と許可を両方向で試し、読み値を順に 0、1、1、0 と予測します。互換モードの描画で保護を試す検査で、拡張モードでのシフト回数は測りません。

### NP21/W との比較

[NP21/W rev108β8 の x64 版](https://simk98.github.io/np21w/download.html)を CrossOver 上で動かし、NP2A の IA-32 コアと同じ FreeDOS(98) 起動ディスクを複製して使いました。
N98 第12版で μPD7220・μPD72020 と 2.5・5 MHz を組み合わせ、NP21/W では `GRCG_EGC` を初期値の 2 と 3 で試しました。以下の差は両設定で再現しました。

| 読み取った値 | NP2A | NP21/W |
| --- | --- | --- |
| `/C` で 09A0h から順に読んだ値 | 0、1、1、0（`06`） | 1、1、0、0（`0C`）。転送前に中止 |
| `/L` の斜線を描いた後の位置、2.5 MHz ／ 5 MHz | `7ED900100020` ／ `7F2900100020` | 両方 `7E8800000000` |
| `/X` のマスク、μPD7220 ／ μPD72020 | `FFFFFF1F00FC` ／ `3CC33C0300C0` | 両方 `FFFFFF1F00FC` |
| `/G` の RDAT | `9966A55A` | `00000000` |

NP21/W では変更禁止中も読み戻し値が変わります。公開ソースの `io/gdc.c` でも、6Ah の処理で許可を調べる前に、09A0h が参照する `mode2` を更新しています。
`/B /H /E /V` では GDC の応答待ちが時間切れになり、EGC の転送値や縦送りの結果は得られませんでした。
これは[エミュレータ間の比較](../upstream-reports/24-gdc-figures.md#freedos98-comparison)です。実機の動作は上記の資料と分けて確認する必要があります。

### 合成と横長転送の所要時間

[ReC98 の実機測定と NP21/W の測定](https://rec98.nmlgc.net/blog/2025-09-10#xfade-res-2025-09-10)から、幅 320 画素の値を抜粋しました。
NP2A の行だけが[今回の測定](dos.md#rec98-で-egc-と-grcg-の所要時間を比べる)です。数値は垂直同期で数えたフレーム数で、小さいほど短時間です。

| 機種・設定 | 4 面合成<br>EGC 最適化 | EGC 1 行ずつ | GRCG + CPU | CPU のみ | 横長転送<br>GRCG で REP MOVS |
| --- | ---: | ---: | ---: | ---: | ---: |
| PC-9801DS/U2、i386SX 16 MHz | 3.82 | 5.35 | 5.52 | 5.66 | 7.89 |
| PC-9821Na7、Pentium 75 MHz | 1.13 | 1.31 | 1.84 | 1.77 | 掲載なし |
| NP21/W、16 MHz | 掲載なし | 掲載なし | 掲載なし | 掲載なし | 3.60 |
| NP2A、15.9744 MHz | 1.6302 | 2.7005 | 2.8021 | 3.0104 | 3.6125 |
| NP21/W、66 MHz | 0.40 | 0.71 | 0.68 | 0.72 | 0.85 |
| NP2A、66.3552 MHz | 0.3997 | 0.7057 | 0.6719 | 0.7214 | 0.8406 |

- [合成](https://github.com/nmlgc/ReC98/blob/master/Research/blitperf/xfade.cpp)は 320 × 400 画素の 4 面分です。最適化版は VRAM の余りに複数行をまとめて置き、EGC と `REP MOVSW` で転送します。1 行版はこの行数を 1 に制限します。
- [横長転送](https://github.com/nmlgc/ReC98/blob/master/Research/blitperf/wide.cpp)は 1 ビット画像の公称 320 × 5,120 画素分です。合成とは単位が異なります。両試験とも [経過フレーム数](https://github.com/nmlgc/ReC98/blob/master/Research/blitperf/blitperf.cpp)を使います。たとえば 66.3552 MHz の最適化版では 307 ÷ (48 × 16) です。
- 公開表と今回の試験で実行ファイルの種類、反復回数、入力画像がすべて同じかは未確認です。NP2A の IA-32 で周波数を近づけても、PC-9801DS/U2 のバスや命令ごとの所要時間までは再現できません。
- 切り分けのため 15.9744 MHz、`xfade386 /s 8 /d 12` で GRCG・EGC の待ちだけを一時的に 0 にすると、最適化版の 96 回分は 157 から 121 フレームに短縮し、CPU のみは 289 のままでした。通常 VRAM の待ちだけを 0 にすると、それぞれ 103、173 になりました。既定値は変えていません。

[『PC-9800シリーズ テクニカルデータブック』の読み方](https://vtda.org/docs/computing/NEC/PC-9800TechnicalDataBookHARDWARE%2BOCR_1993.pdf#page=38)と
[PC-9801DS/CS の表](https://vtda.org/docs/computing/NEC/PC-9800TechnicalDataBookHARDWARE%2BOCR_1993.pdf#page=48)では、標準 RAM、ROM、I/O などの待ち時間を区別しています。
[GRCG の説明](https://vtda.org/docs/computing/NEC/PC-9800TechnicalDataBookHARDWARE%2BOCR_1993.pdf#page=202)は動作中に CPU が待つとしていますが、この表から VRAM や EGC の待ち時間は求められません。
[『PC-9801 Bible』451 頁](https://vtda.org/books/Computing/Programming/PC-9801Bible_%E6%9D%B1%E4%BA%AC%E7%90%86%E7%A7%91%E5%A4%A7%E5%AD%A6.pdf#page=453)には、GRCG の RMW では読み出しと書き込みが必要で、タイルレジスタの設定時間にも機種差があるという説明があります。

短い測定では起動条件もそろえます。15.9744 MHz の横長転送で実行名を `WIDE386` から `R98` に短縮すると、最初の幅 32 の 1 方式で合計 119 が 120 になり、残る 79 件は同じでした。1 フレームの差をそのまま描画速度の差とはみなせません。

ここで分かるのは CPU からの転送を含む所要時間です。画素の正しさ、EGC の先読み回数、GDC から EGC へ直接書く場合の動作は別に調べる必要があります。

## GDC の命令と表示

| パッチ | 資料で確認できること | NP2A の検査と残る課題 |
| --- | --- | --- |
| 0157–0159、0209 | [μPD7220/7220A の読み書きと FIFO](https://www.bitsavers.org/components/nec/uPD7220/uPD7220-uPD7220A_User_Manual_Dec85.pdf#page=55)、[μPD7220A の 16 バイト FIFO](https://ftpmirror.your.org/pub/misc/bitsavers/components/nec/_dataBooks/1989_NEC_Intelligent_Peripheral_Devices_Data_Book.pdf#page=107)、[CSRR の 5 バイト](https://ftpmirror.your.org/pub/misc/bitsavers/components/nec/_dataBooks/1989_NEC_Intelligent_Peripheral_Devices_Data_Book.pdf#page=137) | `N98 /G` で位置、マスク、連続転送を確認。FIFO を処理する速さや満杯時の超過書き込みは実機未照合です。 |
| 0160 | [μPD72020 の WMASK](https://ftpmirror.your.org/pub/misc/bitsavers/components/nec/_dataBooks/1989_NEC_Intelligent_Peripheral_Devices_Data_Book.pdf#page=141)と[アドレス拡張](https://ftpmirror.your.org/pub/misc/bitsavers/components/nec/_dataBooks/1989_NEC_Intelligent_Peripheral_Devices_Data_Book.pdf#page=148) | `N98 /X` は対応機専用。GDC のワード内の保護と EGC の色面の保護は別の機能です。 |
| 0161、0164 | [ステータスの同期と帰線の区別](https://ftpmirror.your.org/pub/misc/bitsavers/components/nec/_dataBooks/1989_NEC_Intelligent_Peripheral_Devices_Data_Book.pdf#page=107)、[VH による切り替え](https://ftpmirror.your.org/pub/misc/bitsavers/components/nec/_dataBooks/1989_NEC_Intelligent_Peripheral_Devices_Data_Book.pdf#page=113) | 描画待ちの桁あふれと走査時間の丸めを修正。コマンドごとの処理時間と CPU の待ち時間の実測は残っています。 |
| 0193–0194、0197–0201 | [FIGS の初期値と線の判定式](https://www.bitsavers.org/components/nec/uPD7220/uPD7220-uPD7220A_User_Manual_Dec85.pdf#page=38)、[図形の指定](https://www.bitsavers.org/components/nec/uPD7220/uPD7220-uPD7220A_User_Manual_Dec85.pdf#page=44) | [短い斜線と次の点](../upstream-reports/24-gdc-figures.md)を `N98 /L` で確認。[矩形・円弧・文字](../upstream-reports/25-gdc-areas.md)は座標から別計算。特殊な円弧の終点や複数ビットのマスクは要実測です。 |
| 0208、0210–0212 | [μPD7220A の RESET と行幅の上位ビット PH](https://ftpmirror.your.org/pub/misc/bitsavers/components/nec/_dataBooks/1989_NEC_Intelligent_Peripheral_Devices_Data_Book.pdf#page=112)、[μPD72020 との互換性](https://ftpmirror.your.org/pub/misc/bitsavers/components/nec/_dataBooks/1989_NEC_Intelligent_Peripheral_Devices_Data_Book.pdf#page=141) | [行幅の試験](../upstream-reports/27-gdc-reset-pitch.md)で描画と表示を区別。PH を描画の縦送りにも使うこと、機種ごとのリセット配線は実機未確認です。 |
| [0226](../../Patches/NP2kai/0226-gdc-sync-pitch.md) | [NEC の μPD7220A 資料 3-14 頁](https://ftpmirror.your.org/pub/misc/bitsavers/components/nec/_dataBooks/1989_NEC_Intelligent_Peripheral_Devices_Data_Book.pdf#page=113)で第2引数は表示幅から 2 を引いた値です。[同 3-17 頁](https://ftpmirror.your.org/pub/misc/bitsavers/components/nec/_dataBooks/1989_NEC_Intelligent_Peripheral_Devices_Data_Book.pdf#page=116)は RESET と SYNC でも行幅が設定されると明記しています。 | PITCH を 96 にした後で表示幅を 40 にすると、行幅が 40 に戻ります。[入出力と画素の検査](../upstream-reports/27-gdc-reset-pitch.md#active-width-and-pitch)で確認。第2引数までで中断した場合の反映時期は実機未照合です。 |
| 0213–0214、0220–0223 | [NEC の文字属性とカーソル](https://vtda.org/docs/computing/NEC/PC-9800TechnicalDataBookHARDWARE%2BOCR_1993.pdf#page=182)、[合成例](https://vtda.org/docs/computing/NEC/PC-9800TechnicalDataBookHARDWARE%2BOCR_1993.pdf#page=190) | [カーソルの形](../upstream-reports/28-text-cursor.md)や[文字・色の変更](../upstream-reports/30-attribute-scanout.md)直後の再描画を検査。単色合成の色別のしきい値や文字表示を切った場合は未確定です。 |

## EGC の先読み

[ReC98 の実機とエミュレータの比較](https://rec98.nmlgc.net/blog/2023-03-05)では、CPU が VRAM からワード単位で転送するとき、転送元の開始ビットが転送先より大きいと、1 回読んだだけでは先頭に書き込まれないと報告されています。各行の先頭を 1 ワード余分に読むと転送できます。記事の実機別の速度表からは、この挙動を調べた機種の範囲までは分かりません。

[`N98 /E` 第8版](../../Tests/CoreBench/DOS/egc.inc)は [『PC-9801 Bible』461–462 頁](https://vtda.org/books/Computing/Programming/PC-9801Bible_%E6%9D%B1%E4%BA%AC%E7%90%86%E7%A7%91%E5%A4%A7%E5%AD%A6.pdf#page=463)の開始位置・長さの指定を使います。次の数値は NP2A の青プレーンで得た値です。実機で同じプログラムを使った測定結果はまだありません。

| 転送元 → 転送先、長さ | CPU が行う操作 | NP2A の結果 |
| --- | --- | --- |
| 6 → 3、29 画素 | 1 ワード読み、すぐに書く。先頭に必要な 13 画素のうち 10 画素だけが揃う | `first=C35A` と初期値が残る |
| 6 → 3、29 画素 | 各行で 1 ワード先読みしてから読み書き 2 組。行間で設定を変えない | 1 行目 `694B 2ACF`、2 行目 `BD44 13F8` |
| 3 → 6、23 画素 | 先読みなしで読み書き 2 組 | `ctrl=2D5A3CA7`。両端の範囲外のビットを保持 |

実行条件と復元範囲は [DOS 検査の説明](dos.md)を参照してください。この試験で確認できるのは CPU のワード転送です。GDC の FIGD や WDAT による拡張モードのシフト回数は別途測定が必要です。

## GDC から EGC への転送

[『PC-9801 Bible』464 頁](https://vtda.org/books/Computing/Programming/PC-9801Bible_%E6%9D%B1%E4%BA%AC%E7%90%86%E7%A7%91%E5%A4%A7%E5%AD%A6.pdf#page=466)では、EGC を通すと GDC の書き込み前の読み取り値が 0 になると説明しています。[第8版の `N98 /B`](../../Tests/CoreBench/DOS/bus.inc) はこの説明と、複数の点を含む書き込みでシフトが進む量を別々に調べます。[`/C` の実行条件](dos.md)を守り、出力全体を保存します。

1. EGC を書き込みデータの転送に設定し、転送元と転送先の開始位置を 0、長さを 68 画素にします。最初のワードを各面とも `5A39`、後続を 0 にします。
2. CPU の 1 ワード書き込みを対照に、GDC の FIGD での SET と、WDAT の 4 演算を 1 回ずつ別の試行で測ります。GDC のマスクは `9005`。4 点を有効にし、CPU から見ると `09A0` に相当します。
3. VRAM の読み取りや EGC の再設定を挟まず、後続の 5 ワードに CPU で `FFFF` を書きます。各試行でチャージャを切って結果を読み、元の 4 面を復元・再読します。

NP2A の先頭は CLEAR だけが `0000`、ほかは `09A0` でした。後続は全試行で `FFFF FFFF FFFF 00F0 FFFF` です。最初に 16 画素進むと 52 画素が残り、4 番目は 4 画素だけが書き換わります。4 点を 1 点ずつ 4 回書くと仮定した場合は 1 番目に現れます。

第 12 版では 84 画素、後続 6 ワードでも同じ試験を行います。結果は `/` の右に続きます。
NP2A では後続の 5 番目が `00F0` でした。両試行で同じワード数だけ進んだと仮定し、
後続の何番目が部分書き込みになったかを組み合わせます。

| 最初の操作で進んだワード数の候補 | 68 画素 | 84 画素 |
| ---: | ---: | ---: |
| 0 | 5 | 6 |
| 1 | 4 | 5 |
| 4 | 1 | 2 |
| 5 | 5 | 1 |
| 6 | 4 | 6 |

例えば 0 と 5 は 68 画素で同じでも、84 画素で区別できます。30 で一周するため、0 と 30 は区別できません。
先頭語が一致しない、後続の `00F0` が各組 1 個ではない、残りがすべて `FFFF` にならない場合は、
[読取ツール](dos.md#実機の観測値を-np2a-と比べる)で `?` と表示します。

NP2A 上だけで、CPU の書き込み回数を 0〜31 回に変えた試験用プログラムを 32 通り実行し、
各記録の `advance` が回数を 30 で割った余りと一致しました。実機でこの手順を試した記録は未取得です。
`N98:OK` は BUS の値の一致を保証しません。実機では長さによって進み方が変わる可能性もあるため、元の全行を保存してください。

## DGD と縦送り

[NEC の μPD7220A 資料 3-17〜18 頁](https://ftpmirror.your.org/pub/misc/bitsavers/components/nec/_dataBooks/1989_NEC_Intelligent_Peripheral_Devices_Data_Book.pdf#page=116)は、FIGS 第3引数のビット6を文字・図形混在モードの描画用 GD と説明しています。[『PC-9801 Bible』146 頁](https://vtda.org/books/Computing/Programming/PC-9801Bible_%E6%9D%B1%E4%BA%AC%E7%90%86%E7%A7%91%E5%A4%A7%E5%AD%A6.pdf#page=148)での表記は VECTW の DGD です。表示領域の設定とは別のビットです。

- **他機種の実測**　[Epson QX-10 の報告](https://github.com/mamedev/mame/pull/12943)では、混在モード、PITCH 80 の WDAT で縦送りが半分になる説明と整合します。
- **PC-98 の互換性情報**　[Windows 3.0A の時計](https://github.com/86Box/86Box/issues/9348)に対し、[86Box](https://github.com/86Box/86Box/pull/9353)と[MAME](https://github.com/mamedev/mame/pull/17094)で同じ作者が図形モードの点描画にも半分の縦送りを採用しました。[ePC-9801 の 2023年1月24日付の記録](https://takeda-toshiya.my.coocan.jp/pc9801/index.html)では、ほかの変更も同時に入っています。いずれも PC-98 実機での命令別の測定値ではありません。

第9版の [`N98 /H`](../../Tests/CoreBench/DOS/dgd.inc) で、DGD を 0 と 1 にした結果を左右に並べます。[実行条件](dos.md)に従い、`SYNC 54D.2` と `DGD` の4行を残します。標準の図形モードで BIOS が設定した PITCH を使います。

| 行 | 記録する値 |
| --- | --- |
| FIGD・GCHRD | 縦の2点。青プレーンの開始位置と、そこから 20、40、80 ワード先の順に4語。 |
| WDAT | 2語を下向きに書いた後の同じ4か所。 |
| RDAT | 読み出した2語。先頭は `8181`。次が `4242`、`2424`、`1818` なら縦送りは順に 20、40、80。 |

`@` の後は次のアドレス6桁とマスク4桁、`+` の後は4か所以外で書き換わった語数です。RDAT は入力全体の変化を数えます。開始位置は `007F40`。2回進んで `007F68`、`007F90`、`007FE0` なら、1回あたり順に 20、40、80 ワードです。観測値は DOS 側の合否に含めません。PC-98 実機での照合は未実施です。

NP2A の内蔵 BIOS では、4 命令とも DGD の両側が同じです。2.5 MHz なら次のアドレスは `007F90`、5 MHz なら `007FE0` でした。3 CPU、3 媒体、2 GDC、2 クロック、3 倍率の 108 条件で照合しました。エミュレータ内だけで開始位置を 1 ワードずらすと、8 試行のうち変更した試行だけで差を検出しました。

## 実機と照合したい結果

`/H` と `/B` の出力は [`Scripts/test-core-dos --read-n98`](dos.md#実機の観測値を-np2a-と比べる) で比較できます。DGD では VRAM と次のアドレスから独立に縦送りを求めます。BUS は青以外の面にだけ現れた差も表示します。

次は NP2A での結果です。実機の記録には本体の末尾型番、GDC クロック、水平周波数、DOS、検査プログラムの版と実行引数を添えます。画面を比べる場合はテキスト出力と表示中の写真を分けて残します。

- `N98 /L`　傾き 3/12 の線を 6 点で止めると、先頭の 2 ワードが `0300h`、`00F0h`。続けて点を打つとマスクが `0010h` から `0020h` へ進みます。
- `G98 /V3`　PITCH を 128 に設定。修正前の 2.5 MHz では VRAM が合っていても表示が青一色になり、54 条件すべてで 207,018 画素が違いました。修正後は 5 MHz を含む 108 条件で一致しました。
- `T98 /V`　同じ文字メモリのまま表示条件を変えます。旧版で 5 枚目は 20,341 画素、7 枚目は 3,087 画素に差が出ました。修正後は 8 画面とも 108 条件で一致しました。
