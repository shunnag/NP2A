# 0103 1 CPU 構成での APIC（機能追加）

- **効果**　APIC を使う Windows 2000 の構成を保ったまま CPU を 1 個に減らせます。
- **変更点**　APIC の有無を CPU 数から切り離し、リセット時に選んだボードに従って割り込みを処理します。
- **確認**　1 CPU と 2 CPU で Windows を起動し、APIC を使わない構成とも割り込みを比べます。

[差分](0103-rs-single-apic.patch) · [適用順と試験](review.md#rs専用の命令変換ページ複数cpu) · [一覧](README.md#パッチ一覧)
