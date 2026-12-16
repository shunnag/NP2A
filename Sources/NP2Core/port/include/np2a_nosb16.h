/*
 * NP2A port layer: np2a_nosb16.h
 *
 * Included by compiler.h in builds without the Sound Blaster 16 emulation
 * (NP2A_SB16=0, which leaves out SUPPORT_SOUND_SB16 and the SB16 sources).
 * Upstream does not compile without SUPPORT_SOUND_SB16 as it is: a few
 * declarations and comparisons outside its guards use names that only exist
 * with the define. This header supplies the minimum for those to compile,
 * and no SB16 code.
 *
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 */

#ifndef NP2A_NOSB16_H
#define NP2A_NOSB16_H

#if defined(SUPPORT_SOUND_SB16)
#error "np2a_nosb16.h is for builds without SUPPORT_SOUND_SB16"
#endif

/*
 * sound/fmboard.h declares "extern SB16 g_sb16;" outside its guards, while
 * sound/ct1741.h defines SB16 only with the define. An incomplete type is
 * enough for that declaration; every use of g_sb16 is guarded, and nothing
 * defines struct np2a_sb16_absent.
 */
typedef struct np2a_sb16_absent SB16;

/*
 * bios/bios.c, cbus/board118.c, cbus/cs4231io.c, cbus/mpu98ii.c,
 * cbus/smpu98.c and io/np2sysp.c compare the current board (g_nSoundID) with
 * the SB16 board IDs outside the guards, while pccore.h defines those IDs
 * only with the define. Here they get values outside the 8-bit range of
 * board IDs (SNDboard), so that no machine ever matches them: like
 * upstream's fmboard_reset(), which runs an unknown board ID as "no board",
 * the core treats a machine set to an SB16 board (0x41-0x46) as one without
 * a sound board. The names and their order follow pccore.h.
 */
#define SOUNDID_SB16				0x141
#define SOUNDID_PC_9801_86_WSS_SB16		0x142
#define SOUNDID_WSS_SB16			0x143
#define SOUNDID_PC_9801_86_SB16			0x144
#define SOUNDID_PC_9801_118_SB16		0x145
#define SOUNDID_PC_9801_86_118_SB16		0x146

#endif /* NP2A_NOSB16_H */
