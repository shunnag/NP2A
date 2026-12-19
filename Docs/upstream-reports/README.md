# NP2kai向け報告の草稿 · Draft upstream reports

[ドキュメント一覧 / Documentation](../README.md) · [パッチ一覧 / Local patches](../../Patches/NP2kai/README.md)

上流への報告用にまとめた英語の技術メモです。番号は草稿の整理用です。パッチの適用状況は各パッチの`Upstream-Status`を参照してください。

These are working notes for upstream. Draft numbers are independent of patch numbers. Check each patch’s `Upstream-Status` for its reporting status.

| Draft | Topic | Related NP2A patch |
| --- | --- | --- |
| [1](1-opna-reset-fmgen-leak.md) | fmgen chip lifetime across OPNA resets | [0001](../../Patches/NP2kai/0001-opna-reset-fmgen-leak.patch) |
| [2](2-opl3-bind-two-generators.md) | Two generators playing the same OPL3 notes | [0002](../../Patches/NP2kai/0002-opl3-bind-one-generator-with-mame.patch) |
| [3](3-guest-reachable-exit.md) | Core exit handling | Handled in the port |
| [4](4-oplgen-read-past-oplcfg.md) | OPL envelope decay | [0005](../../Patches/NP2kai/0005-oplgen-decay-end.patch) |
| [5](5-stream-table-full.md) | Sound stream capacity | [0003](../../Patches/NP2kai/0003-sound-room-for-32-streams.patch) |
| [6](6-ymfm-opl3-key-request.md) | Held notes when loading into a new machine | [0010](../../Patches/NP2kai/0010-ymfm-opl3-key-request.patch) |
