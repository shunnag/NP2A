# 9001 Voodoo2 の垂直同期（バグ修正）

- **効果**　表示を切り替えるまでの待ち時間を、指定した垂直同期の回数に合わせます。
- **変更点**　[0227](0227-gdc-vsync-irq-edge.md) で IRQ2 の位置を変えても、[0126](0126-rs-voodoo2.md) の機器は同期開始時にだけ進めます。
- **確認**　`Scripts/test-rs-voodoo2` で、1 枚と 2 枚の両方で、同期中に保存・復元しても次の画面が早く出ないことを調べます。

[差分](9001-rs-voodoo2-retrace.patch) · [適用順と試験](review.md#rs専用のwindows機器表示) · [一覧](README.md#パッチ一覧)
