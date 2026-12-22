# Neko Project 21/W への提案用パッチ

[配布ページ](https://simk98.github.io/np21w/download.html#np21w-main)の ver0.86 rev108β7 本体に含まれる `np21w-src-rev108-scanlines-v2.zip` 用です。NP2Aのビルドでは使用しません。上流への送付は行っていません。

## 保存中のホストアドレスをなくす

Windows 2000の同じ処理を複数回再生したところ、CirrusとPCIの保存内容にプロセスごとの差がありました。[差分](rev108b7-device-state.patch)は次の2点を変更します。

- Cirrusの初回BitBLT前は転送位置のポインタがNULLになり得ます。そこで配列先頭との差を求めるとCの動作が未定義です。未開始時は2個のゼロを書き、復元時も開始位置が終了位置より後ろの場合や、終了位置がバッファ末尾を超える場合は先頭に戻します。転送中の有効なオフセットと末尾の直後は保存できます。
- PCIの構造体をそのまま保存するとレジスタ書き込み関数のアドレスが残ります。保存時は複製上で各スロットの `regwfn` を消します。復元時も旧ファイルの値を消し、従来の `pcidev_bind` と `pc98_cirrus_vga_load` で実行中の関数を設定します。

レコード長、バージョン、PCI設定空間、関数の再登録順を維持します。ポインタ幅が異なるビルド間の互換性や、転送の途中で保存した場合のROPの再現は別件です。

## 再現方法

配布物の中にあるソースZIPのSHA-256は `c47f566fc6f70ccfb5b9317a2a4f363c8b4d9fe44dde23e3303c8ccdc1a3b482` です。リポジトリのルートで以下を実行します。

```sh
python3 Patches/NP21W/test-state.py /path/to/np21w-src-rev108-scanlines-v2.zip
```

Python 3、Git、Clangが必要です。テストは対象5ファイルの内容を照合し、一時ディレクトリで差分を適用します。変更したCの処理、元のPCI型、転送位置を進めるマクロを取り出し、メモリ上の入出力でASanとUBSanを有効にして実行します。Windowsやゲストディスクは不要です。対象版と異なるファイルは自動で更新せず、再登録経路と構造体を再確認してください。

M4 Max上で全32スロット、旧形式、メモリ確保失敗、PCI以外のレコード、転送前と8,193通りの位置、範囲外3例を確認しました。対応するNP2kai版では [0108](../NP2kai/0108-device-state.patch) と [実際のコアを使う試験](../../Scripts/test-core-devices)に加えて、Windows 2000を起動して復元を確認しています。

**上流での確認項目**　NP21/WのWindows版全体は未ビルドです。採用前にWindowsの32ビット版・64ビット版で、PCIの有無と内蔵Cirrusの有無を変えて保存し、別プロセスで復元してからPCI設定の読み書きと画面転送を確認してください。

## NT共有ドライブの一覧とバッファの境界

[Hostdrv for Windows NT 1.5](https://simk98.github.io/np21w/help/hostdrv.html) でWindows 2000から共有ドライブを開くと、Mac版ではドライブが見えても一覧が空になりました。長さの判定がホストの `MAX_PATH` に依存し、Windows向けの616バイトがMac上で8,288バイトになっていました。さらに、元の複数件処理は長さが1件分と一致すると0件、2件分なら1件しか返せません。この境界条件はWindowsで `MAX_PATH=260` でも発生します。

[差分](rev108b7-hostdrvnt.patch)はWin32版の従来の固定長を保ちます。ファイル名の開始位置94バイトと260個のUTF-16コード単位を合わせ、[Microsoftの配置規則](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/ntifs/ns-ntifs-_file_both_dir_information)に従い8の倍数に切り上げます。616はこのドライバとの取り決めで、NT一般の固定長ではありません。

- 1件指定のときは長さを確かめてから検索を進めます。容量不足で再試行したとき先頭の1件を失いません。
- 複数件のときは残り領域と1件の長さが同じなら格納します。各件のサイズと名前の末尾をクリアし、最後のレコードの先頭4バイトだけをゼロにします。

```sh
python3 Patches/NP21W/test-hostdrive.py /path/to/np21w-src-rev108-scanlines-v2.zip
```

テストは公式ソースのハッシュを確認し、差分の適用後に実際の型、長さの計算、初期化、単独・複数の格納ループをコンパイルします。検索カーソルとゲストメモリはテスト用です。両方のパス長について615、616、1,231〜1,848バイトの境界と再試行を確認しました。WindowsホストではNTFSの短縮名、長い名前、空ディレクトリ、エクスプローラの再読み込みも確認してください。

RSのフォルダ選択、読み取り専用の実装、ポートの接続は [0116](../NP2kai/0116-rs-hostdrive.patch) と [ntshare.c](../../Sources/NP2Core/rs/ntshare.c) に分離しています。
