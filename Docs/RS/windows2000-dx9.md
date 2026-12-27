# Windows 2000でDirect3D 9のHALを試す

[RS-GPUの導入](rs-gpu.md) · [Direct3D 8の試験](windows2000-dx8.md) · [Windows版Glide](glide-windows.md)

PC-9821版Windows 2000 SP4上で、Microsoftの `Direct3DCreate9` から `D3DDEVTYPE_HAL` を開きます。[試験プログラム](../../Guest/Windows2000/Voodoo2/d3d9/demo.c)はシステムディレクトリの `d3d9.dll` を明示的に読み込みます。参照ラスタライザやD3DXは使いません。ランタイムがなければエラーを表示して終了します。

ドライバは[Direct3D 8のDDI](../../Tests/RS/RS2D/XPDM/caps8.inc)のままです。Direct3D 9のランタイムには[以前のDDIを扱う経路](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/d3dhal/ns-d3dhal-_dd_getddiversiondata)があります。実際に動く機能をこの経路で調べます。今の試験範囲は固定機能、頂点・ピクセルシェーダー1.1、単一のカラーターゲットとD16です。シェーダーモデル2・3やDirectX 9.0c全機能の対応を意味しません。

## PC-9821版Windows 2000 SP4での導入記録

これは非公式の実験です。原本や常用環境に変更を加えず、いつでも破棄できるオフラインの複製を使いました。ゲストのキーボードの設定を一時的に変更するので、入力できなくなった場合は元のディスクから複製し直してください。手元の構成以外や実機での動作は確認していません。

