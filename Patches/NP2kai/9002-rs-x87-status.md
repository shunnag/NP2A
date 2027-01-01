# 9002 x87 の書き戻しと比較（バグ修正）

- **効果**　RS でも、値を保存した直後の精度損失や丸めによる桁上がりを読み取れます。
- **変更点**　通常 RAM への保存には [0188](0188-ia32-x87-store-rounding.md) の変換を、特殊な値の比較には [0183](0183-ia32-x87-compare-flags.md) の判定を使います。
- **確認**　`Scripts/test-core-x87-ops --rs` で丸め・例外・比較を、`Scripts/test-rs-release` で毎フレームの状態を照合します。

[差分](9002-rs-x87-status.patch) · [適用順と試験](review.md#rs専用の命令変換ページ複数cpu) · [一覧](README.md#パッチ一覧)
