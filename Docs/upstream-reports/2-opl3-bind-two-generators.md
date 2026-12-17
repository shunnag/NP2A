# sound/opl3.c: with USE_MAME the PC-9801-118 / Sound Blaster 16 OPL3 plays through two generators at once

**Affects:** builds that compile sound/opl3.c with USE_MAME: the SDL ports (CMake NP2kai_SDL_sources; sdl/Makefile.common, which the libretro makefile includes) and wx (NP2kai_WX_sources). The X port compiles x/ext/opl3.cpp instead, which registers oplgen whenever no external chip is attached, with or without USE_MAME, so it plays both generators as well (the fix below does not cover that file). Not the Windows build: windows/ext/opl3.cpp registers oplgen only `#ifndef USE_MAME`, that is for no board at all with USE_MAME, so there the Sound Orchestra has no generator unless an external chip is attached.
**Seen at:** 5939e0c (rev.22-271).

## What happens

With USE_MAME, cbus/board118.c, cbus/boardsb16.c and cbus/boardmo.c register the MAME YMF262 as the board's sound stream and write every register to it. They also call

```c
opl3_bind(&g_opl3[G_OPL3_INDEX]); // MAME使用の場合Key Display用
```

and pass every bank-0 write to opl3_writeRegister() "for the key display". But opl3_bind() in sound/opl3.c always does

```c
	oplgen_reset(&opl3->oplgen, nBaseClock);
	sound_streamregist(&opl3->oplgen, (SOUNDCB)oplgen_getpcm);
```

so NP2's own OPL generator is mixed as a second stream and plays the same OPL2-register notes on top of the YMF262.

Effects:

1. The output is the sum of two different emulations of the same chip (wrong level and timbre).
2. After a state load the level of a held note changes: YMF262FlagLoad() restores the MAME chip, but opl3_bind() -> restore() rewrites the oplgen registers with key-on masked (`& 0xdf`), so oplgen stays silent until the next key-on. A 1 kHz sine on OPL3 channel 1 of the PC-9801-118 had peak 20517 before the save and 15826 after the load (16-bit samples, 44.1 kHz); with oplgen not registered it is 15826 both times.
   The same tone on the Sound Blaster 16 (ports 20D2h/21D2h and 28D2h/29D2h): 12860 before, 8168 after; on the Multimedia Orchestra (288h/28Ah): 6734 before, 2042 after. With the fix: 8168 and 2042 throughout. The Sound Orchestra (18Ch/18Eh), which has only oplgen, is unchanged by the fix (4691).
3. Each such board takes one more of the 16 stream slots (STREAM_CBMAX), which is why 86 + 118 + SB16 has none left for other streams.
4. oplgen_getpcm() reads past the end of `oplcfg` on that tone (AddressSanitizer: global-buffer-overflow, READ of size 4, 4 bytes after `oplcfg`, in calcratechannel() oplgeng.c:71).

## Suggested fix

Register oplgen as a stream only where it is the board's generator (chips without OPL3 capability: the Sound Orchestra's YM3812 / Y8950). For the YMF262 boards this is what windows/ext/opl3.cpp already does with `#ifndef USE_MAME`:

```diff
--- a/sound/opl3.c
+++ b/sound/opl3.c
@@ -94,7 +94,14 @@
 	nBaseClock = (cCaps & OPL3_HAS_OPL3) ? 3579545 : 3993600;
 
 	oplgen_reset(&opl3->oplgen, nBaseClock);
-	sound_streamregist(&opl3->oplgen, (SOUNDCB)oplgen_getpcm);
+#if defined(USE_MAME)
+	/* A YMF262 board sounds through the MAME generator that its own bind
+	   registers; this one is then fed for the key display only. */
+	if (!(cCaps & OPL3_HAS_OPL3))
+#endif	/* defined(USE_MAME) */
+	{
+		sound_streamregist(&opl3->oplgen, (SOUNDCB)oplgen_getpcm);
+	}
 
 	restore(opl3);
 
```

(A plain `#ifndef USE_MAME` as in the Windows file would silence the Sound Orchestra, whose only generator is oplgen.)