[2003年のPC-9821とWindows 98 SEでの報告](https://weblabo.griffonworks.net/dorlog/2nddorcom/98maniacs/20715.html)を参考に、今回はWindows 2000で [GetKeyboardType](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-getkeyboardtype) の結果と、セットアップに付属する `DSETUP.DLL` の `DirectXSetupIsJapanNec` の戻り値を比較しました。オリジナルのセットアップ、DLL、CABを変更せずに試しました。

1. DirectX 8.1b、RS-GPU 0.7.12、256 MiB、2 CPUのWindows 2000 Professional SP4を正常終了して複製しました。使用したのは[Windows 2000で実行できるパッケージ](https://walbourn.github.io/not-so-direct-setup/)であるDirectX End-User Runtimes (February 2010) です。手元の `directx_feb2010_redist.exe` のSHA-256は `f6d191e89a963d7cca34f169d30f49eab99c1ed3bb92da73ec43617caaa1e93f` です。Microsoftの署名とタイムスタンプを確認し、使用許諾に同意した上で展開した一式を読み取り専用CDにしました。
2. 初期状態ではセットアップで互換性エラーが出ました。レジストリの `HKEY_LOCAL_MACHINE\SYSTEM\CurrentControlSet\Services\i8042prt\Parameters` で `OverrideKeyboardIdentifier` が `PC98_106KEY`、`LayerDriver JPN` が `kbdnec.dll`、`OverrideKeyboardType` が既存の DWORD 値 7 であることを確認しました。この条件に合わない場合はこの手順を使いません。
3. その複製だけで `OverrideKeyboardType` を 7 から 4 に変更し、Windowsを正常終了して起動し直しました。キーボードのドライバ、識別子、サブタイプ、言語の設定は変更しません。
4. **セットアップを実行する前に**、同じ値を 4 から 7 に戻して読み直しました。この時点で稼働中のキーボードの種類はまだ 4 です。次の起動で元に戻ります。
5. 同じセッションでCDの `DXSETUP.EXE` を実行しました。終了時の指示に従い再起動し、キーボードと機種判定が戻ったことを確認しました。`DirectXSetupGetVersion` は `00040009 00000388` を返しました。後半の値は十進で904です。

| 状態 | GetKeyboardType(0) / (1) | IsJapan | IsJapanNec |
| --- | --- | --- | --- |
| 変更前 | 7 / 0x0D01 | 1 | 1 |
| 一時設定で起動 | 4 / 0x0D01 | 1 | 0 |
| 導入と再起動の完了後 | 7 / 0x0D01 | 1 | 1 |

WindowsやDirectXを自動変更する処理はエミュレータにも表示ドライバにも入っていません。この確認に使った検証用HDDや再頒布パッケージは同梱していません。

`dxdiag` の「システム」には `NEC PC-98 シリーズ`、`PC-9821`、`DirectX 9.0c (4.09.0000.0904)` が同時に表示されました。「DirectX ファイル」では `ddraw.dll`、`d3d8.dll`、`d3d9.dll` がいずれも `5.03.0001.0904` でした。RS-GPU 0.7.13に更新して再起動すると「ディスプレイ」には `rs2d.dll`、DDIバージョン8、64.0 MB、DirectDrawとDirect3Dのアクセラレータが使用可能と出ます。PCIのためAGPテクスチャは使いません。

「DirectDraw のテスト」で白黒の同心長方形、ウインドウと全画面で移動する白い四角形を確認しました。「Direct3D のテスト」では7と8が640×480、9が800×600の16ビット表示でした。3回ともロゴの付いた立方体の角度が時刻ごとに変わることを確認してから、質問に「はい」と答えました。各試験後に1024×768のデスクトップが戻り、「注意」欄にはDirectDraw、Direct3D 7、8、9のすべてで成功と表示されました。これらは目視試験です。画素値は次の試験で別に確認します。

## RS-GPU 0.7.13で直した問題

0.7.12では、Direct3D 9のソフトウェア頂点処理を選ぶと最初のフレームを描けませんでした。最初のクリアより前に、Windowsが無効な状態のユーザークリップ平面0〜5の係数を初期化します。ドライバはこの命令を認識できず、後続の描画にも進めませんでした。

[命令の読み取り](../../Tests/RS/RS2D/XPDM/commands8.inc)で、クリップ平面の有効化マスクが0の場合に限り、`D3DNTHAL_DP2SETCLIPPLANE` の個数、長さ、各平面の番号を確認して次の命令に進みます。[試験](../../Tests/RS/RS2D/XPDM/parser8.c)では、途中で切れたデータや範囲外の番号を拒否すること、直後の深度設定を正しい位置から読めることを調べます。`MaxUserClipPlanes` は0のままです。ユーザークリップ平面を有効にしたモデルや頂点シェーダーの描画は拒否します。

## 試験の手順

Windowsは必ず終了してから複製します。[RS-GPU](rs-gpu.md) 0.7.13以降とMicrosoftのDirect3D 9ランタイムが入った検証用の複製を使います。次のコマンドで作るFDには `RSDX9.EXE` だけが入ります。WindowsやDirectXのファイルは含みません。

```sh
Scripts/build-rs-voodoo2 --d3d9 --llvm-mingw "$LLVM_MINGW" --output "$WORK/rsdx9.hdm"
```

- ゲスト内で `A:\RSDX9.EXE` を実行するとハードウェア頂点処理、`A:\RSDX9.EXE /sw` ならWindowsのソフトウェア頂点処理です。どちらもHALで描画します。
- 640×480、800×600、1024×768で各RGB565とXRGBを試します。デバイスを作るのは1度だけです。解像度または色深度を変えるたび[Reset](https://learn.microsoft.com/en-us/windows/win32/api/d3d9helper/nf-d3d9helper-idirect3ddevice9-reset)を呼び、最初に登録した管理テクスチャとシェーダーを再使用します。
- 各モードで変換済みの頂点、インデックス付きの立体座標、頂点とピクセルのシェーダーを順に試します。手前の面の後に奥の面を重ね、深度検査も確かめます。最後は頂点シェーダーでUとVを反転し、ピクセルシェーダーでハードウェア頂点処理なら青、ソフトウェア頂点処理なら赤を足します。
- `Present` の前に中央128×128画素をすべて照合します。18フレームの合計は294,912画素です。解像度の変更中にWindowsのカーソルやウインドウの背景が混ざらないよう、試験用のウインドウが前面にある間だけポインタを隠し、終了時に戻します。

## Mac側でも表示を確認する

```sh
Scripts/test-rs-app-win2000 --app out/NP2A-RS.app --disk "$DISK" \
    --display rs-gpu --pci --memory-mb 256 --cpu-multiplier 96 \
    --issue --slice 4 --mode auto --frames 16900 --fast-until 12900 \
    --llvm-mingw "$LLVM_MINGW" --audio-buffer-ms 100 --flips \
    --rsdx9-fd 13900 --renderer metal
```

PCIを有効にしてインストールし、管理者で自動ログオンするディスクの例です。試験ごとに一時複製を作ります。`--rsdx9-sw` はWindowsの頂点処理、`--renderer cpu` はMacの描画先を切り替えます。2つは独立に指定できます。自動試験用のFDはゲスト内の照合がすべて通った場合だけ最後の画面を維持します。Macで頂点処理に応じた4色の領域と、その外側の背景を含む全786,432画素を確認し、描画命令の拒否やCPUへの再実行も調べます。

2026年12月27日、上記のDirectX 9.0cを導入した同じシステムを毎回複製し、ローカル署名済みの通常版（Mac側 `e8137b6`、ゲスト側0.7.13）で確認しました。

| Windowsの頂点処理 | Macの描画 | ゲストの照合 | 最終表示の照合 | Metal / CPUの三角形 |
| --- | --- | ---: | ---: | ---: |
| ハードウェア | Metal | 294,912 | 786,432 | 72 / 0 |
| ハードウェア | CPU | 294,912 | 786,432 | 0 / 72 |
| ソフトウェア | Metal | 294,912 | 786,432 | 72 / 0 |
| ソフトウェア | CPU | 294,912 | 786,432 | 0 / 72 |

どの組み合わせも不一致は0画素、デバイスの再設定は5回、描画命令の拒否と再実行は0件でした。アプリの最終画面を反対の頂点処理の期待値で検査すると、全4条件で不一致を検出しました。
