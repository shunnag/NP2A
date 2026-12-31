# NP2A-RS

<img src="Docs/images/np2a.png" align="right" width="96" height="96" alt="">

[English](Docs/English.md) · [設定と試し方](Docs/RS/README.md) · [設計](Docs/RS/core.md) · [実測](Docs/RS/results.md) · [本流への移植](Docs/RS/port.md)

**Appleシリコンで、最大8 CPUのPC-9821を動かす実験版です。** [NP2A](https://github.com/shunnag/NP2A/tree/main)のPC-9821用に、独自のx86コア「RS-CPU」とArm64 JIT、Metalを使う「RS-GPU」を開発しています。PC-9801は従来のV30／80286コアで動きます。

[NP2A 0.86.104.260905.21](https://github.com/shunnag/NP2A/releases/tag/v0.86.104.260905.21) をベースにしています。標準版と別のアプリとしてビルドでき、設定とステートも分かれます。[ビルド20での検証結果](Docs/RS/build20.md)

## PC-9800版のWindowsを動かす

PC-9821の初期設定は **2 CPU・64 MB・Xe10・86音源** です。以前の設定を使っている場合は「設定 → マシン → 2 CPUの設定を確認… → デフォルトに戻す」で構成を確認してから「適用」を押します。リセットの前にWindowsをシャットダウンしてください。

**[Windows 2000を2 CPUで使う](Docs/RS/windows2000-desktop.md)**　NP21/Wのドライバでシームレスマウスや86音源を使えます。普段の設定と接続ディスクを変えずに[コマンドラインから起動](Docs/RS/windows2000-desktop.md#コマンドラインから起動する)することもできます。[速度と待機時の測定](Docs/RS/windows2000-performance.md)

**[RS-GPUでDirectX 8.1を試す](Docs/RS/rs-gpu.md)**　Windows 2000内の3DMark2001 SEで17項目の数値を確認しました。Macの実時間での常時60 fpsは未達です。

**RSの実験**　[大きな画面で文字や画像を速く描く](Docs/RS/windows2000-nd2.md) · [ホイールをWindowsに送る](Docs/RS/windows2000-wheel.md) · [PCI対応のHDIコピーを作る](Docs/RS/windows2000-pci.md) · [Voodoo2を追加する](Docs/RS/rs3d.md)

内蔵 BIOS と16ドットフォントで起動できます。[実機 ROM の選択](Docs/ja/disks.md#romと保存ファイル)は「設定」→「一般」にあります。複数 CPU では内蔵 BIOS を使ってください。**ROM、OS、ディスクイメージは付属しません。** お手持ちの起動用ディスクイメージをコピーして使ってください。

Windows 2000 Professional 日本語版で、[このエディションの上限](Docs/RS/windows2000.md#エディションとcpu数)となる **2 CPU** が動作しました。初期版、SP4、SP4＋KB891861 v2で両CPUの計算結果を確認しています。下は初期版でCPU 0と1に浮動小数点の計算を割り当てたときの画面です。

| 2 CPUの使用率 | デバイス マネージャ |
| :---: | :---: |
| [![CPU使用率100%で、左右の履歴にそれぞれ負荷が出ている](Docs/images/rs-win2000-cpus.png)](Docs/images/rs-win2000-cpus.png) | [![PC-9800 MPS マルチプロセッサのプロパティ。製造元はNEC、状態は正常](Docs/images/rs-win2000-mps.png)](Docs/images/rs-win2000-mps.png) |

<details>
<summary>Windows 2000でVoodoo2のSLIとMetalを試す</summary>

[![Direct3D 7で頂点を変換し、RS3Dで描画した惑星と立体の環](Docs/images/rs3d-direct3d7.png)](Docs/RS/rs3d.md)

[設定 → マシン → PCI](Docs/RS/rs3d.md) で1枚または2枚のSLIを選べます。自作ドライバRS3Dでは、Direct3D 7で座標変換と照明を計算する惑星や、[テクスチャ付きのパズル](Docs/images/rs3d-texture.png)など、3本のデモを試せます。通常のディスクにはゲーム用のHALは含みません。[対応範囲と実測](Docs/RS/voodoo2.md)

[![Windows 2000のDirect3D 7 HALで描く「Tiles」。SLI、Metal、16ビットの奥行き判定](Docs/images/rs3d-tiles.png)](Docs/RS/windows2000-xpdm.md)

[Direct3D 7用の自作ドライバを導入する](Docs/RS/windows2000-xpdm.md#セットアップ用フロッピーでの導入) · 別の複製にNPDISPとVoodoo2を用意し、「Tiles」でFを押すと全画面、Mで陰影を切り替えられます。[PCIに接続した2枚](Docs/images/rs3d-pci.png) · [DirectXの診断結果](Docs/images/rs3d-dxdiag.png)

[DirectX 8.1bの準備と動作確認](Docs/RS/windows2000-dx8.md) · Windows 2000用の自作ドライバとMetalで、座標変換、照明、テクスチャを試せます。[DOS版Fatal RacingのGlide走行試験](Docs/RS/glide-at.md)には開発用の別ビルドを使います。

[![SLIで連続描画した2本の輪の最初のコマ](Docs/images/rs-voodoo2-orbit.png)](Docs/RS/voodoo2.md#パケット3で立体を動かす)

[透視補正とバイリニア補間の試験画像を見る](Docs/RS/voodoo2.md#透視補正とテクスチャの境界)

</details>

<details>
<summary>SP4＋KB891861 v2 適用後の1 CPUと2 CPUを見比べる</summary>

同じ更新済みディスクを複製し、Macアプリで起動しました。2 CPU用のHALを使うので、1 CPUでもAPICを有効にしています。グラフはWindowsから見たCPU使用率です。

| 1 CPU | 2 CPU |
| :---: | :---: |
| [<img src="Docs/images/rs-win2000-app-1.png" width="420" alt="タスク マネージャのCPU使用率の履歴が1つ">](Docs/images/rs-win2000-app-1.png) | [<img src="Docs/images/rs-win2000-app.png" width="420" alt="タスク マネージャのCPU使用率の履歴が2つ">](Docs/images/rs-win2000-app.png) |

[CPU 0と1の計算結果](Docs/images/rs-win2000-context.png) · [更新の一覧](Docs/images/rs-win2000-updates.png) · [初期版をAPIC付き1 CPUで起動](Docs/images/rs-win2000-1-apic.png)

</details>

<sub>Microsoft Windows 2000 Professional · Used with permission from Microsoft.</sub>

[セットアップとHALの選択](Docs/RS/windows2000.md) · [更新後の画面](Docs/RS/windows2000.md#更新後の2-cpuとカーネル) · [計算時間](Docs/RS/windows2000.md#windowsでの測定結果) · [x87の高速化](Docs/RS/x87.md)

測定値をグラフで見るには、リポジトリのルートで `Scripts/report-rs-fpu RS-FPU.html` を実行して、生成されたHTMLを開きます。Python 3だけで作成でき、Windowsのディスクは不要です。

## Macで試す

Appleシリコン、macOS 27.3以降、Xcode 27.3、Python 3.9以降が必要です。初めて取得するときは次の手順を使います。すでに `NP2A-RS` ブランチにいる場合は3行目から実行します。

```sh
git clone --branch NP2A-RS https://github.com/shunnag/NP2A.git NP2A-RS
cd NP2A-RS
git submodule update --init Vendor/NP2kai Vendor/ymfm-fix Vendor/NeiroKit
Scripts/build-mac --test
Scripts/test-rs-lab --build-only --write-disk out/CPU-Lab.hdm
open out/NP2A-RS.app
```

1. 「設定」→「マシン」で **PC-9821** を選び、「CPUの種類」を **RS-CPU (IA-32)** にします。
2. まずは **2 CPU** と **自動（Arm64 JIT）** を選びます。互換機種はVXまたはVMにし、内蔵BIOSを使います。
3. 作成した `CPU-Lab.hdm` をFDD1へドロップし、**⌥⌘R** でリセットします。各CPUの計算結果と共有カウンタを画面で確認できます。

| [Linux/98で4 CPU](Docs/RS/smp.md#linux98を動かす) | [CPU Labで8 CPU](Docs/RS/README.md#cpu-lab) |
| :---: | :---: |
| [<img src="Docs/images/rs-linux98-4.png" width="420" alt="Linux/98が4 CPUを認識し、4個すべてでプログラムを実行した画面">](Docs/images/rs-linux98-4.png) | [<img src="Docs/images/rs-lab.png" width="420" alt="CPU Labで8 CPUが整数演算、メモリ、SSE2と共有カウンタの試験を完了した画面">](Docs/images/rs-lab.png) |

普段のソフトには **1 CPU** を推奨します。複数CPUを使うには対応OSが必要です。TSOは任意です。実験版の設定・保存場所は本流と分けてあり、自動更新はありません。お手持ちのディスクはコピーしてお使いください。

Windows用の試験と同じ計算を、[CPU Labのx87版](Docs/RS/README.md#cpu-labでx87を試す)でOSなしでも実行できます。[4 CPUの結果](Docs/images/rs-lab-x87-4.png) · [8 CPUの結果](Docs/images/rs-lab-x87-8.png)

[OSの動作検証](Docs/RS/smp.md) · [テストを再現する](Docs/RS/tests.md) · [共通の使い方](Docs/README.md) · [MITライセンス](LICENSE) · [第三者のライセンス](THIRD-PARTY-NOTICES.md)
