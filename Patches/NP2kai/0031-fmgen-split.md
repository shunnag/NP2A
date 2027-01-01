# 0031 fmgen での FM と SSG の左右分離（バグ修正）

- **効果**　Little Orchestra L と Multimedia Orchestra で、中央から聞こえていた SSG が所定の片側に戻ります。
- **変更点**　対象の 2 枚では SSG の出力を分け、FM と反対側へ送ります。
- **確認**　各ボードで FM と SSG を片方ずつ鳴らし、反対側に音が混じらないか調べます。

[差分](0031-fmgen-split.patch) · [適用順と試験](review.md#音源とpcm) · [一覧](README.md#パッチ一覧)
