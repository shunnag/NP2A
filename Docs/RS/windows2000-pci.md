# Windows 2000をPCIありの構成で試す

**普段使うHDDはセットアップ時のPCI設定のまま起動してください。** PCIなしで入れたPC-9800版Windows 2000をそのままPCIありで起動すると、ロゴの途中で `STOP 0x0000007B` になることがあります。[NP21/Wの更新履歴](https://simk98.github.io/np21w/version.html)でも、PCIの有無を変えたときは再セットアップが必要とされています。

RSでは、Windowsが持っている起動用のドライバを**別のHDDコピー**に準備してから、PCIを有効にして起動する方法を確認しました。通常の設定画面や「デフォルトに戻す」はこの作業を行いません。

## 試した構成

- PC-9800版 Windows 2000 Professional 日本語版 SP4 ＋ KB891861 v2、MPSマルチプロセッサHAL
- [RSの2 CPU設定](windows2000-desktop.md)、64 MB、Xe10 800×600・16ビット、86音源、プライマリIDEの1台目にHDI
- PCIなしで起動し、管理者として自動ログオンするとデスクトップが出る状態。再起動待ちの作業や起動時のダイアログがないこと
- ゲストに `%SystemRoot%\ServicePackFiles\nec98\pci.sys` と `%SystemRoot%\inf\machine.inf` があること

HALの変更、NHD、他のService Pack、既にPCIを使っている環境、実機への適用は対象外です。セットアップの途中やWindowsの休止状態・エミュレータの保存状態からは実行しないでください。

## 手順

1. Windowsをシャットダウンしてエミュレータを終了します。普段使うHDDとバックアップを分けておきます。
2. Xcodeを使えるMacで[ビルドの準備](../../README.md)を済ませ、[LLVM-MinGWのmacOS用配布物](https://github.com/mstorsjo/llvm-mingw/releases/tag/20261215)を展開します。リポジトリのルートから実行します。

```sh
src="$HOME/Windows 2000.hdi"
llvm="/path/to/llvm-mingw"
Scripts/prepare-rs-win2000-pci --hdi "$src" --llvm-mingw "$llvm"
```

3. この実行ではすべてのコピーを終了時に破棄します。成功するとWindowsから `Windows logical CPUs: 2`、`started=1 isapnp=1` が返り、元のHDIのSHA-256が一致します。コピーを残す場合だけ、次のように新しいファイル名を指定します。登録情報や個人のファイルを含むため、同期や公開の対象にならないローカルフォルダを選びます。

```sh
dst="$HOME/Windows 2000 PCI.hdi"
Scripts/prepare-rs-win2000-pci --hdi "$src" --llvm-mingw "$llvm" --output "$dst"
```

4. 成功したコピーを `--pci` 付きで起動します。Windowsが新しいハードウェアを検出することがあります。元のHDIを使う場合は `--pci` を外します。コピーが不要になったら、シャットダウン後にそのコピーだけを削除できます。

```sh
app="$PWD/out/NP2A-RS.app"
open -n -a "$app" "$dst" --args --windows-2000 "$dst" --pci --fast-start
```

[移行ツール](../../Scripts/prepare-rs-win2000-pci)は元のHDIをゲストに接続しません。1台目のコピーにWindowsから設定を適用し、正常な再起動でファームウェアに戻ったところで停止します。その状態をさらに複製し、2台目でPCI起動、2 CPU、NECブリッジの動作を確認します。`--output` で書き出すのは**1台目の正常終了後のコピー**です。検証に失敗したときや変換中に元のHDIが変わったときは出力せず、同名の既存ファイルも置き換えません。[5つのファイル操作試験](../../Tests/RS/PCI/test-copy.py)はWindowsなしで行えます。

## 切り分けとNP21/Wへの提案

[停止コードの意味](https://learn.microsoft.com/en-us/windows-hardware/drivers/debugger/bug-check-0x7b--inaccessible-boot-device)は起動デバイスにアクセスできないことです。今回のゲストではPCIサービスの開始種別は4（無効）で、ドライバはSP4のキャッシュにありました。`atapi` と `isapnp` は起動時に読み込まれ、`*PNP0600` と `atapi` の対応は登録済みでした。違いを確認するため、同じHDIから試行ごとに新しく複製しました。

| PCIありでの起動前に複製へ適用した内容 | 起動結果 |
|---|---|
| 変更なし。追加カード0枚または2枚 | 0x7B、2番目の引数は0xC0000034 |
| ゲスト自身のPCIドライバを配置し、サービスをブート開始に設定 | 0x7B |
| 上記にPCIルートの登録だけを追加、カード0枚 | 0x7B |
| 上記のサービスにNECブリッジの登録だけを追加、カード0枚 | 0x7B |
| サービスと両方を登録、カード0枚 | 起動、PCI機器3台 |
| サービスと両方を登録、テスト用PCIカード1枚または2枚 | 起動、PCI機器4台または5台 |

[ゲスト側の準備処理](../../Tests/RS/PCI/prepare.c)は `machine.inf` の `PCI_DRV_ROOT.Services` を[SetupAPI](https://learn.microsoft.com/en-us/windows/win32/api/setupapi/nf-setupapi-setupinstallservicesfrominfsectionw)に渡します。ブート時の機器対応はPC-9800用 `txtsetup.sif` の `[HardwareIdsDatabase]` で確認しました。`*PNP0A03` に `pci`、`PCI\VEN_1033&DEV_0001` に `isapnp` を割り当てます。`CriticalDeviceDatabase` へは新規の項目だけを書き、既存のサービスとクラスが異なれば中止します。[起動後の確認](../../Tests/RS/PCI/guest.c)はSetupAPIで現在存在する機器を列挙し、1033:0001のサービス名と開始状態も照合します。

この結果は、NP21/WのPC-9800版セットアップ手順に追加できる再試験案です。NP21/W本体での同じ移行操作は未検証です。PCI BIOSの複数カード検索、構成ヘッダー、ファンクションの重複応答の[修正提案](../../Patches/NP21W/README.md)はそれぞれ独立して試せます。今回の0x7Bはカードを付けなくても再現します。
