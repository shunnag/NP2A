# 0029 Little Orchestra L の音源初期化（バグ修正）

- **効果**　Little Orchestra L で YM2203 の FM と SSG が鳴り、それぞれ所定の側から聞こえます。
- **変更点**　26K と同じ手順で音源を初期化し、ボード固有の左右の振り分けを保ちます。
- **確認**　リセット前後に FM と SSG を別々に鳴らし、出力される側を確かめます。

[差分](0029-little-orchestra.patch) · [適用順と試験](review.md#音源とpcm) · [一覧](README.md#パッチ一覧)
