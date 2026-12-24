# RS-GPUでWindows 2000のDirect3D 8を動かす

[実験版の入口](README.md) · [Windowsの準備](windows2000-dx8.md) · [RS-CPUの命令変換](rs-cpu.md)

RS-GPUは、PC-9821のWindows 2000向けに作った仮想のグラフィックスアダプタです。デスクトップとDirect3Dを同じ画面で使います。x86のWindows、DirectX 8.1b、アプリケーション、表示ドライバをゲストで実行し、Mac側のMetalで座標変換、照明、頂点シェーダー、ピクセルシェーダーとラスタライズを分担します。

| 目的 | Windowsの表示ドライバ | NP2A-RSの画面 | Voodoo2 |
| --- | --- | --- | --- |
| RS-GPUでDirect3D 8を試す | RS-GPU 0.7.7 | RS-GPU | なし |
| 以前のT&LやSLIを検証する | [TL 0.5.11](windows2000-dx8.md) | NPDISP | 1枚か2枚 |
| 以前のDirect3D 7を検証する | [RS2DとRS3D](windows2000-xpdm.md) | NPDISP | 1枚か2枚 |

Voodoo2用の3dfx公式ドライバやRS3D.SYSはRS-GPUには不要です。[DOSのGlide実験](glide-at.md)は別の環境で行っています。DirectX 8.1の全機能や既存のGlide作品の互換性は未検証です。

## 導入手順

