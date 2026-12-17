# sound/opna.c: opna_reset() leaks one fmgen OPNA per reset (inverted NULL check)

**Affects:** every build with SUPPORT_FMGEN that uses sound/opna.c (the SDL, libretro and wx ports) with fmgen enabled. The X port compiles x/ext/opna.cpp instead, whose line 114 has the same inverted check and needs the same fix. Not windows/ext/opna.cpp, which has the check the right way.
**Since:** 4c4e061 ("fix fmgen memory error", 2017-08-21). Seen at 5939e0c (rev.22-271).

## What happens

```c
void opna_reset(POPNA opna, REG8 cCaps)
{
	...
	if(enable_fmgen) {
		if(!opna->fmgen) OPNA_Destruct(opna->fmgen);   /* <- only "destroys" when there is nothing to destroy */
		opna->fmgen = OPNA_Construct();
```

The condition is inverted, so the FM::OPNA object of the previous reset is never deleted. Each call leaks the object (81,920 bytes) and the buffer FM::OPNA::Init() allocates (278,528 bytes): 360,448 bytes per chip. fmboard_reset() calls opna_reset() for every chip when the board changes and the board's own reset calls it again for the chips it uses, so a machine reset leaks at least one chip, and a state load (statsave_load() resets the board, flagload_fm() may reset it again) leaks too.

## How to reproduce

Run with fmgen enabled and reset the machine repeatedly under a leak checker. With macOS `leaks --atExit` and malloc stack logging, 20 resets of a PC-9801-86 machine gave 20 leaked FM::OPNA objects (7.2 MB), all allocated from `opna_reset -> OPNA_Construct`; none with the fix.

## Suggested fix

```diff
--- a/sound/opna.c
+++ b/sound/opna.c
@@ -118,7 +118,7 @@
 	OEMCHAR	path[MAX_PATH];
 
 	if(enable_fmgen) {
-		if(!opna->fmgen) OPNA_Destruct(opna->fmgen);
+		if(opna->fmgen) OPNA_Destruct(opna->fmgen);
 		opna->fmgen = OPNA_Construct();
 		OPNA_Init(opna->fmgen, OPNA_CLOCK*2, np2cfg.samplingrate, false, "");
 		getbiospath(path, "", NELEMENTS(path));
```

The stream callback that holds the old pointer (opna_bind(): `sound_streamregist(opna->fmgen, OPNA_Mix)`) is gone by then in all three callers: pccore_reset(), statsave_load() and np2sysp's NP21W_SWITCH_SOUNDBOARD call sound_reset() (which empties the callback table) before fmboard_reset(), and bind again afterwards.

A smaller leak stays: opna_destruct() frees the chip only `if(enable_fmgen)`, so the chips are not freed when fmgen was switched off (np2cfg.usefmgen) after they were created.
