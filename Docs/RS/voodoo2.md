# PC-9821の仮想Voodoo2とSLI

**NP2A-RSのPC-9821で使えます。** [マシン設定、Windowsの準備、自作ドライバの導入](rs3d.md)から始めてください。通常の2D画面を残したまま3D専用カードを追加します。初期設定は0枚です。ここでは実機資料、ゲスト側の検査と、ホストで再現できる試験をまとめます。

Windowsでの導入方法は、[Direct3D 7](windows2000-xpdm.md)と[Direct3D 8](windows2000-dx8.md)で異なります。DOSのPC/AT用ソフトは[別の試験用コアでのGlide走行試験](glide-at.md)を参照してください。

## 自作ドライバで動かした画面

| [RSDEMO.EXE](../../Guest/Windows2000/Voodoo2/demo.c) | [RSDX7.EXE](../../Guest/Windows2000/Voodoo2/dxdemo.c) | [RSTEX.EXE](../../Guest/Windows2000/Voodoo2/texdemo.c) |
|:---:|:---:|:---:|
| [![RS3Dで描いたリングと正八面体](../images/rs3d-torus.png)](../images/rs3d-torus.png) | [![Windows 2000でDirect3D 7とRS3Dを組み合わせた惑星の描画](../images/rs3d-direct3d7.png)](../images/rs3d-direct3d7.png) | [![回転する立方体の透視補正付きテクスチャ](../images/rs3d-texture.png)](../images/rs3d-texture.png) |

3枚ともWindows 2000 SP4の実行中に、SLIの2枚から読み出したRGB565を合成したPNGです。左から順に140、33、26枚目。ゲスト側でカーソルや文字を重ねず、デスクトップも取り込みません。[RS3D.SYS](../../Guest/Windows2000/Voodoo2/rs3d.c)は通常版のRSコアで動作します。

下の診断画像には、以前からある非配布の試験ドライバRSV2を使いました。これは試験用CPUIDで起動を制限し、決められた図形の検査に使います。

[![Windows 2000ゲスト上のRSV2試験。2 CPU、PCI 00:0C.0と00:0D.0、800×600、RGB565。格子の上に水色と橙のリング。下端はテクスチャと走査線のテストパターン](../images/rs-win2000-voodoo2.png)](../images/rs-win2000-voodoo2.png)

上はゲスト内の診断プログラムがWindowsのGDIに描いた画面です。先に見出しのない画像をXe10へ表示し、エミュレータが取得した画面をRGB565に戻して**480,000画素、差分0**を確認しました。その後でWindowsが返したOS、CPU数、スロット、CRC32を上部に重ねています。見出し以外の部分が変わらないことも検査します。リングの色は物体の違いです。下中央の細い縞だけが、担当する走査線の偶奇を色分けしています。

## 実機で組める構成

