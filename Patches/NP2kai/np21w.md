# NP21/W の更新を NP2kai に先行して取り込む

[パッチの一覧](README.md) · [適用順と再現条件](review.md) · [更新手順](../../Docs/ja/maintenance.md)

ビルドの基点は引き続き `Vendor/NP2kai` の固定コミットです。[NP21/W の更新履歴](https://simk98.github.io/np21w/version.html)
と[配布ソース](https://simk98.github.io/np21w/download.html)から必要な動作だけを選びます。
NP2kai が同じ修正を取り込んだら、重複する差分だけを外せる単位に分けておきます。
[バージョン番号](../../App/Version.xcconfig)の `NP21W_REVISION` は Kai が統合した版を示します。個別の先行移植だけでは更新しません。

## 先に直すとき

1. 版、配布物、変更箇所、利用条件を確認します。同名の内部 ZIP があるため内容をハッシュで区別します。
   修正前の Kai で不具合が出る入力と、変えてはいけない動作の両方を試験にします。
2. そのまま移せる修正と、共通の症状を Kai 向けに直す場合を区別します。1 件を 1 パッチにし、
   由来をヘッダーに、先に当てるパッチと試験条件を [review.md](review.md) に記録します。
   追加の修正は別番号にします。共通コアの差分は RS の機能から独立させます。
3. 下の表に、**同じ機能を実装できる別の場所**と検査スクリプトを追加します。
   変更ファイルはパッチから読み取ります。追加欄には固定中の Kai にあるパスを指定します。
   NP21/W への提案用差分や Windows 専用のドライバは、Kai 用の適用列に入れません。

## 照合する機能

版は移植元または比較対象です。移植と記したのは 0117・0142・0144 です。
他の行では同じ領域に手が入っても、Kai 用の修正がすべて不要になるとは限りません。

| パッチ | NP21/W | 比較する動作 | 追加で確認する Kai のソース | Scripts 内の試験 |
| --- | --- | --- | --- | --- |
| [0025](0025-i286-single-step.patch) | rev108β8 | 80286 と V30 の TF 再設定。SS 読み込み直後と割り込み時の IP は別に確認 | `i286c/i286c.h` `i286c/i286c.mcr` `i286c/i286c_mn.c` `i286c/i286c_0f.c` | `test-core-patch` |
| [0095](0095-ia32-single-step.patch) | rev108β8 | IA-32 の TF、IF と反復命令の途中の停止を区別 | `i386c/ia32/cpu.h` `i386c/ia32/interface.c` | `test-core-clocks` |
| [0117](0117-ide-init.patch) | rev108β7 | 移植。IDE 初期化 8300h とドライブ別の検出を区別 | `bios/sxsibios.h` | `test-core-devices` |
| [0137](0137-atapi-read-cd.patch) | rev108β8 | READ CD の複数セクタ転送、READ CD MSF の先頭より前、ゼロ長とメディアなし | `diskimage/cddfile.c` `fdd/sxsicd.c` | `test-core-devices` |
| [0138](0138-ia32-resume-flag.patch) | rev108β8 | 例外と反復の中断時に保存する RF と再開後のフラグ | `i386c/ia32/cpu.h` `i386c/ia32/exception.h` | `test-core-clocks` |
| [0139](0139-ia32-resume-compare.patch) | rev108β8 | 0138 の関連修正。CMPS と SCAS の途中再開で比較を二重に進めない | `i386c/ia32/instructions/string_inst.c` | `test-core-clocks` |
| [0140](0140-ia32-sysenter.patch) | rev108β7 | SYSENTER と SYSEXIT の CS、SS、特権、SEP がない場合 | `i386c/ia32/instructions/system_inst.h` `i386c/ia32/cpu.h` | `test-core-clocks` |
| [0141](0141-atapi-cd-parity.patch) | rev108β8 | 0137 に追加。生セクタの P と Q を別々に壊した場合と検査無効時 | `diskimage/cddfile.c` `diskimage/cddfile.h` | `test-core-devices` |
| [0142](0142-scsi-boot-keys.patch) | rev108β7 | 移植。SCSI 単独起動時の Tab と複数の機器での待ち時間 | `bios/bios.c` | `test-core-devices` |
| [0143](0143-ia32-exec-break.patch) | rev108β8 | 実行前の停止、SS 変更直後の抑制、反復命令の再開 | `i386c/ia32/cpu.c` `i386c/ia32/cpu.h` | `test-core-clocks` |
| [0144](0144-hostdrv-dos3-create.patch) | rev108β6 | 移植。DOS 3 の作成直後の書き込みと読み取り専用で開いた場合 | `generic/hostdrv.h` | `test-core-devices` |
| [0151](0151-i286-lock-prefix.patch) | rev108β8 | 80286 の LOCK の前に付いたセグメント指定と反復指定を維持。V30 の処理と区別 | `i286c/i286c.c` `i286c/i286c.h` | `test-core-devices` |
| [0153](0153-i286-trap-boundaries.patch) | rev108β8 | 0025 に追加。80286 の SS 読み込み、次が HLT のときの IP、POPF と IRET の TF 解除 | `i286c/i286c.h` `i286c/i286c_0f.c` | `test-core-devices` |
| [0154](0154-i286-visible-flags.patch) | rev108β8 | 80286 の予約ビットを AH とスタックで照合。V30 の専用処理を保つ | `i286c/i286c.mcr` `i286c/v30patch.c` | `test-core-devices` |
| [0155](0155-v30-visible-flags.patch) | rev108β8 | 0154 に追加。V30 の AH とスタックの値を実機記録と照合。β8 では共通の SAHF と LAHF も確認 | `i286c/i286c.mcr` `i286c/i286c_mn.c` | `test-core-devices` |
| [0156](0156-i286-word-pairs.patch) | rev108β8 | BOUND、LES、LDS の符号判定と境界処理を確認。接頭辞と割り込みの変更にも注意 | `i286c/i286c_ea.c` `i286c/i286c.mcr` | `test-core-devices` |

β6 の変更は β8 のソースと照合しました。今回比較した `np21w-src-rev108-scanlines-v2.zip` の SHA-256 は
β7 が `c47f566fc6f70ccfb5b9317a2a4f363c8b4d9fe44dde23e3303c8ccdc1a3b482`、
β8 が `59fa63ce755474d18d5c6b0f0e49e14ff99c1a6a489eb2b986ca85e82e0f78b1` です。
たとえば β8 の CD 検査は `diskimage/cddfile.c` にもあります。0141 の変更先は
`cbus/atapicmd.c` だけなので、パッチが適用できても両方で検査していないか確認します。

0153 は β8 の 80286 の停止条件を参考に、Kai のディスパッチに合わせた変更です。
[再現手順と移植上の注意](../../Docs/upstream-reports/16-i286-trap-boundaries.md)を用意しています。
0025 は V30 の再設定も含みます。Kai が 80286 側だけを変更したら 0025 を丸ごと削除せず、
V30 の動作を確認して必要な差分を残します。

0154 は [FLAGS の保存値](../../Docs/upstream-reports/17-i286-visible-flags.md)を直す独立したパッチです。
β8 は共通マクロで、Kai 向けの差分では C の呼び出し側で値を整えています。
Kai がマクロだけを変更した場合も、割り込みで積む値まで確認します。

0155 は [V30 の実機記録](../../Docs/upstream-reports/18-v30-visible-flags.md)を基にした修正です。
β8 は V30 の SAHF と LAHF を共通の命令表から呼び出し、Kai は専用の関数を使います。
Kai が 0154 相当を取り込んだときは、残る V30 の処理を新しい実装に合わせて見直します。

### 新しい NP21/W が出たら

配布物の中にあるソース ZIP を版ごとに別の名前で保存し、次のように比較します。
ファイルをディスクに展開したり実行したりせず、版ごとの先頭ディレクトリ名を除いて内容を照合します。

```sh
Scripts/review-np21w --sources rev108b7.zip rev108b8.zip
```

最初の 2 行で入力の SHA-256 を確認します。追加（A）、削除（D）、変更（M）を一覧にした後、
上の表と共通するパスを表示します。たとえば β7 から β8 は 1,851 から 1,852 ファイルになり、
合計 54 ファイルに差がありました。変更一覧には表にない機能も含めています。
同じパスの変更が Kai にも必要かは実装を確認し、パスが異なる移植や新機能は一覧から探します。
この例では表の 15 件中 12 件が候補です。0140 はヘッダーの変更で候補に入ります。SYSENTER の変更が新たに 1 件あるという意味ではありません。

## Kai に入ったと仮定して先に試す

修正を入れる時点で、将来その差分だけが先に Kai に入っても、残りの差分を適用できるか試します。
手元の作業ツリーを変えず、固定した Kai に指定パッチだけを番号順に適用し、そこへ残りを順番に当てます。
通常の順で適用した結果と、対象ファイルがバイト単位で一致するか確認します。

```sh
Scripts/review-np21w --simulate 0117 0142 0144
Scripts/review-np21w --simulate 0025
Scripts/review-np21w --simulate 0025 0153
Scripts/review-np21w --simulate 0154
Scripts/review-np21w --simulate 0025 0153 0154
Scripts/review-np21w --simulate 0154 0155
Scripts/review-np21w --simulate 0025 0153 0154 0155
Scripts/review-np21w --simulate 0151
Scripts/review-np21w --simulate 0156
Scripts/review-np21w --simulate 0025 0151 0153 0154 0155 0156
```

0156 を先に当てると、0047 が 83h と同じ変数宣言を持つ 81h に誤って適用されました。
0047 の照合範囲に関数名 `_calc_ea16_i8` を含め、行番号が動いても適用先を区別します。

0153 では、関数の追加位置が 0012 の適用箇所と重なると、通常の順で成功しても
0025 と 0153 を先に当てる試験で失敗しました。追加位置を変えた後はどちらの順でも同じ結果になります。
0153 単独の指定は前提の 0025 がなく失敗します。先に[適用順](review.md)を確認してください。

この試験は同じ変更がそのまま入ると仮定しています。実際に Kai が別の実装を採用したときは
次の手順で候補のコミットを指定し、ソースと動作の両方を確認します。

## Kai の更新候補を試すとき

[更新スクリプト](../../Scripts/bump-upstream) の試行で、対象のパッチ、変更されたファイル、試験名を確認します。
候補をすでに取得していれば [照合だけ](../../Scripts/review-np21w) も実行できます。以下の `candidate` は
`Vendor/NP2kai` にあるコミットです。比較元は NP2A の HEAD が固定する Kai です。

```sh
candidate=$(git -C Vendor/NP2kai rev-parse origin/wx_alpha)
Scripts/review-np21w "$candidate"
Scripts/bump-upstream --ref "$candidate" --no-fetch
```

- 一覧は手動で確認する候補です。関連ファイルの別の変更でも表示されます。別名の新規ファイルや
  ビルド条件だけで実現した変更を網羅できないため、履歴と設定の差分も読みます。
- `upstream has it` は逆向きに当たる場合です。同じ動作を別のコードで実装した場合は
  `conflict` にも `applies` にもなります。どの場合も自動ではパッチを外しません。

たとえば Kai が IDE 初期化と SCSI 起動だけを取り込んだときは、次のように仮に外せます。

```sh
Scripts/review-np21w "$candidate" --without 0117 0142
```

一時フォルダで、旧 Kai に全パッチを適用した結果と、新 Kai に指定分を除いて適用した結果を照合します。
全パッチの対象と表の追加ファイルを改行ごと比べます。別の有用な変更でも差が出ます。
不一致の場合は該当ファイルを確認し、適用に失敗したら依存する差分を分け直します。
一致しても別ファイルや実行時の同等性は保証しません。サブモジュールや作業ツリーは書き換えません。

最後に別の統合作業ツリーで重複だけを外し、残す機能の差分を作り直します。
[廃止手順](README.md#上流更新と廃止) に従い、番号を再利用せず、取り込み先のコミットと試験結果を記録します。
表・適用順・関連するテストを見直し、両 CPU コアと RS 有効・無効で確認します。修正を再発させないために試験は残します。
[照合スクリプトの試験](../../Scripts/test-np21w-review) は合成した Kai の履歴で、全体と一部の取り込み、関連ファイルだけの変更、改名、未コミットの編集を確認します。
0025 の `test-core-patch` は [SDL3 の再現手順](../../Docs/upstream-reports/9-i286-single-step.md#verification)の引数を付けます。0095 は RS 側でも [反復命令の試験](https://github.com/shunnag/NP2A/blob/7f7b47bb4c23436328c467aa2328ccd95ebaee4b/Tests/RS/trace-step.S) を確認します。

```sh
Scripts/patch-upstream --check
Scripts/test-patch-order
Scripts/test-np21w-review
Scripts/test-core-devices
Scripts/test-core-clocks
```
