# NP2A

<img src="Docs/images/np2a.png" align="right" width="96" height="96" alt="">

[English](Docs/English.md) · [使い方](Docs/ja/guide.md) · [開発](Docs/ja/build.md) · [資料一覧](Docs/README.md)

NP2Aは、[NP2kai](https://github.com/AZO234/NP2kai)をベースにした **Mac用のPC-9801／PC-9821エミュレータ** です。機種ごとにディスク構成を記憶し、作業中の状態を保存して後から再開できます。

## Macでビルドする

Appleシリコン搭載のMac（macOS 27.3以降）と、macOS 27.3 SDK・Swift 6.4を含むXcodeが必要です。ターミナルで次のコマンドを実行します。

```sh
git clone https://github.com/shunnag/NP2A.git
cd NP2A
git submodule update --init
Scripts/build-mac
open out/NP2A.app
```

## ディスクから起動する

内蔵BIOSとMacのフォントで動作します。**ROM、OS、ディスクイメージは付属しません。** お手持ちの起動用ディスクイメージをコピーして使ってください。

1. 初期設定はPC-9821です。PC-9801を使う場合は「マシン」→「動作モード」で切り替えます。
2. 起動用フロッピーのイメージをツールバーの **FDD1** にドロップします。ハードディスクなら **⌘O** で開きます。
3. 「マシン」→「リセット…」（**⌥⌘R**）でディスクから起動します。

マウスをMacに戻すには **⇧⌘M** を押します。基本操作は「ヘルプ」→「NP2Aヘルプ」（⇧⌘/）でも確認できます。

[ディスクとROM](Docs/ja/disks.md) · [モードと設定](Docs/ja/settings.md) · [FM音源](Docs/ja/sound.md) · [MIDIとSoundFont](Docs/ja/midi.md)

## 謝辞とライセンス

NP2Aの[バージョン番号](Docs/ja/build.md#バージョンの読み方)には、Neko Project IIの版、[NP21/W](https://github.com/SimK98/np21w)のリビジョン、取り込んだNP2kaiのコミット日を記しています。

NP2A独自のコードは[MITライセンス](LICENSE)です。組み込んでいるコードや音源については[サードパーティのライセンス表記](THIRD-PARTY-NOTICES.md)をご覧ください。