[I-O DATAのGA-VD IIシリーズ](https://www.iodata.jp/products/graphics/gavd2.htm)にはPC-9821Rv20が対応機種に含まれています。メモリ容量の等しいカード2枚、PCIスロット2個、SLIケーブルを使います。1024×768はSLI時のモードです。カード長は220 mmで、シャーシ内の空きと配線も確認が必要です。Windowsのデスクトップ用に別途2D画面を残し、3D表示へ切り替えます。メーカーの対応OSは95・98・NT 4.0で、NTはGlideに限られます。ここからWindows 2000のマルチプロセッサ対応までは判断できません。

試験対象は12 MB版の1枚構成と2枚構成です。各カードにフレームバッファ4 MiBとテクスチャメモリ4 MiB×2を独立に用意します。両方が同じ三角形とテクスチャを受け取り、主側は偶数行、従側は奇数行だけを書きます。テクスチャは複製されるため、1枚から24 MiBを連続して使う構成ではありません。ゲストCPUの数とカードの数は独立です。

## 2つのWindows用ドライバを識別する

| 入手元とファイル | Windows 2000のINF | 読み取れたこと |
|---|---|---|
| [The Retro Webの3dfx 12MB Voodoo2](https://theretroweb.com/expansioncards/s/3dfx-12mb-voodoo2) の `v2-w2k-1-02-00-beta.exe` | `Voodoo2.inf`、`121A:0002`、MEDIA | キット1.02.00。INFのDriverVerは2000-03-02、1.00.01。Glide 2.56.00.0459、Glide 3.03.00.0670、OpenGL ICD 1.0.0.0508 |
| 提供の `vdb1403.exe`、[I-O DATA GA-VDB16/PCI](https://www.iodata.jp/products/graphics/gavdb16.htm) | `GAVDBW2K.INF`、`121A:0003`、Display | 2000-05-17。Bansheeの2D・3D一体型。0004と0005はコメント行。添付READMEにPC-9821で内蔵画面と併用する手順あり |

Voodoo2用は `fxgpio.sys`、`fxptl.sys`、`ntremap.sys` を列挙します。キットの説明にWindows 2000はありますが、PC-98・SLI・2 CPUの組み合わせの保証やDirect3Dの記載は確認できませんでした。[3dfx Archiveの一覧](https://3dfxarchive.com/voodoo2.htm)とも版と日付を照合しました。Banshee用をこの2枚に割り当てることはできません。Bansheeを別途試す場合はVGA互換レジスタ、2D転送、画面制御、WindowsのDisplayドライバの実装が別に必要です。

2つの配布ファイルはローカルで展開して資料を確認しました。提供元の実行ファイルを起動せず、ドライバやファームウェアをリポジトリに含めていません。[識別スクリプト](../../Scripts/inspect-3dfx-drivers)は対象版のSHA-256を照合し、圧縮ファイルからINFと説明書だけを取り出します。I-O DATAの二重LHaを読む場合は7-Zipの `7zz` か `7z` が必要です。

```sh
Scripts/inspect-3dfx-drivers /path/to/v2-w2k-1-02-00-beta.exe /path/to/vdb1403.exe
```

### Windows自身が選ぶ候補

両キットのINFだけを読み取り専用の検査用FDに載せ、Windows 2000 Professional SP4の複製から[SetupDiBuildDriverInfoList](https://learn.microsoft.com/en-us/windows/win32/api/setupapi/nf-setupapi-setupdibuilddriverinfolist)を使いました。[ゲスト側](../../Tests/RS/Voodoo2/match.h)はまず各INFを開いてクラスを確認します。次に1つのINFと1つの実在するデバイスインスタンスに検索を限定し、`SPDIT_COMPATDRIVER` で候補を列挙します。返されたファイル名とハードウェアIDも確認します。

| Windowsに列挙されたPCI機器 | Voodoo2.inf | GAVDBW2K.INF |
|---|---:|---:|
| `00:0c.0` 121A:0002 | 1件 | 0件 |
| `00:0d.0` 121A:0002 | 1件 | 0件 |

カード1枚でも同じ結果でした。`00:0c.0` だけが列挙され、Voodoo2用が1件、Banshee用が0件です。この試験では候補の選択やインストールは行いません。両カードとも未構成のままです。INFの一致で確認できるのはWindowsが候補として認識するところまでです。ドライバを実際に起動した結果は[描画APIの試験](#windows-2000でのドライバと描画apiの試験)で説明します。

```sh
# PCIで起動できるHDIを指定。PCIなしで導入した場合は --prepare-pci を追加する
Scripts/test-rs-voodoo2 --hdi "$pci_disk" --llvm-mingw "$llvm" \
  --match-drivers /path/to/v2-w2k-1-02-00-beta.exe /path/to/vdb1403.exe
```

`--match-drivers` は `--draw` と同時に使えません。元のEXEとドライバ本体はWindowsへ渡しません。Bansheeの実装は含まれていません。

## Windows 2000でのドライバと描画APIの試験

検査対象はPC-9800版Professional 日本語版 SP4＋KB891861 v2、MPS 2 CPU、64 MB、Xe10、86音源です。検証専用の複製で、デバイスの列挙、ドライバの起動、APIからの描画、読み戻しを順に調べました。Windows、3dfxのキットや導入後の環境はリポジトリにもアプリにも含めません。

| 経路 | 確認した範囲 |
|---|---|
| 3dfxのWindows 2000用キット1.02.00 Beta | 1枚およびSLIで機器を認識。Glide 2と3で初期化・ウィンドウのオープン・描画・バッファ交換を確認。単色三角形、RGB565の市松模様、深度判定、連続描画を試験 |
| OpenGL | 3dfx側のライブラリを明示的に選ぶ試験。色と奥行きをクリアし三角形を描画。偶奇各行の読み戻しと交換後の画面を照合。システム全体のOpenGL切り替えは未検査 |
| DirectDraw 7 | [非表示機器も含めた列挙](https://learn.microsoft.com/en-us/windows/win32/api/ddraw/nf-ddraw-directdrawenumerateexa)、サーフェスの作成、緑の塗りつぶし、ロックと読み戻しに成功 |
| Direct3D 7 | Windows標準のRGBデバイスで128×96の青い背景に赤い三角形。中央は `F800`、隅は `001F`。3dfxのキット導入後も列挙はソフトウェア1件、ハードウェア0件。RS3D導入時も同じ |
| RS3D | 仮想ボード専用のWDMドライバ。ドライバ自身がPCI機器を確認し、FIFO・描画面・深度面・SLIを設定。両機器の問題コードは0。Direct3D 7の座標変換と照明を使う場合も、描画には専用APIを呼ぶ |

上表ではデスクトップをXe10で表示しました。別に、[自作の表示ドライバを使ったDirect3D 7 HAL](windows2000-xpdm.md)では、1枚とSLIの両方でハードウェアデバイスが1件増え、インデックス付き描画とZ16が動作しました。通常のRS3D用ディスクにはこの表示ドライバを入れません。

1枚では640×480と800×600、SLIではさらに1024×768を試しました。3dfxのライブラリを使う小規模な試験では、1枚の10画面で3,590,400画素、2枚の12画面で5,163,264画素を幾何学的に独立に計算し、色の差分は0でした。三角形と格子などに限った結果です。市販ゲーム、全機能や実機と同じ丸め精度の保証はありません。

OpenGLはWindows側の解像度も合わせます。800×600のデスクトップで640×480を開くと縦方向に120行ずれました。先に640×480に切り替えた場合は全307,200画素が一致しました。SLIで1024×768を使う場合、検証したXe10はその解像度の16ビット設定を拒否しました。Windows側を1024×768・256色にしてから開くと、Voodoo2側ではRGB565で786,432画素が一致しました。Windows側の設定と3D側の色深度は別です。

### テストを自分で実行する

[PCI対応の複製](windows2000-pci.md)とLLVM-MinGWを用意します。HDIは管理者の自動ログオンで800×600・16ビットのデスクトップが表示され、増設カードのドライバが未導入のものを指定します。最初のコマンドにはWindowsが不要です。

```sh
Scripts/test-rs-voodoo2 --asan --textures --verify-metal
hdi="/path/to/Windows 2000 PCI.hdi"
llvm="/path/to/llvm-mingw"
Scripts/test-rs-voodoo2 --hdi "$hdi" --llvm-mingw "$llvm" --cards 0 --directx
Scripts/test-rs-voodoo2 --hdi "$hdi" --llvm-mingw "$llvm" --cards 1 --rs3d --verify-metal
Scripts/test-rs-voodoo2 --hdi "$hdi" --llvm-mingw "$llvm" --cards 2 --rs3d --verify-metal \
  --rs3d-png /tmp/rs3d.png --rsdx7-png /tmp/rsdx7.png --rstex-png /tmp/rstex.png
```

`--directx` はWindows自身の [DirectDrawとDirect3D 7の試験](../../Tests/RS/Voodoo2/directx.h)です。`--rs3d` は通常、終了後に破棄するコピーに自作ドライバを入れ、[無効な座標・バッファ長・深度・偶奇行](../../Tests/RS/Voodoo2/rs3d-guest.h)を検査します。署名確認は、このドライバ名・日本語のウィンドウタイトル・ボタンが一致した場合に限り、カードの枚数まで応答します。RSDEMOの420枚、RSDX7とRSTEXの各240枚についてデモごとの重複を検査し、デスクトップに戻してDirectXの試験を実行します。画像出力先には未使用の名前を指定します。これらの試験では3dfxのファイルを使用しません。

[再起動した複製を残す場合](rs3d.md#設定済みの複製を自動で作る)に限り `--save-rs3d-hdi` で出力先を指定します。導入用と再起動後の検査用のフロッピーを分け、後者にはINF・SYSを入れません。`python3 Tests/RS/Voodoo2/test-copy.py` で、既存ファイル、原本の変更、起動の失敗、保存前の変更などがある場合の中止も検査します。

### RS3D 0.2のテクスチャ転送

[ゲストAPI](../../Guest/Windows2000/Voodoo2/client.h)では、`rs3d_mode` で両方のボードを設定し、`rs3d_texture` で256×256のRGB565を主側に送ります。SLIではPCIのスヌープで従側も受け取ります。`rs3d_texvertex` は画面上のX・Y、0〜1のZ、逆数Wとテクセル単位の座標を受け取り、S・Tにあらかじめ逆数Wを掛けます。`rs3d_texdraw` はパケット3で画像を貼ります。描画中に画像を変更せず、テクスチャの差し替えと頂点色への復帰はFIFOが空になったところで行います。

[WDM](../../Guest/Windows2000/Voodoo2/board.h)はカーネル内で浮動小数点演算を使いません。データ長、三角形数、全頂点、逆数Wと座標の範囲を先に検査します。テストでは短い転送、画像のない描画、従側への送信、余分なデータ、逆数Wが0、Sが範囲外、TがNaNの命令を拒否しました。直前の赤、転送後の水色、再転送後の黄色、頂点色に戻した赤を読み戻し、デバイスを開き直した後に前の画像を再使用できないことも確認しました。

ドライバ内では、連続した画像と各三角形の頂点を [WRITE_REGISTER_BUFFER_ULONG](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/nf-wdm-write_register_buffer_ulong) で転送します。画像はレベル0の32,768ワードです。1個の三角形につき、頂点色だけなら12ワード、テクスチャだけなら18ワード、Direct3Dで両方を使うときは21ワードを送ります。長さを先に検査し、FIFOの通知は全データを書いた後に行います。

独立三角形を送る[パケット3](https://people.freedesktop.org/~anholt/specs/3dfx/voodoo2.pdf#page=125)は頂点数を4ビットで表します。三角形の順序と頂点の並びを維持したまま、15頂点（5個）までを1パケットに収めます。Direct3D 7の「Tiles」では486個の三角形を98パケットで送ります。[ゲストの検査](../../Tests/RS/RS2D/XPDM/observe.inc)では、両カードが処理した三角形とパケットを別々に数えます。24組を描いたSLI試験では、1個ずつ送ったときと全画素が一致しました。ゲストの垂直帰線の回数は奥行きなしで156回から155回、Z16ありで162回から160回でした。

下表は5個ずつまとめる前の測定です。[Direct3D 7の試験](windows2000-xpdm.md)で、SLI、640×480、テクスチャ付き486三角形を16回描画し、WDMの呼び出しをゲストの時刻カウンタで挟みました。奥行きなしとZ16を各8回実行し、16個を昇順に並べた9番目の値です。ゲストの命令コストの比較で、実機の時間やMacのフレームレートには換算できません。

| 処理 | 1ワードずつ | 連続転送 |
|---|---:|---:|
| 画像の送信 | 3,948,223 | 432,464 |
| 描画命令の送信 | 1,644,505 | 538,514 |

## PCIへの連続書き込み

Windows 2000では `WRITE_REGISTER_BUFFER_ULONG` が `REP MOVSD` でカードにデータを送ります。[パッチ0128](../../Patches/NP2kai/0128-rs-voodoo2-movsd.patch)は、RSで読み書きの権限とページ表の参照・更新ビットを確認済みの範囲だけ、RAMからの転送をまとめます。送信元・宛先のページ境界、割り込みや例外のタイミング、消費するゲストのクロックは維持します。

[転送側](../../Sources/NP2Core/rs/voodoo2/upload.h)では、16バイト以上の整列した範囲を、手動で実行開始を通知するFIFOの空きか、連続したテクスチャ領域に書き込みます。SLIでは対象の全カードで条件を満たすまで書き込みません。FIFOの重複、折り返し、並べ替えが必要なアドレス、対応外のレジスタは従来の1ワードごとの処理に任せます。

```sh
Scripts/test-rs-voodoo2 --benchmark-upload --textures --verify-metal
```

[CPUからの比較試験](../../Tests/RS/Voodoo2/upload-live.inc)は80条件でレジスタ、クロック、TLB、ページ表、両カードの状態を照合します。M4 MaxでSLIの2枚に同じ128 KiBを転送すると、61組の中央値は4バイトずつで566.4 µs、一括で6.6 µsでした。ここで測るのは1命令のスレッドCPU時間です。[ゲストでのDirect3D 7の測定](windows2000-xpdm.md#pci転送をまとめたときの差)では描画や検査も含めて比較できます。

### PCIから見える描画統計

[仕様書の5.34〜5.39節](https://people.freedesktop.org/~anholt/specs/3dfx/voodoo2.pdf#page=62)をもとに、[各ボードの24ビットのカウンタ](../../Sources/NP2Core/rs/voodoo2/raster.h)をホストの累積統計から分離しています。三角形、入力画素、Z比較で除外した画素、出力画素を数え、全面塗りつぶしでは出力画素だけが増えます。クロマキーとアルファテストによる除外は未対応です。`nopCMD` のビット0で画素、ビット1で三角形のカウンタを消去できます。Metalで描いている間にゲストが統計を読むと、[部分読み出しを含めて](../../Sources/NP2Core/rs/voodoo2.c)その描画の完了を待ちます。

### 垂直帰線を待つ間のPCI書き込み

初期のGlideには、コマンドパケットを使わずPCI経由でレジスタに直接書くものがあります。[仕様書5.1節](https://people.freedesktop.org/~anholt/specs/3dfx/voodoo2.pdf#page=30)のSTATUSのビット30～28と[5.25節](https://people.freedesktop.org/~anholt/specs/3dfx/voodoo2.pdf#page=59)に従い、画面切り替え要求を最大7回まで数えます。表示中の面は垂直帰線で1回ずつ入れ替えます。待ち件数だけを増やすと、後から来た描画で未表示の面を上書きしてしまいます。

- [直接書き込みの処理](../../Sources/NP2Core/rs/voodoo2/posted.h)では、PCIとメモリのFIFOを有効にした場合、同期要求の後に来た書き込みを順に保持します。LFBとテクスチャはそれぞれ `fbiInit0` のビット11と12で選びます。部分書き込みの結合は処理する時点で行います。連続転送の高速経路も、処理待ちのデータを追い越せません。
- 1枚でもSLIでも、帰線時に表示面を確定してから、次の同期要求まで実行します。読み出しは現在のレジスタを参照します。パケット経由の命令は従来どおりカード内のコマンドFIFOから読み出します。
- [Glideの初期化](https://github.com/sezero/glide/blob/a07014523a3a927996ef3393e921175fdeb16592/glide2x/sst1/glide/src/disst.c#L113-L116)が指定する `0xE20000` はPCI転送時の不具合を避けるための書き込み先です。4番目のTMUはないので、これでテクスチャやFIFOが変わることはありません。

実装はダブルバッファ、同期間隔0の範囲です。待ち行列はカードごとに最大65,535件です。上限を超える書き込みや8個目の同期要求は受け付けません。PCIバスを占有する時間、メモリの調停、トリプルバッファは再現していません。Voodoo2を使った旧RSの保存状態は形式が異なります。更新前にゲストをシャットダウンしてください。

[単体試験](../../Tests/RS/Voodoo2/direct-test.inc)で7画面の順序、マスク付き書き込み、循環の境界、リセットを検査します。[本体の保存・復元試験](../../Tests/RS/Voodoo2/lifecycle.inc)では同期要求の間に1バイトずつ色を書き、保存・再開を挟んだ場合も2回の帰線で同じ色が見えることを確認します。

### 画面メモリへの直接書き込み

[仮想カードの LFB](../../Sources/NP2Core/rs/voodoo2/lfb.h) は、PCI 経由の書き込みと
コマンド FIFO のパケット 5 で[仕様書の 9 形式](https://people.freedesktop.org/~anholt/specs/3dfx/voodoo2.pdf#page=51)
を受け取ります。`lfbMode` の下位 4 ビットで次のように指定します。

| 値 | 1 回の 32 ビット書き込み | 1 行のバイト数 |
| --- | --- | ---: |
| 0、1、2 | RGB565、XRGB1555、ARGB1555 を 2 画素 | 2,048 |
| 4、5 | XRGB8888、ARGB8888 を 1 画素 | 4,096 |
| 12、13、14 | 上の形式 0、1、2 の 1 画素と 16 ビット深度 | 4,096 |
| 15 | 16 ビット深度を 2 画素 | 2,048 |

ビット 8 が 0 の場合、色と深度の書き込みマスク、比較、合成を省略します。
表示面は RGB565 で、ディザを使う場合は表示位置で量子化します。アルファ面を使うとき、
形式 2、5、14 はアルファ値を補助面に書き込み、形式 14 の深度は捨てます。
書き込み時のバイト反転、上下 16 ビットの交換、色の順序を個別に指定できます。
形式 4 と 5 では上下 16 ビットの交換を無視します。

読み出しは常に 1 行 2,048 バイトで、色の並び替えは補助面には適用しません。
上下 16 ビットの交換とバイト反転は専用のビット 15、16 で指定します。
下端が原点のときは行を反転してから SLI の担当カードを決めます。
[単体試験](../../Tests/RS/Voodoo2/lfb-test.inc)では 4 通りの色順、部分書き込み、
1 枚と SLI、補助面が収まらない場合、行をまたぐ不正なパケットの一括拒否を調べます。
色形式を変換する場合は画素単位で書き込んでください。1 バイトだけの更新は
RGB565 と深度の直接書き込みに限り、ディザを再適用せずに指定したビットを置き換えます。

### 16ビット表示での色の丸め

[fbzMode のビット8と11](https://people.freedesktop.org/~anholt/specs/3dfx/voodoo2.pdf#page=49)はRGBを合成した後の処理を選びます。無効なら下位ビットを切り捨てます。有効なら4×4または2×2の位置ごとのしきい値でRGB565に変換します。2×2には[他機種でのビデオメモリ試験を通したMAMEの値](https://github.com/mamedev/mame/blob/master/src/devices/video/voodoo_render.cpp)を使いました。PC-98の実機での照合は残っています。

単色の塗りつぶしと半透明描画以外でも、色補間やテクスチャと頂点色の積の下位ビットを最後まで保持します。[画素テスト](../../Tests/RS/Voodoo2/video-test.inc)では単色、頂点色、テクスチャの3通りで同じ色を作り、Z比較の有無、1枚とSLIの両方で期待する4×4のパターンと一致させています。SLIでもしきい値の行は合成後の走査線番号で決まります。ディザを要求した命令はCPUが描画します。

### 三角形の透明色とアルファマスク

PCI の仮想カードでは、`fbzMode` のビット 1 で透明にする色を指定できます。
[色の選択](https://people.freedesktop.org/~anholt/specs/3dfx/voodoo2.pdf#page=37) は
`fbzColorPath` のビット 1～0 に従い、補間色、テクスチャ、`color1` のいずれかです。
[比較回路](https://people.freedesktop.org/~anholt/specs/3dfx/voodoo2.pdf#page=60) は
照明、霧、半透明の合成より前の RGB 各 8 ビットを使います。

- `chromaRange` のビット 28 が 0 なら、`chromaKey` と完全に一致した色を除きます。
- 1 なら、成分ごとに `chromaKey` 以上 `chromaRange` 以下を調べます。
  ビット 24～26 で青、緑、赤の結果をそれぞれ反転できます。
  ビット 27 が 0 なら 3 成分すべて、1 なら 1 成分以上が該当した画素を除きます。

`fbzMode` のビット 13 は、アルファ合成に入る前の値の最下位ビットが 0 なら画素を除きます。
深度比較、透明色、アルファマスク、アルファ比較の順で、最初に不合格になった項目のカウンタだけを
更新します。色面と補助面には書き込みません。
[1 枚と SLI の試験](../../Tests/RS/Voodoo2/chroma-test.inc)では、乗算の前後で異なる色、
テクスチャ以外を表示する場合の色判定、アルファの反転と `FASTFILL` も確認します。
この判定を使う三角形は CPU で処理します。

### PCI経由のアルファ合成

[fbzMode のビット18と19](https://people.freedesktop.org/~anholt/specs/3dfx/voodoo2.pdf#page=49)に対応しました。
ビット18を立てると3枚目の面の下位8ビットが画素ごとのアルファ値になります。深度比較と同時には使えません。
FASTFILLは `zaColor` の上位8ビットを使います。三角形は合成前の値を読み、RGBとアルファを別々に書き込みます。
アルファ比較に失敗した画素はどちらも保持します。ビット18を落とすと、合成で参照する相手のアルファは255に戻ります。

RGBの係数は0～7と15、アルファの係数はZEROとONEです。ビット19を立てると、合成前にRGB565の色に位置ごとの補正をかけます。
[合成の式](../../Sources/NP2Core/rs/dither565.h)を[Windows用Glide](glide-windows.md)と共有し、
[MAMEの実装](https://github.com/mamedev/mame/blob/master/src/devices/video/voodoo_render.cpp#L1987-L2115)と照合しました。
入力が完全に不透明でも、補正後の白は255を超えるため、乗算と加算の後で範囲を制限します。

[レジスタ試験](../../Tests/RS/Voodoo2/direct-test.inc)は1枚とSLIの両方で部分クリア、書き込みマスク、アルファの飽和、深度面への切り替えを検査します。
[パケット3の試験](../../Tests/RS/Voodoo2/setup-test.inc)では描画と間引き、独立三角形・ストリップ・ファンの組み合わせで、RGBと深度またはアルファの43,008組を照合します。
PCIからのアルファ面操作はCPUで処理します。実機との差は未検証です。

### PCI経由の霧と合成の順序

[霧の設定](https://people.freedesktop.org/~anholt/specs/3dfx/voodoo2.pdf#page=42)を有効にした三角形では、
色合成の後、フレームバッファとのアルファ合成の前に[霧を計算](../../Sources/NP2Core/rs/voodoo2/fog.h)します。
合成先の係数15には霧をかける前の色を渡します。FASTFILLには霧をかけません。
PCIのVoodoo2ではこの経路をCPUで処理します。[Windows用Glide DLL](glide-windows.md#距離に応じた霧)は別の経路です。

濃さは補間したアルファ、Zの上位8ビット、Wの整数部、または[64項目の表](https://people.freedesktop.org/~anholt/specs/3dfx/voodoo2.pdf#page=64)から選べます。
表の位置にはテクスチャの座標と独立したFBIの1/Wを使い、深度バイアスも反映します。
差分の[上位6ビット](https://github.com/mamedev/mame/blob/master/src/devices/video/voodoo_2.cpp#L761)を使い、
符号と4×4ディザは[MAMEの計算順](https://github.com/mamedev/mame/blob/master/src/devices/video/voodoo_render.cpp#L1891-L1976)を参考にしました。
範囲外の濃さは0〜255に収めます。実機との一致は未確認です。

[試験](../../Tests/RS/Voodoo2/fog-test.inc)では1枚とSLIの両方で、定数の加算、複数パス、最後の表項目、アルファ比較と合成を調べます。
パケット1で表を設定し、パケット3でFBIとTMUに異なる1/Wを与えた場合も、直接レジスタに書いた場合と同じ4段階の色になります。

### Wバッファでの奥行き

手前と奥の判定にWを指定するソフトでは、テクスチャ用の1/Wと奥行き用の1/Wを別々に補間します。PCIの宛先がFBIだけなら奥行きだけを更新します。パケット3の `WB` と `W0` の両方を指定した場合も、後から受け取った `W0` はテクスチャにだけ使います。従来のZ比較とクリアは独立しています。

[仕様書5.20節](https://people.freedesktop.org/~anholt/specs/3dfx/voodoo2.pdf#page=49)と[MAMEの変換処理](https://github.com/mamedev/mame/blob/master/src/devices/video/voodoo_render.cpp)を参照しました。1/Wが1、1/2、1/4のときの深度は順に0、4096、8192です。CPU試験では各指数と仮数の区間の両端、バイアス、重ね描き、SLIの担当行を検査します。実機での負値と飽和境界の照合が残ります。

[仕様書5.20節の固定値比較](https://people.freedesktop.org/~anholt/specs/3dfx/voodoo2.pdf#page=50)では、`fbzMode` のビット20を立てると `zaColor` の下位16ビットを符号なしで深度と比較します。通過した画素には、補間したZまたはWを書き込みます。ビット16も立っている場合、書き込む深度に限り同じ下位16ビットを符号付きのバイアスとして加え、範囲内に収めます。[Glideのモード3と4](https://github.com/sezero/glide/blob/a07014523a3a927996ef3393e921175fdeb16592/glide2x/cvg/glide/src/gglide.c#L1382-L1409)はビット20を立て、ビット16を落とします。

仮想カードを有効にした保存状態には補間レジスタも含まれます。構造が異なる実験版の状態は読み込みを拒否します。更新前にゲストOSを終了し、更新後はディスクから起動してください。

### 8 ビットと 16 ビットのテクスチャ

仮想 Voodoo2 の[テクスチャ転送と読み出し](../../Sources/NP2Core/rs/voodoo2/texmap.h)で
扱う形式です。[仕様書の 81 ページ](https://people.freedesktop.org/~anholt/specs/3dfx/voodoo2.pdf#page=81)
に合わせ、各成分を 8 ビットに広げてからフィルタを掛けます。

| 1 画素 | 形式 |
| --- | --- |
| 8 ビット | RGB332、YIQ、アルファ、濃度、アルファと濃度を各 4 ビット、P8、A6R6G6B6 の色表 |
| 16 ビット | ARGB8332、AYIQ、RGB565、ARGB1555、ARGB4444、アルファと濃度を各 8 ビット、AP88 |

YIQ と AYIQ は各 TMU の 2 組の NCC テーブルから Y と符号付きの I、Q を取り出して
RGB に戻します。AYIQ の上位 8 ビットはアルファです。
8 ビット形式は旧アドレス方式と連続書き込みを扱います。32 ビットの書き込みでは
[幅が狭い行の末尾](https://people.freedesktop.org/~anholt/specs/3dfx/voodoo2.pdf#page=119)を
越えた分を捨てます。基準アドレスが負に回り込む場合も各 TMU の 4 MiB 内で循環します。

正方形と縦長・横長の 7 形状について、指定範囲の最大解像度の段を使います。
[Glide 2 の CVG 版](https://github.com/sezero/glide/blob/a07014523a3a927996ef3393e921175fdeb16592/glide2x/cvg/glide/src/ditex.c#L253-L301)
で各段に割り当てる領域は縦と横が最低 2 画素分あります。8×1 の次の段は
16 画素分先にあります。この余白は表示や転送の幅に含めません。
[tLOD](https://people.freedesktop.org/~anholt/specs/3dfx/voodoo2.pdf#page=83) で
偶数段と奇数段を分けたときは、その TMU にある段だけを数えて転送先を求めます。
[配置例 3](https://people.freedesktop.org/~anholt/specs/3dfx/voodoo2.pdf#page=118)
の横長 8:1、8 ビット色、偶数段で、基準値 0x0fbc0 から第 4 段の先頭を
バイト位置 0x80000 に置くことを確認しました。小さい段の余白は上記の Glide の値です。
描画の開始段がない場合は一段粗い方を選び、奇数段だけを置いて第 8 段を指定した場合は
第 7 段にとどめます。2 基を使った段間の補間は未対応です。

転送時のバイト反転と上位・下位 16 ビットの交換は、行端の切り詰めに先立って処理します。
一部のバイトだけを書き換えるときは転送前の順序で指定します。保存した色は読み出し時に
並べ替えません。同じ段の途中からの転送は可能です。FIFO の 1 パケットで複数の段をまたぐ
転送、画素ごとの自動 LOD、メモリへの直接書き込みは未対応です。

[複数の基準アドレス](https://people.freedesktop.org/~anholt/specs/3dfx/voodoo2.pdf#page=85)を
有効にすると、各 TMU は第 0、1、2、3〜8 段の 4 組を別々に配置できます。
[Glide の設定処理](https://github.com/sezero/glide/blob/a07014523a3a927996ef3393e921175fdeb16592/glide2x/cvg/glide/src/gtex.c#L1058-L1099)
は各組の先頭より前にある段の容量を引いてレジスタに書きます。転送と描画の両方で
選択した基準値にその容量を足します。偶奇を分けている場合は実際に置いた段だけを足します。

[回帰試験](../../Tests/RS/Voodoo2/texture-test.inc)は RGB332 と ARGB8332 の全入力、
9 段の先頭と最終行、マスク付きの書き込み、2 種類のテクスチャユニット番号、
両方の SLI 担当行を検査します。従来の 256×256 の正方形を一括転送する経路も残しています。

### 仮想カードの色表

各 TMU に 256 色の[色表](https://people.freedesktop.org/~anholt/specs/3dfx/voodoo2.pdf#page=87)があり、
NCC 表 0 の I と Q への書き込みで最上位ビットが立つと更新します。
色番号の下位 1 ビットはレジスタで決まり、上位 7 ビットはデータから取ります。
各色の 24 ビットを P8 と AP88 は RGB として、形式 6 は ARGB 各 6 ビットとして使います。
AP88 のアルファはテクスチャの各画素にあります。バイリニア補間では 4 点を色に変換してから
混ぜます。色表だけを書き換えた場合も、転送済みのテクスチャに反映されます。

[保存状態](../../Sources/NP2Core/rs/voodoo2/state.h)は 1 枚でも SLI でも、
追加の基準アドレスと色表がすべてゼロなら従来の形式です。色表を保存するとカード
1 枚につき 2 KiB の領域が増え、追加の基準値も保存するとさらに 24 バイト増えます。
ゼロだけのページは記録しません。以前の 2 形式も読み込めます。古い版では、その版が
扱えないレジスタや色表を含む保存状態を開けません。

## Metalの処理範囲

- [Metalの描画](../../Sources/NP2Core/rs/voodoo2/metal.m)は、画面全体のクリアに続く、整数Zと、頂点色・テクスチャ・両者の積のいずれかを使う不透明な三角形を扱います。自作ドライバはコマンドをまとめて書き込み、`cmdFifoBump` で公開します。[CPUと共通のデコーダ](../../Sources/NP2Core/rs/voodoo2/bump.h)が全命令と両カードの一致を検査します。
- 16×16画素ごとに入力順のリストを作り、画素ごとに上端・左端の規則、12.4座標、固定小数点の色と深度、同じ深度の優先順位を保ちます。非表示面と深度面を描画中にもゲストCPUは実行を続けられます。同時に受け付けるのは1画面です。画面切り替え、ビデオメモリの読み書き、PCIマッピングの変更、保存・復元・リセットの前に完了を待って担当行を書き戻します。未対応の状態や命令、カード間の違い、GPUエラーがあれば公開前に戻し、CPUで実行します。
- **テクスチャ**はTMU0またはTMU1の256×256・RGB565を1枚使う場合に対応します。提出時に128 KiBを退避し、SLIの両カードで一致を確認します。透視除算・負座標の丸め・バイリニア補間はCPUと同じ整数結果を返します。[関数定数](https://developer.apple.com/documentation/metal/mtlfunctionconstantvalues)で頂点色と別にコンパイルし、Z判定を通った最後の三角形だけでテクスチャを読みます。描画カウンタには隠れた面の処理も反映します。
- [表示用のMetal処理](../../Sources/NP2Kit/Presentation/MetalScreenRenderer.swift)は三角形の描画と独立しています。1枚のRGB565または2枚の偶奇行を読み込み、行を組み立てながら色を変換します。通常のフィルタを利用でき、CPU側のスクリーンショットも取得できます。
- `--verify-metal` は各描画をCPUでも実行して2枚分のカード状態をバイト単位で比較します。Z、表示していない面、行末の余白、テクスチャ領域、レジスタ、描画数も比較対象です。GPU用の命令が採用されなければ失敗します。CPUだけで動かす場合はこの指定を外します。

### 最初の描画と音声

Voodoo2と[RS-GPU](rs-gpu.md)は、デバイスの初期化時にMetalのコマンドキューと[パイプラインを準備](https://developer.apple.com/library/archive/documentation/3DDrawing/Conceptual/MTLBestPracticesGuide/PersistentObjects.html)します。大きな共有バッファは対応する描画が初めて発生したときに割り当てます。CPUだけで比較する場合は、起動前に `NP2A_RS_VOODOO2_METAL=0` を指定します。Macへの画面表示は引き続きMetalを使います。

通常版の署名済みRSアプリで、2 CPU・SLIの同じ複製から「Tiles」を開きました。初めて描画したフレームでコアが使った実時間は31.67 msから10.81 ms、スレッドのCPU時間は8.19 msから6.86 msになりました。変更前に別の起動で音声バッファが空になることがありました。変更後の確認では、1枚とSLIの各1回、全画面への切り替えと復帰を含め、音声バッファの枯渇とフレームの欠落は0回でした。Macの負荷とキャッシュの影響を受けるため、毎回の所要時間や音切れの有無を保証する測定ではありません。

### Metalの計測と採否

Windows 2000の2 CPU環境でRS3D 0.2を導入し、再起動後に3本のデモを実行しました。1枚とSLIで各900画面、計1,800画面でCPU処理後のカード全体と一致し、いずれも再実行なしで完了しました。下表は5個ずつの三角形転送と色合成対応を含むビルドでの再測定です。M4 Maxで1回の描画にかかったコア占有時間の中央値をマイクロ秒で示します。ゲストのCPU処理、画面更新の待ち時間などを含むアプリ全体の速度とは異なります。

| カードと画面 | アプリ | 標本数 | CPU | Metal（非同期） | CPU時間 / Metal時間 |
|---|---|---:|---:|---:|---:|
| 1枚・800×600 | RSDEMO | 420 | 691.4 | 138.6 | 4.99倍 |
| 1枚・800×600 | RSDX7 | 240 | 453.1 | 299.1 | 1.51倍 |
| 1枚・800×600 | RSTEX | 240 | 6,632.6 | 334.1 | 19.85倍 |
| 2枚・1024×768 | RSDEMO | 420 | 1,097.9 | 215.4 | 5.10倍 |
| 2枚・1024×768 | RSDX7 | 240 | 710.1 | 374.1 | 1.90倍 |
| 2枚・1024×768 | RSTEX | 240 | 10,807.1 | 617.2 | 17.51倍 |

RSTEXで特に時間がかかっていたのは、各画素で2回行う符号付き64ビットの透視除算でした。SとTで共通の逆数から単精度で商の候補を出し、絶対値が2²²未満なら整数の剰余 `r = n - q*w` を検査します。分母は正です。`-w ≤ r < 2w` なら1だけ増減するかそのままにして必ず切り下げた商を得られます。それ以外は従来の整数除算を使います。[境界試験](../../Tests/RS/Voodoo2/project.m)は正負の整数境界・小さな分母・推定を使う上限など計1,048,576組をGPUとCPUで比較します。

同じWindowsゲストで変更前のRSTEXは1枚で1,102.1、SLIで1,725.1マイクロ秒でした。デモの命令列だけを再生して新旧を往復した別計測でも、GPU時間の中央値が1枚で890〜891から309〜310、SLIで608〜1,086から458〜459マイクロ秒になりました。三角形ごとに担当行へ書き込んだかを示すビットを先読みしてアトミックORを省く案は321、473マイクロ秒に悪化しました。カウンタを64組に分けてCPUで合算する案も310、460〜461マイクロ秒で有意な改善がなく、両方とも採用しませんでした。

次の表は初期のRS3Dで比較した同期方式と非同期方式の記録です。

| カードと画面 | アプリ | 標本数 | CPU | Metal（同期） | Metal（非同期） |
|---|---|---:|---:|---:|---:|
| 1枚・800×600 | RSDEMO | 420 | 693.6 | 723.3 | 188.6 |
| 1枚・800×600 | RSDX7 | 240 | 452.8 | 695.2 | 381.5 |
| 2枚・1024×768 | RSDEMO | 420 | 1095.2 | 803.0 | 283.9 |
| 2枚・1024×768 | RSDX7 | 240 | 708.1 | 782.8 | 401.9 |

同期版はGPUに渡した直後に待つため、CPUの方が速い場面がありました。現在は次の依存操作まで待ち合わせを遅らせます。[計測](../../Tests/RS/Voodoo2/verify-metal.inc)はコア上で命令列を受け取ってからGPUへ提出するまでと、完了待ちと書き戻しにかかった実時間の合計です。CPU列には同じ命令列をCPUで実行した時間を使いました。GPUとゲストCPUが並行して動く時間、検査用の状態複製・比較、Windows内の計算、画面表示は含めていません。同期版は変更前の別起動の値で、実行環境の負荷によって変動します。ゲーム全体の速度や実機の描画性能はこの表から推定できません。

自動FIFOや一括描画の途中でテクスチャを書き換える命令はCPUで処理します。Metalを使う条件はApple GPUファミリ7以降のユニファイドメモリ、画面全体のクリア、同一の奥行き比較条件を使う不透明な三角形32個以上などです。比較8種類の各条件で同じ深さの頂点と描画順を検査します。非対応のMacでもCPUで処理できます。失敗時の再実行、途中に非対応命令を含む場合、2枚で命令が違う場合、797×601の奇数サイズの余白も試験しています。[テクスチャの試験](../../Tests/RS/Voodoo2/bus.inc)では2系統のTMU、点またはバイリニア、透視補正の有無、S・T各軸の繰り返しと端の固定を組み合わせ、これにテクスチャ単独と2種類の色の積を加え、1枚とSLIで各96条件を比較します。奥行きなどを合わせた214回の一括描画でカード全体がCPUと一致し、意図的に条件を外した6回のCPUへの切り替えと2回の再実行も確認しました。メモリ末尾をまたぐ配置と、2枚目だけ異なる画像でCPUへ戻る場合も含みます。

## 従来のRSV2試験で確認した経路

1. [PCIとメモリの接続](../../Sources/NP2Core/rs/voodoo2.c)に[計測用の検査](../../Tests/RS/Voodoo2/bus.inc)を一時的に追加します。PCI BIOSの `B102h`、RSの保護モードのIN・OUTとMOVを通し、同じIDの0番・1番を検索、2番で終了します。PCI構成空間のベンダとデバイスIDは読み取り専用です。BAR0のサイズ検出は2枚とも16 MiBです。`00:0C.0` と `00:0D.0` に `D0000000h`、`D1000000h` を割り当て、IRQピンは使いません。BAR0の下位ビットは8です。
2. [PCI起動を準備した複製](windows2000-pci.md)で、Windows自身のSetupAPIがPCI機器3台、4台、5台と、追加カード0枚、1枚、2枚をそれぞれ報告しました。両カードとも未設定の [Code 1](https://learn.microsoft.com/en-us/windows-hardware/drivers/install/cm-prob-not-configured) から、試験ドライバ開始後に問題コード0、`DN_STARTED` へ移りました。
3. [RSV2.SYS](../../Tests/RS/Voodoo2/rsv2.c)が[下位ドライバの開始](https://learn.microsoft.com/en-us/windows-hardware/drivers/kernel/starting-a-device-in-a-function-driver)を待ち、[BUS_INTERFACE_STANDARD](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/ns-wdm-_bus_interface_standard)でID・コマンド・BARを確認。各カードに割り当てられた範囲をマップし、構成オフセット40hとMMIOレジスタで初期化、描画、垂直帰線の同期、読み戻しを行います。CPUIDは試験環境の判定と結果の報告に限り、描画データを渡しません。
4. 800×600で1,462個の三角形を各カードが受信し、塗りつぶしを含めて偶数行に357,296画素、奇数行に346,075画素を書きました。重ね描き込みの件数です。各カードのTMUには2,048テクセルを転送。ゲストから両カードの各300行を別々に読み出し、[Win32側](../../Tests/RS/Voodoo2/draw.h)で交互に合成。ゲストで算出したCRC32、カードの出力、単体参照、Xe10表示を比較しました。

| RGB565 | 画素数 | 対象レジスタなどへの書き込み回数 | CRC32 | 試験経路 |
|---|---:|---:|---|---|
| 640×480 | 307,200 | 14,931 | `0750397A` | 単体参照、2枚、RSのMOV |
| 800×600 | 480,000 | 15,443 | `F53DF97E` | 上記とWindows 2000のWDM、GDI、Xe10 |
| [1024×768](../images/rs-voodoo2-1024.png) | 786,432 | 16,171 | `59E1E12D` | 単体参照、2枚、RSのMOV、Windows 2000のWDMと直接出力 |

1024×768の単体参照は計算用の比較画像です。実機の単体動作やWindowsのデスクトップを1024×768に切り替えた結果ではありません。試験コマンドは[独自シーン](../../Tests/RS/Voodoo2/scene.h)から生成します。上の3解像度の比較では、三角形の描画順をソフトウェアで並べています。

## 2枚で奥行きを比較し、画面を戻す

[![2枚目のゲスト画面。二つのリングが交差する位置で互いに手前と奥を入れ替える。Z16、800×600](../images/rs-win2000-voodoo2-z.png)](../images/rs-win2000-voodoo2-z.png)

同じWindowsセッションで、両カードの表示面を垂直帰線に合わせて3回切り替えました。2回目はリングの向きを変え、三角形を並べ替えずに送ります。各カードが自分の担当行で16ビットの深度を比較し、奥に隠れた画素の書き込みを合計13,756回抑えました。3回目は描き直さずに最初の面を再表示します。3画面とも見出しを入れる前に全画素を比較し、最初と最後は見出しを含むPNGも一致しました。

| 切り替え | 表示面 | 偶数行の深度棄却数 | 奇数行の深度棄却数 | ゲストのCRC32 | Xe10の不一致 |
|---|---:|---:|---:|---|---:|
| 1. 色とテクスチャ | 1 | 0 | 0 | `F53DF97E` | 0 / 480,000 |
| 2. 単色の三角形とZ16 | 0 | 6,876 | 6,880 | `30C61539` | 0 / 480,000 |
| 3. 再表示 | 1 | 0 | 0 | `F53DF97E` | 0 / 480,000 |

RGBの2面と共用の深度1面が各4 MiBに収まることを確認します。1024×768の1枚構成は3面を確保できないため、深度を有効にすると拒否します。[画素単位の検査](../../Tests/RS/Voodoo2/check.c)では比較条件8通り、色のみ・深度のみ・両方の書き込み、上下限の飽和を組み合わせ、補間値と固定値での比較、正負のバイアスの有無を変えながら計506,880画素の色と深度を別々に読み戻しました。これは制御ビットと実装の検査です。実カードとの比較には別途同じ命令列の実測が必要です。

## 命令をまとめて送る

2画面目は、WDMドライバが各レジスタに直接書かず、同じ順番の命令をカード内のFIFOに書きます。[生成側](../../Tests/RS/Voodoo2/transport.h)は連続するレジスタにパケット1、間が空くレジスタにマスク付きのパケット4、先頭に戻るときにパケット0のローカルジャンプを使います。[受信側](../../Sources/NP2Core/rs/voodoo2/fifo.h)は各カードの4 MiBの末尾64 KiBを使い、未着のワードや途中まで届いたパケットを待ちます。先頭へ戻る前に古いデータを全て消費する条件に限っています。

Windowsから各カードへ送ったのは23,549ワードで、連続指定5,871個、マスク指定1,493個、折り返し1回です。両方で読み取りポインタが `003F6FF4h` に達し、未処理の深さと穴数が0になったことをゲストから確認しました。直接書いたときとRGB565も見出し付きのPNGも一致しました。

2画面目ではハードウェアが到着を数えます。1024×768の直接出力では、書き終えた個数を明示する `cmdFifoBump` 方式もWindowsから試しました。パケットが欠けた状態、順不同到着、バイト順、領域外、色・深度面との重複も検査します。根拠は[仕様書の11.2～11.3節](https://people.freedesktop.org/~anholt/specs/3dfx/voodoo2.pdf#page=121)、[Glideの初期化処理](https://github.com/sezero/glide/blob/a07014523a3a927996ef3393e921175fdeb16592/glide2x/cvg/init/util.c#L764-L801)と[命令を組み立てる箇所](https://github.com/sezero/glide/blob/a07014523a3a927996ef3393e921175fdeb16592/glide2x/cvg/glide/src/fxglide.h#L1498-L1546)です。

### 画面とテクスチャをパケット5で転送する

[仕様書11.3.8](https://people.freedesktop.org/~anholt/specs/3dfx/voodoo2.pdf#page=127)と[Glideの送信処理](https://github.com/sezero/glide/blob/a07014523a3a927996ef3393e921175fdeb16592/glide2x/cvg/glide/src/fxglide.h#L1963-L1972)を照合しました。先頭ワードで転送先と個数を指定し、次にアドレスの下位25ビット、続いてRGB565を2画素ずつ送ります。全ワードがそろい転送範囲の検査を通るまで書き込みません。バイト単位のマスク、YUV、未対応のミップレベルは拒否します。

Windowsで直接出力する絵に使ったのはTMUごとに16区間、画面へ16区間の計48区間です。各カードは20,740ワードを受け、1回折り返し、読み取り位置 `003F4428h` で残量と穴数が0になりました。パケット化前に直接書き込んだときの3枚のPNGとファイル単位で一致しました。800×600の単独試験では自動カウントと明示カウントの両方で、2枚の各テクスチャメモリを1枚構成の全域と比較し、480,000画素も一致しました。

## 2D画面からSLI出力に切り替える

[![1024×768、2枚の表示面から直接取り出した出力。上部にWindowsの見出しは付かない](../images/rs-voodoo2-1024.png)](../images/rs-voodoo2-1024.png)

4回目の切り替えでは、ゲストの[試験ドライバ](../../Tests/RS/Voodoo2/rsv2.c)が従側の書き込み監視をいったん止め、それぞれの出力端子を設定してから監視を再開します。新たに1024×768の映像を描き、垂直帰線を待って主カードの `fbiInit0` のビット0を切り替えます。Windowsの解像度は800×600のままです。ゲスト側のLFB読み出しとGDI転送は行いません。

[出力の選択](../../Sources/NP2Core/rs/voodoo2/output.h)はRSの `np2a_scrn_get` から呼びます。偶数行は主、奇数行は従の表示面から取り出し、通常のフレームバッファAPIを経て、単体参照と全786,432画素を照合しました。上の画像はRSのMOVから生成したPNGとバイト単位で同じです。最初の約3秒は静止画を一度だけ変換します。続く動画の終了後、ゲストが2Dに戻すと画面の更新とサイズ変更が通知され、Xe10に残した見出し付きの480,000画素とすべて一致しました。

[仕様書の5.52～5.53節](https://people.freedesktop.org/~anholt/specs/3dfx/voodoo2.pdf#page=67)ではビット0の初期値は配線によって決まります。ここでは[Glideの既定の極性](https://github.com/sezero/glide/blob/a07014523a3a927996ef3393e921175fdeb16592/glide2x/cvg/init/sst1init.c#L398-L418)に従い0で2Dを通します。[従側の出力を切り](https://github.com/sezero/glide/blob/a07014523a3a927996ef3393e921175fdeb16592/glide2x/cvg/init/sli.c#L280-L286)、[主側のみデータ・同期・クロックを出力](https://github.com/sezero/glide/blob/a07014523a3a927996ef3393e921175fdeb16592/glide2x/cvg/init/sli.c#L401-L415)します。2枚が同時に出力したときや同期を失ったときは、安全のため2Dへ戻す仕様にしました。アナログ信号や切替時間、特定メーカーのカードの配線までは再現していません。

## パケット3で立体を動かす

[![連続描画の最初のコマ。青緑と橙の輪が交差している](../images/rs-voodoo2-orbit.png)](../images/rs-voodoo2-orbit.png)

ゲストから送るのは2本の輪の頂点です。各コマで2枚が同じ頂点を受け取り、色と深度の傾きを計算し、自分の担当行を裏面に描き、垂直帰線で同時に切り替えます。WindowsのWDMドライバから**72コマすべてが異なる1024×768の出力**を取得しました。

1. [形状・照明・投影](../../Tests/RS/Voodoo2/orbit.h)はビルド時に計算します。ゲストのカーネル内では整数命令だけで、位置・色・深度の表から[パケット](../../Tests/RS/Voodoo2/motion.h)を組み立てます。ドライバは固定の次のコマを送る操作だけを許し、画面データを持ちません。
2. 1コマは1,536三角形。26頂点を14と12に分け、開始と継続の2パケットを使います。各カードが64本のストリップ、計128パケット、6,784ワードの頂点列を受け取ります。1回の実行で72回の切り替えにゲスト時刻2,140 ms、仮想画面129フレームを使いました。ゲストの `GetTickCount` での観測です。
3. [照合用の別経路](../../Tests/RS/Voodoo2/orbit-test.inc)では同じ頂点から三角形ごとにCPUで傾きを計算してレジスタに直接書きます。単体試験は色と深度、Windows試験は実際の出力をRGB565に戻して全56,623,104画素を比較します。一致し、連結CRC32は `fe836015` でした。[保存後の再検査](../../Tests/RS/Voodoo2/verify.py)でもAPNGを展開し、各チャンク、順序、長さ、色の下位ビット、画素列のCRC32を調べます。再生用の24 fpsは固定値です。

PCIの設定済みの複製と、PCIを無効にしてインストールした環境から新しく移行した複製で、3枚の静止画と72コマのAPNGがファイル単位でも一致しました。動画を再現するには[下の手順](#再現する)で `--motion` の出力をSafariなどで開きます。

両経路は同じラスタライザを使います。そこで[小さい図形の別試験](../../Tests/RS/Voodoo2/setup-test.inc)では、画素の中心から直接求めた色・深度18,432組でも照合しました。最初の投影では全110,592面中2面がほぼ真横を向き、Zの傾きが符号付き32ビットの範囲を超えました。試験図形の奥行きの倍率を16から8に下げ、範囲外の入力は引き続き拒否します。

ゲストで初めて連続描画を試すと、裏面への書き込みでも表示中の面の変換が起きました。カードごとに各色面の変更回数を記録し、表示面・配置・その面の内容が変わった場合だけ再変換するようにしました。LFBからの表示面への直接書き込みはすぐ反映し、裏面、深度面、テクスチャの更新だけでは表示を変えないことを検査しています。

### Glide 2の描画関数をWindowsで実行する

2 CPUの日本語版Windows 2000 Professional SP4＋KB891861 v2で、公開ソースの [`grDrawTriangle`](https://github.com/sezero/glide/blob/a07014523a3a927996ef3393e921175fdeb16592/glide2x/cvg/glide/src/gdraw.c#L639-L677) を1コマ1,536回、合計110,592回呼びました。ゲストで生成した命令が実際に両カードのFIFOに入り、**72コマ、56,623,104画素が通常のレジスタ描画と一致**しました。ストリップを使う試験のAPNGともバイト単位で一致し、RGB565のCRC32は `fe836015` です。

1. [試験用ビルド](../../Tests/RS/Voodoo2/glide.py)が指定したソースアーカイブのSHA-256を照合し、一時ディレクトリに必要なファイルだけを展開します。CVG用の [`gdraw.c`](https://github.com/sezero/glide/blob/a07014523a3a927996ef3393e921175fdeb16592/glide2x/cvg/glide/src/gdraw.c)、[`gxdraw.c`](https://github.com/sezero/glide/blob/a07014523a3a927996ef3393e921175fdeb16592/glide2x/cvg/glide/src/gxdraw.c#L169-L292) と [`gglide.c`のヘッダーと2関数](https://github.com/sezero/glide/blob/a07014523a3a927996ef3393e921175fdeb16592/glide2x/cvg/glide/src/gglide.c#L2105-L2473) を使います。`gglide.c` 全体をリンクする試みでは、使わないボード終了処理などの外部参照が残りました。そこでコマンドヘッダーと頂点の並べ方を決める2関数だけを、処理内容を変えずに取り出しました。
2. [ゲスト側の試験プログラム](../../Tests/RS/Voodoo2/glide-frame.c)が、次の1コマ分の頂点をドライバから受け取ります。位置は1/16画素単位、色はRGB、深度は16ビットです。通常のWin32プロセスで頂点を浮動小数点に変換し、GlideのC実装に渡します。実ボードの検出、クロック設定、`grSstWinOpen` などは呼びません。
3. 1コマ分の命令は独立した三角形1,536個、19,968ワードです。各三角形の先頭が `120014c3h`、残り12ワードが頂点3個分です。専用の一時ビルドに限って、[WDMドライバが全ワードを照合](../../Tests/RS/Voodoo2/list.h)したコピーを各カードに転送します。途中までのデータと末尾を1ビットだけ変えた入力はWindows内で拒否されることも試験しました。アドレス、一般の描画命令やコマ番号を指定する機能はありません。
4. この試験の連続描画だけFIFOを64 KiBから128 KiBに広げています。各カードが毎回全1,536パケットを消費し、穴や未処理のワードがないことを確認します。単体試験は2枚ずつ4組を使い、レジスタ直接指定、2種類のストリップ、独立した三角形の各方式で両面の色と深度も全て比較します。

Glideの実装は指定時に一時的な `RSPCI.EXE` にだけリンクします。Macアプリ、WDMドライバ、確認用配布物、パッチには取り込みません。検査用のCPU・マウス・描画の初期値や通常のWindows用HDIも変えません。

### Glide 3で頂点を共有する

同じソースアーカイブのCVG版で [`grVertexLayout` と `grDrawVertexArrayContiguous`](https://github.com/sezero/glide/blob/a07014523a3a927996ef3393e921175fdeb16592/glide3x/cvg/glide3/src/distrip.c#L441-L514) を使い、隣の三角形と頂点を2個ずつ共有しました。1本26頂点から24面、64本で1,536面です。呼び出しは合計4,608回で、[ストリップの生成](https://github.com/sezero/glide/blob/a07014523a3a927996ef3393e921175fdeb16592/glide3x/cvg/glide3/src/gstrip.c#L230-L263)が各列を15頂点と11頂点に分けます。1コマの転送量は19,968から6,784ワードへ66.0%減りました。クリア、表示切り替えなどの共通部分は除きます。

ドライバは `120017cbh` で始まる最初の15頂点と、`120016d3h` で続く11頂点を毎回検査します。1コマ128パケットずつを両カードが消費します。ドライバ単体で使う14＋12頂点の方式とも区別します。コマをまたいで状態が残る不具合も拾えるよう、72コマ全体をレジスタ直接指定の結果と比較しました。すべて一致し、動画のファイルはGlide 2のものと同一です。

[ビルド処理](../../Tests/RS/Voodoo2/glide.py)は `distrip.c` と `gstrip.c`、[頂点属性とヘッダーを決める2関数](https://github.com/sezero/glide/blob/a07014523a3a927996ef3393e921175fdeb16592/glide3x/cvg/glide3/src/gglide.c#L2511-L3043)を使います。旧コンパイラ向けのキャストを左辺とするポインタ加算はClangでエラーになるため、一時コピーの5箇所で加算後に代入する等価な式に変えています。点、線、アンチエイリアス、任意の描画状態への変更は試験プログラムが拒否します。どちらの版でも、実機の初期化や汎用DLLの互換性は確認できません。

2 CPUのSP4で、Glide 3、2、2、3の順にHDIの複製を替えて再試験しました。下表は72コマ全体の測定値です。Glideの版と同時に描画方法も変わるため、他のソフトで同じ差が出るとは限りません。

| 描画経路 | 1コマのパケット数 | 2回のMacプロセスCPU時間（ms） | ゲスト時間（ms、各回） | 経過した仮想画面のフレーム数 |
| --- | ---: | ---: | ---: | ---: |
| Glide 2、独立三角形 | 1,536 | 1,214.241、1,217.481 | 5,125 | 308 |
| Glide 3、ストリップ | 128 | 556.845、561.092 | 2,422 | 145 |
| ドライバ内のストリップ（別試験） | 128 | 479.542、477.304 | 2,171 | 131 |

Glide 3の方式ではMacのプロセスCPU時間が中央値で約54%減りました。ドライバ内で組み立てる場合はWin32への頂点の受け渡しがありません。いずれも実機の所要時間を予測する試験ではありません。Mac上で同時にほかの検証も行ったため、特に実時間はばらつきます。

### WDMでの読み書きをまとめる

仮想カードのアドレスが連続する区間で、1ワードずつの転送と、Windowsの [連続するレジスタへの転送](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/nf-wdm-write_register_buffer_ulong)を比べました。範囲は読み出しが担当する走査線1本ずつ、書き込みが検証済みの1コマ分の頂点列です。カードの選択やFIFOの確定など、順番が必要な単発のレジスタ操作は変えません。

| 区間 | 1ワードずつ | 一括転送 | 1ワードずつのゲスト時間 | 一括転送のゲスト時間 |
| --- | ---: | ---: | ---: | ---: |
| 800×600の読み戻しと偶奇行の合成 | 77.23 ms | 32.49 ms | 282 ms | 140 ms |
| Glide 2で72コマ描画 | 1,496.26 ms | 1,195.77 ms | 6,265 ms | 5,125 ms |

時間の左2列はM4 MaxでのプロセスCPU時間、右の2列はWindows 2000の `GetTickCount` です。一括、1ワード、1ワード、一括の順で別々の複製から起動しました。読み戻しは1起動で3回ずつ計6標本、連続描画は各2標本の中央値です。`--word-transfers` を付けると比較用の1ワード転送になります。72コマの計時にはWin32とドライバ間の転送、検査、仮想PCI、描画と画面切り替えが入ります。起動や試験後の画像ファイルへの保存は含みません。

### セットアップエンジンの範囲

[仕様書5.69～5.85節](https://people.freedesktop.org/~anholt/specs/3dfx/voodoo2.pdf#page=76)と[11.3.6節](https://people.freedesktop.org/~anholt/specs/3dfx/voodoo2.pdf#page=125)、[Glideのヘッダー](https://github.com/sezero/glide/blob/a07014523a3a927996ef3393e921175fdeb16592/glide2x/cvg/incsrc/cvgdefs.h#L77-L96)、[MAMEでの頂点の扱い](https://github.com/mamedev/mame/blob/master/src/devices/video/voodoo_2.cpp#L398-L522)を参照しました。[実験実装](../../Sources/NP2Core/rs/voodoo2/setup.h)は独立三角形、ストリップ、ファン、同じ属性での継続、向きによる除外、パック色・浮動小数点色、Z、Wb、W0、ST0に対応します。W0を指定した場合はWbより優先します。2基は同じ座標とWを使い、独立したW1とST1は受け付けません。アルファは単独でもRGBと一緒でも指定できます。色と同じ8.12固定小数点で三角形の途中や継続パケットにも引き継ぎます。座標は12.4固定小数点、傾きは64ビット整数で計算します。非有限値や未対応の属性は拒否します。

## 透視補正とテクスチャの境界

[![水色と橙の立方体に格子と文字を投影した1024×768のSLI出力](../images/rs-voodoo2-textures.png)](../images/rs-voodoo2-textures.png)

これはWindows 2000の試験用ドライバが出力をSLIに切り替えた時の画像です。試験用の命令列は[6面の模様と頂点](../../Tests/RS/Voodoo2/texture-scene.h)を含みます。左右の立方体で使うテクスチャユニットを切り替えます。各カードの各ユニットに96×96画素を3面分ずつ、計55,296テクセルを送りました。

| 確認項目 | 結果 |
|---|---|
| 1枚での描画、2枚の偶奇行合成、WindowsのWDM経由の出力 | 786,432画素が一致、RGB565のCRC32は `f15102df` |
| 転送先 | カードごとに2ユニット×192行。テクスチャとフレームバッファはカード間で独立 |
| 別計算での照合 | 192条件×512画素（98,304画素）で差分0。負の座標、256の境界、座標ごとの繰り返しと端の固定、最近傍とバイリニアを含む |
| 元の72コマ | Glide 3経由でCRC32は `fe836015`。2Dに戻した後のXe10も480,000画素が一致 |

[Voodoo2の補間レジスタ](https://people.freedesktop.org/~anholt/specs/3dfx/voodoo2.pdf#page=32)と[textureMode](https://people.freedesktop.org/~anholt/specs/3dfx/voodoo2.pdf#page=79)、[Glideの定義](https://github.com/sezero/glide/blob/a07014523a3a927996ef3393e921175fdeb16592/glide2x/cvg/incsrc/cvgdefs.h#L321-L328)を参照しました。[試験実装](../../Sources/NP2Core/rs/voodoo2/texture.h)は14.18形式のS/W、T/Wと2.30形式の1/Wを画素中心まで補間し、画素ごとに除算します。[`tclampw`](https://people.freedesktop.org/~anholt/specs/3dfx/voodoo2.pdf#page=80)が有効なら、1/Wが負になる画素はSとTを0にします。ちょうど0でもCPUとMetalの両方で同じ原点を使います。無効なら1/Wが0以下になる三角形は描画前に拒否します。バイリニアは半テクセルを引いてから、隣り合う4点を小数8ビットの重みで混ぜます。[座標の取り方の参考](https://sources.debian.org/src/mame/0.289%2Bdfsg1-1/src/devices/video/voodoo_render.cpp)と[独立した浮動小数点の検算](../../Tests/RS/Voodoo2/texture-test.inc)があります。

**色の積と丸め順**　[色合成の仕様](https://people.freedesktop.org/~anholt/specs/3dfx/voodoo2.pdf#page=38)と[Glideのビット定義](https://github.com/sezero/glide/blob/a07014523a3a927996ef3393e921175fdeb16592/glide2x/cvg/incsrc/cvgdefs.h#L509-L558)に合わせ、テクスチャの補間結果を各色8ビットのまま保持し、頂点色を掛けた後でRGB565に戻します。各色の式は `(A × (B + 1)) >> 8` です。AがテクスチャでBが頂点色の場合とその逆では端数が変わるため、CPUとMetalで両方を区別します。頂点色を使わないときは色補間用の追加データを転送しません。

対応範囲は256×256のRGB565、レベル0、拡大と縮小が同じフィルタの場合です。試験したのは2基の切り替えまでです。実チップの逆数近似や丸めの再現、製品版ドライバでのゲームの動作は未確認です。

## 同じ描画命令を使った速度比較

変更前（`b19601e`）は、三角形を囲む長方形の画素ごとに3辺の内外を調べていました。今は各走査線で、3辺を満たす整数区間の両端だけを求めます。画素中心と左辺・上辺が一致する場合はその画素を含め、右辺・下辺は除きます。符号付き12.4固定小数点の頂点から64ビット整数で境界を求めるので、浮動小数点の丸めが隣り合う三角形の境界を変えることはありません。単色、補間、テクスチャごとに連続した区間を処理します。

変更前の1画素ごとの判定を[試験の参照用](../../Tests/RS/Voodoo2/check.c)に残しました。画素中心前後の25頂点から3つずつ選んだ46,875行、負の座標やクリップを含む擬似乱数100,000行です。範囲内の全画素が一致し、3解像度の画像CRC32は上表のままです。

| 解像度 | 1枚の経過時間 | 2枚直列の経過時間 | 2枚並列の経過時間 | 2枚並列の合計CPU時間 |
|---|---:|---:|---:|---:|
| 640×480 | 1.777 → 0.544 | 1.849 → 0.633 | 0.960 → 0.346 | 1.868 → 0.657 |
| 800×600 | 2.665 → 0.764 | 2.738 → 0.844 | 1.413 → 0.462 | 2.769 → 0.875 |
| 1024×768 | 4.207 → 1.121 | 4.271 → 1.218 | 2.183 → 0.673 | 4.293 → 1.258 |

単位はミリ秒／画面。M4 Max、Apple Clang `-O2` で同一条件の前後をABBA・BAAB順に各4回実行しました。各回は12画面ずつ9標本の中央値で、表はその4回の中央値です。[計測範囲](../../Tests/RS/Voodoo2/perf.inc)は作成済み命令列の実行、テクスチャ転送、描画、同期、RGB565の合成まで。並列版は2枚の処理を `dispatch_apply_f` で分けます。実際のPCI経由の実行、Windows、GDI表示はこの数値に含みません。ゲストからの書き込みは順序どおり処理します。

## 再現する

```sh
# アルゴリズムと境界の検査。Windowsは不要
Scripts/test-rs-voodoo2 --software-only --asan
Scripts/test-rs-voodoo2 --software-only --textures --asan --png /tmp/rs-v2-textures.png
Scripts/test-rs-voodoo2 --software-only --benchmark

# RSのPCI BIOSとメモリアクセスを含む。出力名は未使用のものを指定
Scripts/test-rs-voodoo2 --png /tmp/rs-v2-1024.png

# PCIなしでセットアップした日本語版SP4のHDIを毎回複製して検査
src="$HOME/Windows 2000.hdi"
llvm="/path/to/llvm-mingw"
Scripts/test-rs-voodoo2 --hdi "$src" --llvm-mingw "$llvm" \
  --prepare-pci --cards 2 --draw --wdm-png /tmp/rs-v2-windows.png \
  --wdm-depth-png /tmp/rs-v2-windows-z.png --monitor-png /tmp/rs-v2-monitor.png \
  --motion /tmp/rs-v2-loop.png --orbit-png /tmp/rs-v2-first.png
cmp /tmp/rs-v2-1024.png /tmp/rs-v2-monitor.png
# この計測と同じ画素列か再確認。実行時にはそのビルドの比較値で自動検査する
python3 Tests/RS/Voodoo2/verify.py /tmp/rs-v2-loop.png fe836015

# オプション。上で試した同じWindowsの複製でGlide 2のC実装を使う
rev=a07014523a3a927996ef3393e921175fdeb16592
curl --fail --location "https://codeload.github.com/sezero/glide/tar.gz/$rev" \
  --output "/tmp/glide-$rev.tar.gz"
Scripts/test-rs-voodoo2 --hdi "$src" --llvm-mingw "$llvm" \
  --prepare-pci --cards 2 --draw --glide-source "/tmp/glide-$rev.tar.gz" \
  --motion /tmp/rs-v2-glide.png
cmp /tmp/rs-v2-loop.png /tmp/rs-v2-glide.png

# 同じ頂点をGlide 3のストリップで送る
Scripts/test-rs-voodoo2 --hdi "$src" --llvm-mingw "$llvm" \
  --prepare-pci --cards 2 --draw --glide-source "/tmp/glide-$rev.tar.gz" \
  --glide-api 3 --motion /tmp/rs-v2-glide3.png
cmp /tmp/rs-v2-glide.png /tmp/rs-v2-glide3.png

# 静止画のみ透視補正した場面に置き換え、Windowsからの描画と照合する
Scripts/test-rs-voodoo2 --hdi "$src" --llvm-mingw "$llvm" \
  --prepare-pci --cards 2 --draw --textures --monitor-png /tmp/rs-v2-textures-win.png
cmp /tmp/rs-v2-textures.png /tmp/rs-v2-textures-win.png
```

前提は[PCI移行の手順](windows2000-pci.md)と同じです。PCI対応済みのディスクでは `--prepare-pci` を外します。列挙だけを調べる場合は `--draw` とゲストの画像出力指定を外し、`--cards 0`、`1`、`2` を切り替えます。

`--draw` ではこの試験のためにコンパイルした署名なしドライバを、破棄する検証用ゲストに限ってインストールします。日本語版の確認画面で、対象機器名・タイトル・選択ボタンの3領域が一致した場合だけ2回を上限に「はい」を選びます。画面が異なる場合は時間切れになります。Windowsの署名ポリシーは変更しません。RSV2は実機用ではありません。試験用CPUIDが有効なときだけ動作し、任意のメモリアクセスや任意の命令列を受け取る機能はありません。

## 仕様との対応と残る課題

仮想カードの三角形は[点模様によるマスク](https://www.bitsavers.org/components/3dfx/Voodoo2_Spec_r1.16_199912.pdf#page=47)
を使えます。`fbzMode` のビット2で有効にし、ビット12で固定と回転を選びます。
固定なら画面左上から横8画素、縦4行ごとに同じ模様を使い、先頭は `stipple` のビット7です。
回転なら走査順にビット31を読み、左に1ビット回します。回転を選んだままマスクだけを
切っても位置が進みます。`FASTFILL` では位置が変わりません。

固定模様は CPU と Metal、回転しながら間引く場合は CPU で処理します。
間引いた画素は入力数に含め、色や奥行きを変更せず、奥行きとアルファの不合格数にも含めません。
SLI ではカードごとに担当する行を数えます。マスクを切って回転させる場合は Metal でも
描画でき、レジスタを読み出す前に位置を確定します。[単体試験](../../Tests/RS/Voodoo2/check.c)
では48条件と連続する8回の描画を検査します。実機での走査順は未確認です。
LFB 書き込みを描画パイプラインに通すモードは未対応です。
この機能の対象は PCI 経由の仮想 Voodoo2 です。Windows 用の Glide 互換 DLL とは経路が異なります。

[仕様書の切り抜きレジスタ](https://www.bitsavers.org/components/3dfx/Voodoo2_Spec_r1.16_199912.pdf#page=57)
に合わせ、三角形の `clipLowYHighY` は画面の上端を基準に判定します。
左下原点なら描画する行を画面上の位置に直してから比較します。`FASTFILL` で同じレジスタを矩形に使う場合は、
選択中の原点に従います。[試験](../../Tests/RS/Voodoo2/check.c)では上から2〜6行目（先頭は0）を指定し、
原点、三角形の切り抜き、カードの枚数を切り替えて16,384画素を照合します。

- [Voodoo2仕様書1.16](https://people.freedesktop.org/~anholt/specs/3dfx/voodoo2.pdf)の三角形、色補間、LFB、テクスチャ、PCIの各節を参照しました。同書のDevice ID欄には1とありますが、Windows用INFの実際の機器IDは2です。ここでは後者を使います。PCIクラスはマルチメディアビデオの設定を選んでいます。
- [GlideのSLI初期化](https://github.com/sezero/glide/blob/a07014523a3a927996ef3393e921175fdeb16592/glide2x/cvg/init/sli.c#L121-L147)から、横64画素のタイル数、縦半分と余分な1行、32行境界に切り上げる計算を照合しました。800×600では横13タイル、バッファ間隔は130ページです。[書き込み監視の開始](https://github.com/sezero/glide/blob/a07014523a3a927996ef3393e921175fdeb16592/glide2x/cvg/init/sli.c#L541-L546)や読み出し側の選択に合わせ、2枚が同じ読み出しに同時応答する状態を拒否します。
- [描画モデル](../../Sources/NP2Core/rs/voodoo2/raster.h)は12.4固定小数点の頂点、矩形クリップ、平面補間、RGB565、2つのTMUの8ビットと16ビットの画像を扱います。内部バンク配置は線形化し、同期点はRSのフレーム境界を使います。メモリやクロックのサイクル精度、実機の発色・丸めの一致は未検証です。
- 深度は[仕様書の描画レジスタ](https://people.freedesktop.org/~anholt/specs/3dfx/voodoo2.pdf#page=46)と[Glideのビット定義](https://github.com/sezero/glide/blob/a07014523a3a927996ef3393e921175fdeb16592/glide2x/cvg/incsrc/cvgdefs.h#L458-L538)を参照しました。固定小数点Z補間、飽和、整数比較、色と深度の書き込みマスク、クリア、補助面の読み出しに対応し、単色・頂点色補間・テクスチャと併用できます。符号付きの深度バイアスに対応します。WバッファではFBIの1/Wを4ビットの指数と12ビットの仮数に変換します。浮動小数点のZを指定するビット21は未対応です。
- DACとPLLは初期化と読み戻しに必要な一部を実装しました。残る課題には、すべてのパケット形式、busyの時間、ミップマップ、2基の色の合成、半透明と霧を組み合わせた実機との比較があります。3Dゲームの描画速度は測っていません。
- [NP21/Wへの提案](../../Patches/NP21W/README.md)は、PCI BIOS検索、構成ヘッダー、ファンクションの重複応答の各修正を独立して検証できます。NP2Aビルド17にはこの3件の修正が入りました。試験カードとゲストドライバはRSで扱います。