1. Windows 2000 Professional PC-9800シリーズ版の**検証用HDDの複製**を用意します。PCIとCPUの構成はインストール時に合わせます。今回の検証環境はSP4とKB891861 v2を適用済みの2 CPU、256 MBです。[DirectX 8.1bを導入](windows2000-dx8.md#directx-81bの導入)しておきます。
2. [ビルド環境と3つのヘッダー](windows2000-dx8.md#ドライバをビルドする)を用意します。リンク先で `llvm` と `headers` を設定した同じターミナルで、以下のコマンドを使います。出力先は未使用のファイル名にします。

```sh
mkdir -p out
Scripts/build-rs-voodoo2 --rs-gpu \
    --llvm-mingw "$llvm" --ddi-headers "$headers" \
    --output out/NP2A-RS-GPU-Setup.hdm
```

3. 今の画面設定でWindowsを起動し、作ったディスクをフロッピー1に入れます。管理者として `A:\RSSETUP.EXE` を起動し、対象が「NP2A-RS RS-GPU」であることを確認します。実験用の未署名ドライバです。ディスクを取り出し、Windowsをシャットダウンします。
4. Voodoo2を **なし** にしてから画面に **RS-GPU** を選んで起動します。一時的に指定する例を示します。PCIを有効にして導入したゲストを想定しています。

```sh
out/NP2A-RS.app/Contents/MacOS/NP2A-RS \
    --windows-2000 "/path/to/Windows 2000 RS-GPU.hdi" \
    --display rs-gpu --pci --voodoo2 0 --memory-mb 256
```

5. もう一度フロッピーを入れ、`A:\RSSETUP.EXE` で認識を確認します。[ディスク内の手順](../../Guest/Windows2000/Voodoo2/d3d8/setup-gpu-ja.txt)に沿って、`A:\RSDX8.EXE` に `/info`、`/xrgb`、`/vs`、`/ps`、`/cube`、`/rtt` を順に指定して試します。戻す場合は導入前のHDDと画面設定を組み合わせます。

## Macの実時間で測る

[3DMark2001 SE](https://benchmarks.ul.com/legacy-benchmarks) Build 330で、1024×768、32ビット、Hardware T&L、全17項目を指定します。1回の起動で1周だけ測ります。記録前にほかのDirect3Dプログラムを起動したり、途中のステートから再開したりすると境界が変わります。

```sh
log="$(mktemp)"
NP2A_RS_GPU_TIMING=1 NP2A_RS_ISSUE=1 NP2A_RS_SLICE=4 \
    out/NP2A-RS.app/Contents/MacOS/NP2A-RS \
    --windows-2000 "/path/to/Windows 2000 RS-GPU.hdi" \
    --display rs-gpu --pci --voodoo2 0 --memory-mb 256 \
    --cpu-multiplier 96 2>"$log"
Scripts/report-rs-gpu --suite-2001 "$log"
```

- [計測点](../../Sources/NP2Core/rs/voodoo2/timing8.h)は、新しく描画したバッファをWindowsが表示に使ったときです。同一バッファの再表示、Metalの中間描画、モニターの走査、仮想CPUの時計はフレーム数に含めません。Macの物理パネルで実際に発光した時刻は測っていません。
- [集計](../../Scripts/report-rs-gpu)は17個のロード画面と本編の境界を確認し、各本編の最初の表示から最後の表示までの全区間を調べます。ロード中は別扱いです。開始直後の停止も含め、1区間でも `経過ナノ秒 × 60 > 1,000,000,000` なら常時60 fpsには届きません。
- 最後の画面モード変更の有無を `mode_change_after_last`、拒否数を `refused` で確認します。途中停止したログでも末尾が最後のテストに見える場合があります。必ずゲストで結果画面と17個の数値を確認します。画面崩れ、表示の欠落、描画順序は独立して確認します。
- `NP2A_RS_ISSUE` は[試験用命令コスト](rs-cpu.md)、`NP2A_RS_SLICE` は一方が待機するときにまとめる時間の上限です。初期値と比較する場合は両方外します。倍率やスケジューラを変更した場合、Windowsとアプリが実行する仕事量も変わります。

## 最初に全17項目で数値が出た構成

M4 Max上でWindows 2000を起動したRSコアの検証用ビルドで、**3372 3DMarks** と17個の数値を確認しました。仮想CPUは96倍、上の計測例と同じ設定です。Macの実時間では **69,774区間中26,655区間が1/60秒超** でした。目標の常時60 fpsは未達です。

以下は2026年12月24日の開発中の基準値です。ゲスト内の値は単位表記のないものがfpsです。Macの平均は各テストでの新しい表示の間隔から求めたfpsです。3DMark本体はWindows 2000内で実行しました。

| テスト | ゲスト表示 | Mac平均fps | 最長間隔ms | 遅延区間 / 全区間 |
| --- | ---: | ---: | ---: | ---: |
| Car Chase Low | 21.7 | 5.86 | 8946.4 | 522 / 522 |
| Car Chase High | 5.5 | 1.25 | 23461.1 | 144 / 144 |
| Dragothic Low | 47.6 | 20.36 | 166.6 | 1407 / 1407 |
| Dragothic High | 27.9 | 8.58 | 279.6 | 894 / 894 |
| Lobby Low | 39.8 | 12.24 | 1622.9 | 1491 / 1491 |
| Lobby High | 13.9 | 3.94 | 1159.6 | 520 / 520 |
| Nature | 66.9 | 14.70 | 1373.0 | 3544 / 3544 |
| Fill Rate Single | 20318.9 MTexels/s | 49.48 | 223.8 | 3578 / 4037 |
| Fill Rate Multi | 33208.8 MTexels/s | 74.15 | 92.2 | 366 / 6598 |
| High Polygon 1 | 187.3 MTriangles/s | 58.84 | 186.0 | 327 / 1788 |
| High Polygon 8 | 98.1 MTriangles/s | 43.86 | 45.1 | 937 / 937 |
| Environment Bump Mapping | 38.1 | 28.34 | 75.6 | 495 / 495 |
| DOT3 | 100.0 | 56.64 | 148.0 | 647 / 1000 |
| Vertex Shader | 25.7 | 13.70 | 168.6 | 257 / 257 |
| Pixel Shader | 47.8 | 47.66 | 55.8 | 573 / 573 |
| Advanced Pixel Shader | 438.3 | 26.23 | 127.8 | 7450 / 7450 |
| Point Sprites | 1905.8 MSprites/s | 77.61 | 134.9 | 3503 / 38117 |

この走行では画像や途中状態の採取と別のビルドを並行しています。当時の記録形式には最後のモード変更の印がなく、終了はゲストの結果画面で確認しました。Metalに渡す処理の拡張前の値で、現在のアプリの性能保証には使えません。ゲームテストが一つ欠けると全体のスコアが出ないこともありました。17個の数値が出ても頂点・色・奥行きがすべて正しいとは判断できません。

## 描画の検証と移植の単位

- [Windows側](../../Guest/Windows2000/Voodoo2/d3d8/)はDirect3Dの状態、頂点、インデックスとテクスチャを指定します。[ホスト側](../../Sources/NP2Core/rs/voodoo2/mesh8.h)で範囲と命令を検査し、描画に必要なデータだけを保持します。Metalが失敗した場合は元の順番でCPU描画をやり直します。
- [Metal側](../../Sources/NP2Core/rs/voodoo2/mesh_metal8.h)は変換済みの三角形、オブジェクト座標のメッシュと点を同じパスで順番に処理します。頂点・ピクセルプログラムには検証済みの命令を使います。Direct3D 8の画素中心とMetalの差はビューポートで調整します。
- Advanced Pixel Shaderの水面で黒い継ぎ目が出ました。重ね描きの頂点位置は同一で、座標の不変性を指定しても改善しませんでした。奥行き判定で隣の画素が抜ける前に、2×2画素からテクスチャ座標の変化量を求めると解消しました。水面・樹木・飛行の各場面を2回ずつ再開し、同じ時点の画面が完全一致しました。自作の小さな検査だけではこの症状を再現できませんでした。
- [Metalのシェーダー選択](../../Sources/NP2Core/rs/voodoo2/mesh_metal8.h)では、頂点色のみ、基本テクスチャ1枚、圧縮・ミップマップ付き1枚、頂点シェーダーと固定機能の組み合わせを分けます。ピクセルシェーダーが指定されたときや専用パイプラインを用意できないときは汎用経路で描画します。
- `Scripts/test-rs-xpdm --check --verify-metal` はWindowsやベンチマーク本体なしで実行できます。色・奥行き、データの寿命、異なる描画を混ぜた順番、Metalエラーからの復旧を検査します。ゲストのディスク、製品情報や外部のドライバはリポジトリに含めません。
- RS専用の仮想ハードウェアや命令コストを通常版へ持ち込む予定はありません。NP21/Wへの移植を考える場合は、Windows側の呼び出し規約、描画データの検証、Mac固有の計測と描画を別々に扱えます。
