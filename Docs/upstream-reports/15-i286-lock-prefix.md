# 80286 segment overrides and REP are lost before LOCK

[NP2kai change 0151](../../Patches/NP2kai/0151-i286-lock-prefix.patch) applies directly to `5939e0c6d5985c4c08fc70f289a83290e5d3e6f7`. This proposal concerns the portable 80286 C interpreter in `i286c/`. We have left the IA-32 interpreter and the NEC instruction boundaries alone.

## Reproducing the split

Single-step an 80286 in real mode with TF and DF clear. Put distinct, non-overlapping segments in DS, ES and SS. Leave the destination ranges clear. These are small synthetic examples from [the device test](../../Tests/CoreBench/Devices/lock.inc).

| Bytes | Initial state | Before | After one instruction with 0151 |
| --- | --- | --- | --- |
| `26 F0 89 46 00` | AX=57B3h, BP=8 | Returns after F0. Continuing writes the word to SS:8 | IP advances by 5 and ES:8 contains 57B3h. SS:8 stays clear |
| `F2 F0 AA` | AL=B3h, DI=8, CX=3, ample clock budget | Stops after F0. Continuing stores just one byte | Stores B3h at ES:8 through ES:10, CX=0 and DI=11 |

The first example also tests the next unprefixed `89 07` with BX=8. It must write to DS:8. With the second example and a nine-clock budget, the test expects one store, CX=2 and IP at the **first** prefix. Restoring the budget must finish the two remaining stores.

## Why it happens

The old F0 handler charged two clocks and returned to the outer dispatch loop. An enclosing segment handler restored the normal bases on that return. An enclosing repeat handler lost the table it had selected. The remaining opcode could then execute with default addressing and without repetition.

The patch charges the same two clocks, counts F0 towards the existing prefix limit and fetches the next byte through the current normal, REPE or REPNE table. The outer handlers keep their existing cleanup. The instruction length used when a string operation yields now includes F0. The separate F1 stub and the three NEC table overrides preserve their old behaviour.

This does not model the external LOCK signal, bus arbitration or DMA timing. It does not apply later processors' rules for invalid LOCK combinations to the 80286. The prefix limit remains the emulator's existing bound. The tests exercise both prefix orders, matching and mismatching SCAS, the limit, F1 and all three NEC tables.

## Comparing against recordings

The independent [SingleStepTests 80286 recordings](https://github.com/SingleStepTests/80286/tree/9cfe9fa10a10738dc41c9c3f7c3402ec052d6642) include `26 F0 89 A2 3D 8E` (89, test 4197) and `F2 F0 AA` (AA, test 4477). We compared defined flags, IP, general registers and conventional RAM. The [per-opcode report](../core-vectors.tsv) includes exclusions. Both optimisation settings produced the same results.

| Dataset | Compared | Differences before | Differences after |
| --- | ---: | ---: | ---: |
| 80286 | 113,743 | 17 | 0 |
| 80386EX | 305,268 | 522 | 522 |
| V30 | 17,349 | 0 | 0 |
| V20 common instructions on V30 | 260,880 | 2 | 2 |

The 17 corrected rows were 84, 85, 88, 89, 8B, AA, AB, AE, AF and all eight group 83 operations. Each changed by exactly one case. All other counts, including exclusions, stayed the same. These results do not measure chip cycle timing.

Run in the NP2A tree on a little-endian Mac. The last command needs a local copy of the pinned dataset. Add `--download` to fetch missing test files.

```sh
Scripts/test-patch-order 0151
Scripts/test-core-devices
Scripts/test-core-vectors --data "$VECTORS" --cpu 80286 --strict
```

## 移植時の注意

`LOCK` より前のセグメント指定と反復指定を、同じ命令の中で維持する修正です。80286とV30の命令表は初期化時に共有する部分があります。F0の処理だけを差し替えるとV30の動作まで変わるため、通常・REPE・REPNEの3表を一緒に確認してください。実機記録による検査にはバスの排他制御や割り込みの発生タイミングは含まれません。
