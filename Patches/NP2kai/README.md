# Patches/NP2kai: アップストリームのNP2kaiへのパッチ

[English](#english)

`Vendor/NP2kai`は特定のリビジョンに固定したアップストリームのNP2kaiそのもので、編集しません。NP2Aがアップストリームのファイルに必要とするわずかな変更は、ここにパッチとして置き、対象のファイルの追跡済みのコピーに適用しておきます。

    Patches/NP2kai/NNNN-what.patch        変更（ヘッダー付き）
    Sources/NP2Core/patched/<path>        アップストリームの<path>にパッチを適用したもの
    Package.swift, NP2A-PATCHED-SOURCES   コピーからコンパイルするソースの一覧

`Scripts/patch-upstream`はコピーを作り直します。`Scripts/patch-upstream --check`（CIと`Scripts/bump-upstream`が実行します）は、コピーが「アップストリームのファイルとパッチ」とバイト単位で一致しないとき、パッチが当たらなくなったとき、Package.swiftの一覧と食い違うときに失敗します。コピーは追跡済みなので、ビルドに追加の手順は要りません。

コピーとパッチには、変更したアップストリームのファイルのライセンスがそのまま適用されます（`THIRD-PARTY-NOTICES.md`を参照）。NP2A自体のMITライセンスは適用されません。

## 決まり

- パッチは、ポート層ではうまく回避できないアップストリームの不具合を直すためのものです。機能やポートのコードは`Sources/NP2Core/port`に置きます。
- 1つのパッチで直す不具合は1つです。パッチは名前の順に適用されます。
- パッチを当てられるのは、コアがコンパイルするソース（Package.swiftの一覧）だけです。ヘッダーなどのインクルードされるファイルには当てられません。コピーは、そのファイルをインクルードするすべてのファイルに対して元のファイルの代わりにはなれないためです。
- `sound/fmgen`には、ライセンスを検討するまでパッチを当てません。fmgenのライセンスには、変更した版についての条件があります。
- 差分はアップストリームのファイルのそのままの差分（アップストリームのルートからの`a/<path>`と`b/<path>`、アップストリームの改行コード）にし、そのままアップストリームに送れる形にします。
- 差分の前に、次のヘッダーを英語で書きます。

      Subject: <file>: <what the patch does>
      Upstream-Status: not reported | reported <URL> | fixed upstream in <commit>
      Since: <upstream commit that introduced the defect, if known>

      What: <the change>
      Why: <what went wrong without it, and how that was seen>

## パッチを追加する

1. アップストリームのファイルを`Sources/NP2Core/patched/<path>`にコピーし、編集します。
2. ヘッダーを書き、その後に
   `diff -u --label a/<path> --label b/<path> Vendor/NP2kai/<path> Sources/NP2Core/patched/<path>`
   の出力を続けます。
3. Package.swiftのNP2A-PATCHED-SOURCESに`"<path>"`を加えます。
4. `Scripts/patch-upstream`を実行し、続けて`Scripts/patch-upstream --check`、
   `Scripts/port-contract`、`swift build`、`swift test`を実行します。

## アップストリームが進んだとき（Scripts/bump-upstream）

`Scripts/bump-upstream`は最初に`Scripts/patch-upstream`を実行します。パッチごとの結果:

- **applies**: 新しいアップストリームのファイルからコピーを作り直します。
- **applies, hunks moved**: 同上です。都合のよいときに、パッチの行番号を更新します（上の手順2）。
- **upstream has it**: アップストリームが同じ変更をしました。パッチを廃止します。
- **conflict**: アップストリームが同じ行を変更しました。その変更を読み、不具合が直っていればパッチを廃止し、直っていなければ新しいファイルに対してパッチを作り直します。

## パッチを廃止する

パッチのファイルを削除し、ほかのパッチが変更しないファイルをNP2A-PATCHED-SOURCESから外して、`Scripts/patch-upstream`を実行します。要らなくなったコピーはこれで削除されます。

---

## English

`Vendor/NP2kai` is upstream NP2kai at a pinned revision and is never edited.
The few changes NP2A needs in upstream files are kept here as patches and are
applied before the build, to tracked copies of the affected files:

    Patches/NP2kai/NNNN-what.patch        the change, with a header
    Sources/NP2Core/patched/<path>        upstream's <path> with the patches applied
    Package.swift, NP2A-PATCHED-SOURCES   the sources compiled from a copy

`Scripts/patch-upstream` regenerates the copies and `Scripts/patch-upstream
--check` (CI, `Scripts/bump-upstream`) fails when a copy is not exactly
"upstream's file plus the patches", when a patch no longer applies, or when
the list in Package.swift differs. A build needs no extra step: the copies
are tracked.

The copies and the patches stay under the licence of the upstream file they
change (see `THIRD-PARTY-NOTICES.md`); NP2A's own MIT licence does not apply
to them.

### Rules

- A patch fixes a defect of upstream that the port layer cannot work around
  well. Features and port code belong in `Sources/NP2Core/port`.
- One defect per patch. Patches are applied in the order of their names.
- Only sources that a core compiles can be patched (the lists in
  Package.swift). Headers and other included files cannot: a copy cannot take
  the place of the original for every file that includes it.
- No patch for `sound/fmgen` without a licence review: fmgen's licence has
  conditions on changed versions.
- The diff is a plain diff of upstream's files (`a/<path>`, `b/<path>`
  from upstream's root, upstream's line ends), fit to send upstream as it is.
- The header, before the diff:

      Subject: <file>: <what the patch does>
      Upstream-Status: not reported | reported <URL> | fixed upstream in <commit>
      Since: <upstream commit that introduced the defect, if known>

      What: <the change>
      Why: <what went wrong without it, and how that was seen>

### Adding a patch

1. Copy the upstream file to `Sources/NP2Core/patched/<path>` and edit it.
2. Write the header, then append
   `diff -u --label a/<path> --label b/<path> Vendor/NP2kai/<path> Sources/NP2Core/patched/<path>`.
3. Add `"<path>"` to NP2A-PATCHED-SOURCES in Package.swift.
4. Run `Scripts/patch-upstream`, then `Scripts/patch-upstream --check`,
   `Scripts/port-contract`, `swift build` and `swift test`.

### When upstream moves (Scripts/bump-upstream)

`Scripts/bump-upstream` runs `Scripts/patch-upstream` first. Per patch:

- **applies**: the copies are rewritten from the new upstream files.
- **applies, hunks moved**: the same; refresh the patch's line numbers when
  convenient (step 2 above).
- **upstream has it**: upstream made the same change. Retire the patch.
- **conflict**: upstream changed the same lines. Read upstream's change: if
  it fixes the defect, retire the patch; if not, redo the patch on the new
  file.

### Retiring a patch

Delete the patch file, remove from NP2A-PATCHED-SOURCES the files no other
patch changes, and run `Scripts/patch-upstream`, which removes their copies.

---

This README: Copyright (c) 2026 shunnag. MIT licence (see `LICENSE`).
