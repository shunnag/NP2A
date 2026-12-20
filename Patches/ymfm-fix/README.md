# ymfm-fix

[更新手順と設計](../../Docs/ja/ymfm-fix.md) · [実験記録と見送った案](../../Docs/ja/ymfm-experiments.md) · [Update guide and design](../../Docs/en/ymfm-fix.md) · [Experiments and rejected approaches](../../Docs/en/ymfm-experiments.md)

[0027](../NP2kai/0027-ymfm-fix.patch) が対象リビジョンを指定します。ここでは2つのヘッダーに必要な宣言だけを追加します。合成処理とレート変換は [NP2Aのアダプター](../../Sources/NP2Core/ymfm/) にあります。

[0027](../NP2kai/0027-ymfm-fix.patch) names the reviewed revision. These two patches add declarations. The [NP2A adapter](../../Sources/NP2Core/ymfm/) implements synthesis and rate conversion.

| 差分 / Patch | 上流 / Upstream | 生成先 / Generated | 用途 / Purpose |
| --- | --- | --- | --- |
| [0001](0001-ssg-silent-clock.patch) | `ymfm_ssg.h` | [np2_ssg.h](../../Sources/NP2Core/ymfm/np2_ssg.h) | SSGのカウンターと変化点 / SSG counters and edge iterators |
| [0002](0002-fm-constant-level.patch) | `ymfm_fm.h` | [np2_operators.h](../../Sources/NP2Core/ymfm/np2_operators.h) | 位相・フィードバックへのアクセス / Phase and feedback access |

NP2Aのルートから実行します。候補の検証は一時ディレクトリ内で完結します。採用時は差分を保守し、`Scripts/patch-upstream` で生成し直します。`Vendor/ymfm-fix` にはパッチを当てません。単体のNP2kai用パッチには生成済みのヘッダーが入ります。

Run from the NP2A root. The candidate test uses a temporary directory. Maintain the patches here and regenerate with `Scripts/patch-upstream` when adopting the change. Keep `Vendor/ymfm-fix` unpatched. The standalone NP2kai patch already includes the generated headers.

```sh
Scripts/patch-upstream --check
Scripts/test-ymfm
git -C Vendor/ymfm-fix fetch origin main
Scripts/test-ymfm --candidate FETCH_HEAD
Scripts/test-ymfm --candidate FETCH_HEAD --guards
```
