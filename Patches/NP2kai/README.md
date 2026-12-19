# NP2kaiのローカルパッチ

[English](#english) · [開発と保守](../../Docs/ja/maintenance.md) · [報告の草稿 / Draft reports](../../Docs/upstream-reports/README.md)

`Vendor/NP2kai`は固定した上流のソースのままにします。移植層で対処できない不具合を、ここにあるパッチで修正します。通常のビルドは[パッチ適用済みのコピー](../../Sources/NP2Core/patched/)をそのまま使います。

## パッチ一覧

| Patch | 変更内容 | Change |
| --- | --- | --- |
| [0001](0001-opna-reset-fmgen-leak.patch) | リセット時に古いfmgenチップを解放 | Release the previous fmgen chip on OPNA reset |
| [0002](0002-opl3-bind-one-generator-with-mame.patch) | OPL3の二重発音を防止 | Use a single OPL3 generator when MAME is enabled |
| [0003](0003-sound-room-for-32-streams.patch) | ミキサーの上限を16から32に拡張 | Allow 32 sound streams so additional sources remain audible |
| [0004](0004-diskdrv-scsi-paths.patch) | 設定したSCSIドライブ4台のパスだけを使用 | Use the four configured SCSI paths |
| [0005](0005-oplgen-decay-end.patch) | OPLの減衰を無音の位置で停止 | Stop the OPL envelope at the silent endpoint |
| [0006](0006-opl-restore-held-notes.patch) | Sound Orchestra系のステート復元時に持続音とリズムを再現 | Restore sustained notes and rhythm on Sound Orchestra boards |
| [0007](0007-diskdrv-failed-floppy.patch) | フロッピーの交換失敗時に待機を解除して通知 | Clear and report a failed floppy insertion |
| [0008](0008-newdisk-initial-sectors.patch) | THD・Virtual98 HDDの先頭セクタと容量を初期化 | Initialise THD and Virtual98 HDD images to the declared size |
| [0009](0009-newdisk-one-megabyte.patch) | 1 MBのNHD・HDIを作成可能にする | Preserve the 1 MB geometry of NHD and HDI images |
| [0010](0010-ymfm-opl3-key-request.patch) | 新しいマシンへのステート復元時にOPL3の持続音が鳴り直すのを防止 | Clear pending OPL3 key-on requests on reset and restore |

各パッチのヘッダーに対象ファイル、理由、上流への報告状況を記載しています。パッチとコピーには、変更したファイルの[上流のライセンス](../../THIRD-PARTY-NOTICES.md)が適用されます。

## パッチを追加する

1. 移植固有の機能は[移植層](../../Sources/NP2Core/port/)に実装します。パッチは1件の不具合につき1つとし、コアが直接コンパイルするソースだけを対象にします。ヘッダーなどのインクルードファイルと、ライセンス上の変更条件がある`sound/fmgen`は対象外です。
2. 元ファイルを作業用にコピーし、既存のパッチが同じファイルを変更している場合は先に適用します。この状態と修正後の差分を上流と同じ改行で作ります。ファイル名順に適用できるよう`NNNN-what.patch`とし、[下記の共通書式](#format)で英語のヘッダーを付けます。
3. [Package.swift](../../Package.swift)の`NP2A-PATCHED-SOURCES`に上流ルートからの相対パスを1回だけ追加します。
4. リポジトリのルートで[下記の検査](#checks)を実行します。パッチ、適用済みコピー、ソース一覧と生成ファイルの差分を一緒に確認します。

[Scripts/patch-upstream](../../Scripts/patch-upstream)は名前順にパッチを適用し、コピーの置き場所に合わせて相対インクルードを調整します。`--check`は書き込まずに、パッチの適用可否、コピーの全バイト、ソース一覧を照合します。コピーの直接編集は再生成時に上書きされます。

## 上流更新と廃止

[Scripts/bump-upstream](../../Scripts/bump-upstream)で更新する際も同じ順序で適用します。

| 結果 | 対応 |
| --- | --- |
| `applies` | 新しい上流ファイルからコピーを再生成 |
| `applies, hunks moved` | 適用可能。必要に応じて行番号を更新 |
| `upstream has it` | 上流に同じ変更があることを確認して廃止 |
| `conflict` | 上流の修正で解決したか確認し、必要なら新しい版で差分を作り直す |

廃止時はパッチを削除し、ほかのパッチが触れないファイルだけをソース一覧から外します。再生成で不要なコピーも削除されます。

## English

The [patch index above](#パッチ一覧) lists the local fixes applied to the pinned NP2kai sources. Keep `Vendor/NP2kai` pristine. Both cores compile the [checked-in copies](../../Sources/NP2Core/patched/). Patches and copies retain the [original file licences](../../THIRD-PARTY-NOTICES.md).

1. Put port-specific features in the [port layer](../../Sources/NP2Core/port/). Use one patch per upstream defect that cannot be handled there. Only directly compiled sources are eligible. Included files and `sound/fmgen` are excluded. The fmgen licence has conditions on modified versions.
2. Work on a scratch copy. Apply earlier patches touching the file first. Diff that baseline against your fix, preserving upstream line endings. Choose a `NNNN-what.patch` filename in application order and prepend the English header below.
3. List each affected path once in `NP2A-PATCHED-SOURCES` in [Package.swift](../../Package.swift), relative to the upstream root.
4. Run the [checks](#checks) from the repository root. Review the patch, copies, source list and generated files together.

[Scripts/patch-upstream](../../Scripts/patch-upstream) applies patches in filename order and adjusts relative includes in the copies. Direct edits to the copies are overwritten. With `--check` it verifies applicability, every byte of each copy and the manifest without rewriting anything.

When [updating upstream](../../Docs/en/maintenance.md), `applies` means the copy can be regenerated. For `applies, hunks moved`, refresh line numbers when convenient. For `upstream has it`, verify the upstream change and retire the patch. On `conflict`, check whether the new code fixes the problem, then retire or rework the patch.

To retire a patch, delete it and remove only paths untouched by remaining patches from the source list. Regenerating removes the obsolete copies.

## Format

```text
Subject: <file>: <what the patch does>
Upstream-Status: not reported | reported <URL> | fixed upstream in <commit>
Since: <introducing upstream commit, if known>

What: <the change>
Why: <the problem and how it was observed>
```

```sh
diff -u -L "a/$path" -L "b/$path" "$before" "$after"
```

## Checks

```sh
Scripts/patch-upstream
Scripts/patch-upstream --check
Scripts/port-contract
swift build
swift test
Scripts/build-mac --test
```

[Mac版のビルド](../../Docs/ja/build.md) · [Mac build guide](../../Docs/en/build.md)

Copyright (c) 2026 shunnag. This README is covered by the [MIT licence](../../LICENSE).
