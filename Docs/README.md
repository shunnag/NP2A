# NP2A-RS ドキュメント · Documentation

**このブランチの入口**　[RSの使い方](RS/README.md) · [ビルド22の検証](RS/build22.md) · [コア](RS/core.md) · [複数CPU](RS/smp.md) · [計測結果](RS/results.md) · [再現手順](RS/tests.md) · [本流への移植](RS/port.md)

以下は本流と共通の操作や開発資料です。このブランチのアプリ名、保存先、CPUの設定、ビルドと配布の扱いは [RSの手順](RS/README.md) を参照してください。
For the experimental app, start with the [RS instructions](English.md). The shared guides below describe mainline app names and releases.

[初めての方へ](../README.md) · [Getting started](English.md)

## 使い方 · Using NP2A

| 日本語 | English |
| --- | --- |
| [基本操作](ja/guide.md) — 起動、マウス、キー入力、ステート、困ったとき | [User guide](en/guide.md) — Boot, input, save states and troubleshooting |
| [ディスクとROM](ja/disks.md) — イメージの作成・交換、ファイルの場所、共有フォルダ | [Disks and ROMs](en/disks.md) — Create and change disks, find files and share a folder |
| [モードと設定](ja/settings.md) — PC-9801とPC-9821の違い、リセット、設定の移行 | [Modes and settings](en/settings.md) — Compare machines, reset and import settings |
| [FM音源](ja/sound.md) — 音量、音源の選択、互換性、パッチ | [FM synthesis](en/sound.md) — Mixer, engine choice, compatibility and patch |
| [MIDIとSoundFont](ja/midi.md) — 音源の入手、切り替え、音量、音が出ないとき | [MIDI and SoundFonts](en/midi.md) — Download or switch banks, set levels and troubleshoot playback |

## 開発 · Development

| 日本語 | English |
| --- | --- |
| [fmgen版を作る](ja/fmgen.md) — Xcodeの準備、ビルド、音源の切り替え、手動更新 | [Build with fmgen](en/fmgen.md) — Xcode setup, build, engine selection and manual updates |
| [ビルド](ja/build.md) — Macアプリ、NP2Kit、コマンドライン、ビルドオプション | [Build guide](en/build.md) — Mac app, NP2Kit, command line and build options |
| [アプリのテスト](ja/testing.md) — 自動テスト、キー入力の指定、レポート | [App tests](en/testing.md) — Self-test, scripted keys and reports |
| [コアの性能と互換性](ja/performance.md) — 比較試験、測定条件、結果 | [Core performance and compatibility](en/performance.md) — Differential tests, workload and results |
| [PC-98 DOS の実測](ja/dos.md) — N98、G98、T98 の使い方と測定値 | [PC-98 DOS measurements](en/dos.md) — Running N98, G98 and T98 |
| [PC-9821のx87演算](ja/x87.md) — 精度の修正、高速化と検証結果 | [x87 arithmetic on PC-9821](en/x87.md) — Precision fixes, optimisations and measurements |
| [ymfm-fixの更新手順と設計](ja/ymfm-fix.md) — 上流の変更と見直す処理、対応するテスト | [Updating ymfm-fix](en/ymfm-fix.md) — Design, upstream changes and tests |
| [音源の高速化実験](ja/ymfm-experiments.md) — 採用理由、失敗例、測り直し方 | [Synthesis experiments](en/ymfm-experiments.md) — Decisions, failed trials and benchmarks |
| [保守](ja/maintenance.md) — ソース構成、依存関係の更新、CI、音源の配布 | [Maintenance](en/maintenance.md) — Source tree, dependency updates, CI and SoundFont hosting |

### NP2kaiとの対応 · NP2kai reference

- Windows版との対応表 · Windows mappings — [設定 / Settings](settings-map.tsv) · [メニュー / Menus](menu-map.tsv)
- コアが移植層に要求する機能 · Port contracts — [PC-9821 (IA-32)](port-contract.txt) · [PC-9801 (i286)](port-contract-i286.txt)
- [ローカルパッチ / Local patches](../Patches/NP2kai/README.md) · [上流向け報告の草稿 / Draft upstream reports](upstream-reports/)

## ライセンス · Licences

[NP2A](../LICENSE) · [サードパーティ / Third-party notices](../THIRD-PARTY-NOTICES.md) · [FluidR3 GM/GS](../Notices/FluidR3_GM_GS.txt)
