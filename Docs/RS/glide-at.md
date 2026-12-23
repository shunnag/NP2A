# DOS用GlideソフトをPC-9821で試す

[仮想Voodoo2](voodoo2.md)のPCIアクセス、テクスチャと描画を実際のDOSソフトで点検する開発用の試験です。対象は **Fatal Racing の Orchid Righteous 3D 同梱版** です。Windows 2000のドライバは使いません。

この版はPC/AT互換機向けです。PC-98と衝突するI/Oポートがあるため、[試験スクリプト](../../Scripts/test-rs-at-glide)が一時ビルドの中だけでごく一部のPC/AT機能を提供します。通常のアプリでPCIを有効にするだけでは起動できません。

## 再現手順

Xcode、Python 3、`7zz` を用意します。使用権を持つ原盤のイメージと起動設定、次の3ファイルをローカルに用意してください。スクリプトにダウンロード機能はありません。

- [FreeDOS(98)](https://bauxite.sakura.ne.jp/software/dos/freedos.htm) の2022年1月23日版 `fd98_2hd.img`
- [PATACD.SYS](https://github.com/lpproj/mydosuty/blob/master/patacd/READMEja.txt) の `patacdbin.zip`
- [FreeDOSパッケージのSHSUCDX 3.09](https://www.ibiblio.org/pub/micro/pc-stuff/freedos/files/dos/shsucdx/) の `shsucdx.zip`

```sh
Scripts/test-rs-at-glide --iso "$media/Fatal3D.zip" \
  --freedos "$media/fd98_2hd.img" --patacd "$media/patacdbin.zip" \
  --shsucdx "$media/shsucdx.zip" --settings "$media/fatfx.bat" \
  --cards 1 --screenshots "$HOME/rs-glide-one"
```

`--screenshots` は任意です。指定する場合は未作成の場所を使います。結果はローカルにのみ保管してください。比較には `--cards 2` と別の出力先を指定します。2枚の構成を認識してもソフトが両方を描画に使うとは限りません。

- `--iso` はZIP内の `R3Dv1_00_24.img` からMode 1のデータ領域を取り出します。取り出し済みのISOも使えます。[メディア作成処理](../../Tests/RS/Voodoo2/AT/media.py)でISOとDOS環境のSHA-256を検査します。
- `--settings` はOrchid向けVoodoo2設定の環境変数と `FATAL.EXE /fx480` だけを受け付けます。ゲームの実行ファイルを変更しません。走行中も原盤をRドライブに接続します。
- HDDと2枚の起動FDを一時作成します。初回はCD上の英語版のインストールリストからコピー対象を読み、ゲストのDOSでコピーします。2回目の起動でゲームを実行します。手元の導入済み環境を使う場合は4つの導入オプションを `--boot boot.hdm --hdi data.hdi` に置き換えます。FDは読み取り専用、HDIは複製で開きます。
- 入力はEnter、Tでの加速、Z、Xの順です。導入、スタート、走行、左右入力後の5枚を記録し、キーの押下と解放が届き、三角形の数が増え続けることを検査します。仮想機のフレーム数とゲームが描画する枚数は異なります。

## 試験結果

RS 1 CPU、2.4576 MHz × 32、メモリ64 MB、内蔵BIOS、FreeDOS(98)で新しいHDIを作るところからの実測です。各欄は仮想機の7,571フレーム目までの累計です。レース状況で値は変わります。

| カード構成 | 1枚目の三角形 | 2枚目の三角形 | 1枚目の描画画素 | 2枚目の描画画素 |
|---|---:|---:|---:|---:|
| 1枚 | 765,758 | — | 1,458,613,340 | — |
| 2枚 | 764,935 | 257 | 1,452,039,667 | 171,910 |

両方で信号、車、コース、加速後の視点移動を確認しました。2枚目の数値はスタート前から終了まで増えていません。この版、この設定では走行中のSLIは確認できませんでした。音声、画面の重ね合わせ、メニュー全体、完走は未検証です。

## 互換性の境界

[割り込みとポート](../../Tests/RS/Voodoo2/AT/io.inc)および[VBEの常駐部](../../Tests/RS/Voodoo2/AT/vbe.S)はこの試験に必要な範囲に限っています。VGAのバンク、DAC、キーボード、タイマ、割り込み終了を変換します。タイマの再設定では、ATの除数33,143がPC-98の2.4576 MHzでは68,265になり、16ビットに切り詰めると時間が狂います。試験専用コアで次回のイベントまでのクロック数を保持します。[DOS/4GWの設定](https://github.com/open-watcom/open-watcom-v2/blob/master/bld/redist/dos4gw/dos4gw.doc)は `DOS16M=1` を使いました。

新しいHDIのシリンダ0にはPC-98の区画表を用意します。512バイトの物理セクタでも、[FreeDOS(98)の区画検出処理](https://github.com/lpproj/fdkernel/blob/bdabb34af1394a026ea02b5ac910a3faa8240aa8/nec98/kernel/initdisk.c#L1597-L1612)が調べるのは先頭セクタの254バイト目です。510バイト目だけに署名を置くとCドライブを見失いました。既存のHDIにはこの処理を行いません。

PC/ATのポート変換とDOS上の常駐部は通常のPC-98には適用しません。NP21/Wなどで共有できる範囲は、カード側のレジスタ試験や、実ソフトを配布せずに検証を再現する手順です。
