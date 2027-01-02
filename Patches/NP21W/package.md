# Neko Project 21/W rev108β8 向けの修正案と試験

[症状・変更内容・再現手順の一覧](Patches/NP21W/README.md)から試したい項目を選べます。β8向けの27件のほか、β7専用の差分を1件収録しました。β8では線と色の処理が本体に加わったため、β7専用の差分は適用しません。両版の重複する変更を手作業で重ねる必要はありません。

## 手元で再現する

[配布元](https://simk98.github.io/np21w/download.html#np21w-main)の本体に含まれる `np21w-src-rev108-scanlines-v2.zip` を用意します。試験プログラムはZIPのハッシュでβ7とβ8を識別し、一時フォルダで処理します。Python 3.9以降、Git、ClangとClang++を使います。展開先で、例えば次のように実行してください。

```sh
shasum -a 256 -c SHA256SUMS
src="/path/to/np21w-src-rev108-scanlines-v2.zip"
python3 Patches/NP21W/test-rom.py "$src"
python3 Patches/NP21W/test-gpib.py "$src"
python3 Patches/NP21W/test-pit-tsc.py "$src"
python3 Patches/NP21W/test-i286-lock.py "$src"
python3 Patches/NP21W/test-v30-flags.py "$src"  # β8
python3 Patches/NP21W/test-i286-pairs.py "$src"
python3 Patches/NP21W/test-effects.py "$src" --sanitize
python3 Patches/NP21W/test-ellipse.py "$src" --sanitize
```

- ROMの試験は模擬データを使います。短い読み込み、メモリの確保失敗、正常な読み込みを比較できます。
- 楕円の差分は精度を優先して Windows 2000 の描画を使います。従来の高速な近似計算を使う場合は、この差分だけを外すか `NPDISP_W2K_ENABLE_HOST_ELLIPSE=1` を定義します。画面の比較には `test-ellipse-dib.c` を使えます。コンパイル時に `-DELLIPSE_TRANSFORMS` を追加すると向きや反転を、`-DELLIPSE_MIXES` を追加すると16種類の合成と重ね描きを比較します。指定はどちらか一方です。
- β8の太い矩形と命令再開の試験は、それぞれ `test-geometric.py` と `test-resume.py` です。
- NP21本体の差分をまとめてコンパイルする場合は、LLVM-MinGWを用意して `test-win-objects.py "$src" --bin /path/to/llvm-mingw/bin` をPython 3で実行します。マウス関係の4件には別の試験があります。
- NP2 x64の80286向け変更は `test-i286-lock.py` で確認します。`--bin /path/to/llvm-mingw/bin` を追加すると、実際の2つのソースファイルを修正前後でコンパイルします。`test-i286-pairs.py` とβ8の `test-v30-flags.py` でも同じ指定を使えます。

## 対象範囲

本体のソースZIP、ROM、Windowsのディスクやドライバは含めていません。個別の処理の比較とWin32・x64向けコンパイルを確認しています。MSVCでの全体リンクと実機での起動確認は残っています。上流への提出・採用状況を示すものではありません。

一覧の `--np2kai` と `--hdi` を使う追加試験や、NP2Aの実装への相対リンクは [NP2A-RSのソース一式](https://github.com/shunnag/NP2A/tree/NP2A-RS)とあわせてご利用ください。単独で試すときはこれらのオプションを外してください。

元の実装の著作権表示と使用条件は、同梱の `LICENSES/` と配布元の各ソースにあります。NP2Aで作成した試験コードの使用条件は [LICENSE](LICENSE) に記載しています。
