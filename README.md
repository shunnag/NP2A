# NP2A-RS

<img src="Docs/images/np2a.png" align="right" width="96" height="96" alt="">

[English](Docs/English.md) · [設定と試し方](Docs/RS/README.md) · [設計](Docs/RS/core.md) · [実測](Docs/RS/results.md) · [本流への移植](Docs/RS/port.md)

**Appleシリコンで、最大8 CPUのPC-9821を動かす実験版です。** [NP2A](https://github.com/shunnag/NP2A/tree/main)のPC-9821用に、独自のx86コア「RS」とArm64 JITを開発しています。PC-9801は従来のV30／80286コアで動きます。

## Macで試す

Appleシリコン、macOS 27.3以降、Xcode 27.3、Python 3.9以降が必要です。`NP2A-RS` ブランチのルートで実行します。

```sh
git submodule update --init Vendor/NP2kai Vendor/ymfm-fix Vendor/NeiroKit
Scripts/build-mac --test
Scripts/test-rs-lab --build-only --write-disk out/CPU-Lab.hdm
open out/NP2A-RS.app
```

1. 「設定」→「マシン」で **PC-9821** を選び、「CPUの種類」を **RS (IA-32)** にします。
2. まずは **2 CPU** と **自動（Arm64 JIT）** を選びます。互換機種はVXまたはVMにし、内蔵BIOSを使います。
3. 作成した `CPU-Lab.hdm` をFDD1へドロップし、**⌥⌘R** でリセットします。各CPUの計算結果と共有カウンタを画面で確認できます。

<img src="Docs/images/rs-lab.png" width="640" alt="CPU Labで8 CPUが整数演算、メモリ、SSE2と共有カウンタの試験を完了した画面">

普段のソフトには **1 CPU** を推奨します。複数CPUを使うには対応OSが必要です。TSOは任意です。実験版の設定・保存場所は本流と分けてあり、自動更新はありません。お手持ちのディスクはコピーしてお使いください。

[OSの動作検証](Docs/RS/smp.md) · [テストを再現する](Docs/RS/tests.md) · [共通の使い方](Docs/README.md) · [MITライセンス](LICENSE) · [第三者のライセンス](THIRD-PARTY-NOTICES.md)
