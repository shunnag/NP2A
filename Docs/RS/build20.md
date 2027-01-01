# NP2A ビルド20を基点にしたRSの検証

[使い方](../../README.md) · [試験](tests.md) · [部分移植](port.md) · [ビルド19](build19.md)

[統合コミット 44d4ad7d](https://github.com/shunnag/NP2A/commit/44d4ad7d2a3ed4c8fa284f94ae0d0d63173b9410) の第1親は [NP2A 0.86.104.260905.20](https://github.com/shunnag/NP2A/releases/tag/v0.86.104.260905.20)（`b2617fbf`）、第2親は[移行前のRS](https://github.com/shunnag/NP2A/commit/e4eb135b1c68c3b6af241321a62e196840ea2f43)（`e4eb135b`）です。NP2kai `5939e0c`、NeiroKit 0.51.0、ymfm-fix `d897e59` は公開版と同じです。

## 実機ROMを選ぶ前に

「設定」→「一般」で機種ごとに選び、ゲストを終了してマシンをリセットします。[ファイル名・必要なサイズ・使い分け](../ja/disks.md#romと保存ファイル)は標準版と共通です。[NP21/WのFAQ](https://simk98.github.io/np21w/faq.html)を参考に、新規設定ではシステムとIDEの実機BIOSをオフにしています。実機のIDE BIOSを使う場合はシステムBIOSも有効にします。N88-BASICなどで実機BIOSが必要な場合は1 CPUで使ってください。RSの複数CPU構成では内蔵BIOSが必要です。

- フォント、サウンド、SCSI、GP-IB、PCIの実機ROMは、対応する機器とファイルがあれば使う設定です。ITFは内蔵のみです。`font.rom` がなく `fontface` も空欄なら、PC-98画面には内蔵のNP2A Dot 16を使います。[Windowsで描く文字](windows2000-text.md)にはゲストのフォントを使います。
- [パッチ0149](../upstream-reports/13-short-rom-reads.md)は固定長のROMを途中までしか読み取れなかったときに、その断片を書き込むのを防ぎます。可変長のSCSI ROMは対象外です。
- [パッチ0150](../upstream-reports/14-pci-rom-window.md)は、ゲストがポート063Chの下位2ビットに01を書いた間、PCI ROMの先頭16 KiBをD8000h〜DBFFFhから読めるようにします。機種固有のシャドウRAMやCバスPnPの切替には対応していません。
- **インストール済みのWindowsではPCIバスの設定を維持してください。** 「一般」のPCI BIOSスイッチは「マシン」のPCIバスと独立しています。バスを後から切り替えると起動ディスクを見失い、`STOP 0x0000007B` で停止することがあります。

## 公開版とRSの比較

Apple M4 Maxで確認しました。[NP2kaiの差分](../../Patches/NP2kai/README.md)は共通108本、RS固有40本です。

| 試験 | 確認した範囲 |
| --- | --- |
| [パッチの適用順](../../Scripts/test-patch-order) | 148通りで適用・復元後のバイト列が一致。84本は単独で適用可能 |
| [フォント読み込み](../../Scripts/test-font-transfer) | スイッチとフォントの128通りで各540,672バイトが一致。外字を保持 |
| [通常版との比較](../../Scripts/test-rs-release) | FreeDOS(98)・ELKSの起動と保存状態の双方向復元を含む342件が一致。PC-9821・80286・V30は19・11・9群で各12,800件、両構成計998,400件のランダム入力も検査 |
| [実機記録](../../Scripts/test-core-vectors) | 80286・80386・V30・V20の計697,240件で両版の結果が一致。実機記録との差は順に17・522・0・2件で[従来の表](../core-vectors.tsv)と一致 |
| Swiftとアプリ | RSの有効・無効でそれぞれ35スイート342件が合格。署名した通常構成のRSでPC-9821とPC-9801を起動 |
| [部分移植](../../Scripts/test-rs-export) | 8機能の単体と247通りの組み合わせを再構成し、17,133件のファイル差分を照合 |
| 部分移植後のビルド | コア単体331件、設定画面込み333件がRS有効・無効の両方で合格。4構成ともライセンスとコアの分離を確認。モジュールをまとめた構成では12本の試験スクリプトが完了 |

## RS専用ドライバを入れていないWindows 2000

停止済みのディスクを起動ごとに複製し、19,100フレームのうち先頭14,800フレームを早送りしました。通常速度区間の実測値です。

| 画面 | 1 CPU | 2 CPU |
| --- | ---: | ---: |
| 標準 640×480 | 60.238 fps | 60.246 fps |
| Xe10 800×600 | 60.246 fps | 60.249 fps |

4回ともVMエラー、消音時の音声バッファ不足、補完・破棄は0件です。各構成で起動後・スタートメニューを開いた状態・閉じた後の3枚をビルド19と比較しました。12枚で異なったのは時計と通知領域のアイコンの並び順だけです。元ディスク2本のSHA-256は検査の前後で一致しました。

## RS-GPU 0.8.128 と Direct3D 9

[投影座標の試験](windows2000-dx9.md)（`--rsdx9-project`）はゲストのドライバを固定し、同じディスクから複製しました。CPUとMetalでそれぞれ5回のリセット、633フレームを実行し、ゲスト内の10,518,528サンプルと表示の786,432画素が期待値に一致しました。最終PNGのSHA-256も一致しました。両方とも描画拒否、再実行、音声フレームの破棄は0件です。

他のビルドや検証と並行して行った消音試験では、音声バッファの不足がMetalで4回（1,056フレーム補完）、CPUで21回（8,127フレーム補完）ありました。このテストでは音を聴いたときの連続性や単独実行時の性能を評価していません。

## 再現手順

統合時の結果を確認するには `44d4ad7d` と、そのコミットで指定したサブモジュールを使います。

```sh
git merge-base --is-ancestor v0.86.104.260905.20 HEAD
git diff --exit-code v0.86.104.260905.20 HEAD -- .gitmodules Vendor
Scripts/app-version --check
Scripts/patch-upstream --check
Scripts/test-patch-order
Scripts/test-font-transfer
Scripts/port-contract -j 2 --check ia32 i286
Scripts/test-rs-release --all-cores --stress 12800
Scripts/test-rs-export --combinations
Scripts/test-rs-export --build all
```

外部ディスクを含む起動検査と比較条件は[公開版と直接比較する](tests.md#公開版と直接比較する)に記載しています。
