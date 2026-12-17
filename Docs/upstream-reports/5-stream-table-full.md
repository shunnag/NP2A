# sound/sound.c: the mixer's table of 16 streams overflows: PX2 without fmgen has no beep

**Affects:** every port: STREAM_CBMAX is in sound/sound.c. Seen with the PX2 (sound ID 0x50) and fmgen off on an IDE machine (np21kai), where the table overflows with the board's own streams alone; other configurations overflow once more streams are registered (below).
**Since:** the first commit (1528c896, 2017-06-21; the value comes from Neko Project II). Seen at 5939e0c (rev.22-271).

## What happens

```c
#define	STREAM_CBMAX	16
...
void sound_streamregist(void *hdl, SOUNDCB cbfn) {
	if (sndstream.buffer) {
		if ((cbfn) &&
			(sndstream.cbreg < (sndstream.cb + STREAM_CBMAX))) {
```

A stream registered after the 16th is ignored without notice. At a reset (pccore_reset()) and a state load (statsave_load()), after sound_reset() empties the table, the streams are registered in this order: the seek and relay sounds (fddmtrsnd_bind(), wabrlysnd_bind(): with SUPPORT_SWSEEKSND / SUPPORT_SWWABRLYSND and Seek_Vol above 0), devices that the resets create (a VERMOUTH MIDI synthesizer of the SDL and wx ports is registered when mpu98ii_reset() creates its commng), the IDE CD-DA stream (ideio_bind(), from cbuscore_bind()), then fmboard_bind(): the board's streams and, last, the beeper.

Without fmgen, opna_bind() registers up to four streams per chip (PSG, FM, rhythm, ADPCM, as the chip has them), so:

- PX2 (boardpx2_bind()): 4 + 4 + 1 + 1 + 4 for its five OPNAs, plus the 86's PCM: 15 streams.
- PX1: 10. PC-9801-86 + 118 + Sound Blaster 16: 14 with USE_MAME (12 if opl3_bind() did not also register NP2's OPL generator for the two YMF262 boards, see the report on opl3_bind()).

On an IDE machine the CD-DA stream comes first, so with the PX2 the table is full before the beeper: the beeper is never mixed (no BIOS beep, no beeper tones) after any reset or load. With the seek and relay sounds on, the last of the PX2's own streams are lost as well (its fifth OPNA and the PCM). Streams registered after the board, such as a MIDI synthesizer created later, are lost too.

With fmgen on, every OPNA is one stream (OPNA_Mix), and no board comes near the limit.

## How to reproduce

np21kai, fmgen off, sound board PX2 (0x50), an IDE interface: boot from a floppy that plays a 1 kHz beeper tone (PIT channel 1). It is silent; with fmgen on, or with any other board, it plays. In NP2A (a port of NP2kai) the same test showed the beeper silent on PX2 without fmgen before the fix and at the level of every other board after it, and its MIDI synthesizers, registered after the board, silent on PX2 in both the PC-9821 and the PC-9801 core.

## Suggested fix

Make the table larger. The table is static in sound/sound.c, no buffer is sized by it and state files do not hold it; the mixing loops (streamprepare(), streamfilewrite()) walk only the registered entries, so configurations that registered 16 streams or fewer are unchanged. The largest count found: the PX2 without fmgen with 15 streams of its own, plus the CD-DA, the beeper, the seek and relay sounds, a VERMOUTH synthesizer per MIDI port (MPU-PC98II, S-MPU A and B) and JAST SOUND: about 23. 32 entries leave room above that for 256 more bytes:

```diff
--- a/sound/sound.c
+++ b/sound/sound.c
@@ -18,7 +18,10 @@
 	SOUNDCFG	soundcfg;
 
 
-#define	STREAM_CBMAX	16
+// sound_streamregist() ignores streams beyond this many. Some configurations
+// need more than 16: PX2 without fmgen registers 15 streams of its own, beside
+// the CD-DA, the beep, the seek and relay sounds and the MIDI synthesizers.
+#define	STREAM_CBMAX	32
 
 typedef struct {
 	void	*hdl;
```

A TRACEOUT in sound_streamregist() when the table is full would make a future overflow visible.
