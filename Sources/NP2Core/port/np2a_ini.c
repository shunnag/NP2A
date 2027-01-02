/*
 * NP2A port layer: settings file.
 *
 * np2a.ini in the base directory is a classic INI file. The core settings
 * (np2cfg) listed in s_items below are in section [NP2A] for the PC-9821
 * core (IA-32) and in [NP2A.PC9801] for the PC-9801 core (i286). A core
 * reads and rewrites only its own section; the other sections (the other
 * core's, the window accelerator's) are kept as they are when the file is
 * rewritten.
 * Values use the conventions of the other NP2kai ports: decimal numbers,
 * hexadecimal without prefix for HEX types, "true"/"false", and
 * space-separated lists.
 *
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 */

#define NP2A_PORT_SOURCE 1
#include <compiler.h>
#include "np2a_port.h"

#include <errno.h>
#include <pthread.h>
#include <stdarg.h>
#include <inttypes.h>
#include <stdio.h>
#include <strings.h>

#include <dosio.h>
#include <pccore.h>
#include <np2.h>
#include <ini.h>
#if defined(NP2A_RS)
#include <rs_mp.h>
#include <rs_display.h>
#include <rs_voodoo2.h>
#include <rs_storage.h>
#include <clip.h>
#include <npjoy.h>
static const UINT32 s_rs_cpus[] = {1, 2, 4, 8};
static UINT32 s_default_rs_cpus = 1;
static UINT8 s_default_rs_apic;
static UINT8 s_default_rs_nd2;
static UINT8 s_default_rs_v2;
static UINT8 s_default_rs_stor;
static UINT8 s_default_rs_clip;
static UINT8 s_default_rs_joy;
#endif

#if !defined(SUPPORT_SCSI) || \
	!defined(SUPPORT_WAB) || !defined(SUPPORT_CL_GD5430) || \
	!defined(SUPPORT_GPIB) || \
	!defined(SUPPORT_SMPU98) || !defined(SUPPORT_FAST_MEMORYCHECK) || \
	!defined(SUPPORT_HOSTDRV) || !defined(SUPPORT_STATSAVE)
#error "np2a_ini.c: the settings table assumes the feature set of Package.swift"
#endif
/* The IA-32 core's features (upstream's NP2kai_ia32_definitions). The i286
   core (NP2Core98) has none of them; the table leaves out their rows there. */
#if defined(CPUCORE_IA32) && (!defined(SUPPORT_IDEIO) || !defined(SUPPORT_LARGE_MEMORY) || \
	!defined(SUPPORT_PCI) || !defined(SUPPORT_VGA_MODEX) || !defined(SUPPORT_GAMEPORT))
#error "np2a_ini.c: the settings table assumes the feature set of Package.swift"
#endif

/* One section per machine type, as upstream's ports keep the two
   configurations apart (windows/ini.cpp: [NekoProject21], [NekoProjectII]):
   their defaults and ranges differ (ExMemory, SYSIOMSK), and the PC-9801
   core lacks several PC-9821 keys. [NP2A] keeps the name and
   format it had before the PC-9801 core existed. */
#if defined(CPUCORE_IA32)
#define NP2A_INI_SECTION	"NP2A"
#else
#define NP2A_INI_SECTION	"NP2A.PC9801"
#endif
#define NP2A_INI_FILE		"np2a.ini"

/*
 * Table entries. The _Generic selections make a type mismatch between an
 * entry and its np2cfg field a compile error instead of a memory overwrite.
 * After the field come the entry's metadata (see INITBL in ini.h): when a
 * change takes effect (LIVE or RESET; every entry names one), its range,
 * choices, the hook the facade runs after a change and flags.
 *
 * LIVE means that the core reads the field whenever it uses it, or that the
 * facade runs the update NP2kai for Windows runs (HOOK). The readers are
 * listed in Docs/settings-map.tsv.
 *
 * Ranges and choices follow NP2kai for Windows: its ini table
 * (windows/ini.cpp) and the controls of its dialogs in windows/dialog
 * (e.g. the DMA channels of d_sound.cpp), which upstream's
 * LICENSES/LICENSE.TXT covers (quoted in THIRD-PARTY-NOTICES.md).
 */
#define V(lv, T)	_Generic(&(lv), T *: (void *)&(lv))
#define A(arr, T)	_Generic((arr), T *: (void *)(arr))
#define STR(key, arr, ...)		{key, INITYPE_STR, A(arr, char), sizeof(arr), __VA_ARGS__}
#define ARGH8(key, arr, ...)		{key, INITYPE_ARGH8, A(arr, UINT8), NELEMENTS(arr), __VA_ARGS__}
#define U8(key, type, lv, arg, ...)	{key, type, V(lv, UINT8), arg, __VA_ARGS__}
#define U16(key, type, lv, arg, ...)	{key, type, V(lv, UINT16), arg, __VA_ARGS__}
#define U32(key, type, lv, arg, ...)	{key, type, V(lv, UINT32), arg, __VA_ARGS__}
#define S64(key, type, lv, arg, ...)	{key, type, V(lv, SINT64), arg, __VA_ARGS__}
#define LIVE			.apply = NP2A_APPLY_LIVE
#define RESET			.apply = NP2A_APPLY_RESET
#define RANGE(lo, hi)		.minimum = (lo), .maximum = (hi)
#define CHOICES(arr)		.choices = (arr), .choicecount = NELEMENTS(arr)
#define HOOK(h)			.hook = NP2A_HOOK_##h
#define FLAGS(f)		.flags = (f)
#define HIDDEN			NP2A_SETTING_HIDDEN
#define PATH			NP2A_SETTING_PATH
#define GUEST			NP2A_SETTING_GUEST_OWNED
/* NP2A_SETTING_UNUSED_BY_CORE where only the other machine type's core reads
   the key: PC9821_ONLY for the CPUID, FPU, IDE, PEGC and PC-9821 BIOS and
   I/O options, which the i286 build compiles out; PC9801_ONLY for the GRCG
   type and the 16-colour board, which the PC-9821 always has (io/crtc.c,
   io/gdc.c). The key stays in the table, so its value is kept and
   round-trips. Each was checked against the readers in the preprocessed
   sources of both builds; Docs/settings-map.tsv (columns pc9821 and pc9801)
   records the result. */
#if defined(CPUCORE_IA32)
#define PC9821_ONLY		0
#define PC9801_ONLY		NP2A_SETTING_UNUSED_BY_CORE
#else
#define PC9821_ONLY		NP2A_SETTING_UNUSED_BY_CORE
#define PC9801_ONLY		0
#endif

/* PCBASECLOCK20 and PCBASECLOCK25 (pccore.h), as NP2kai for Windows offers. */
static const UINT32 s_baseclocks[] = {1996800, 2457600};
/* The rates np2a_config.sample_rate takes (valid_rate in np2a_facade.c). */
static const UINT32 s_samplerates[] = {11025, 22050, 44100, 48000, 88200, 96000};
/* DMA channels of the PC-9801-118 and the Windows Sound System
   (windows/dialog/d_sound.cpp s_dma118), and of the WaveStar and the
   Sound Blaster 16 (s_dmawavestar and the SB16 page). */
static const UINT32 s_dma013[] = {0, 1, 3};
static const UINT32 s_dma03[] = {0, 3};

/* The IRQ2 edge is a property of the board, independent of uPD72020. */
UINT8 np2a_vsync_irq_end;
static UINT8 s_default_irq_end;

/* Per core, like the INI section. These preferences select files,
   not the corresponding boards or memory switches. */
UINT8 np2a_external_rom[NP2A_ROM_COUNT];
static UINT8 s_default_rom[NP2A_ROM_COUNT] = {
	[NP2A_ROM_FONT] = 1, [NP2A_ROM_SOUND] = 1,
	[NP2A_ROM_GPIB] = 1, [NP2A_ROM_SCSI] = 1, [NP2A_ROM_PCI] = 1
};

static const INITBL s_items[] = {
	STR("pc_model", np2cfg.model, RESET, FLAGS(INIMETA_MODEL)),
	U32("clk_base", INITYPE_UINT32, np2cfg.baseclock, 0, RESET, CHOICES(s_baseclocks)),
	U32("clk_mult", INITYPE_UINT32, np2cfg.multiple, 0, RESET, RANGE(1, 2048)),
#if defined(NP2A_RS)
	U32("rs_cpus", INITYPE_UINT32, rs_mp_requested, 0, RESET, CHOICES(s_rs_cpus)),
	U8("rs_apic", INITYPE_BOOL, rs_apic_requested, 0, RESET),
	U8("rs_v2", INITYPE_UINT8, rs_v2_requested, 0, RESET, RANGE(0, 2)),
	U8("rs_nd2", INITYPE_BOOL, rs_nd2_requested, 0, RESET),
	U8("USENP2ST", INITYPE_BOOL, rs_stor_requested, 0, RESET),
	U8("rs_clip", INITYPE_BOOL, rs_clip_requested, 0, RESET),
	U8("rs_joy", INITYPE_BOOL, rs_joy_requested, 0, RESET),
	U8("usehdrvn", INITYPE_BOOL, np2cfg.hdrvntenable, 0, RESET),
#endif
	ARGH8("DIPswtch", np2cfg.dipsw, RESET, HOOK(DIPSW), FLAGS(GUEST)),
	ARGH8("MEMswtch", np2cfg.memsw, RESET, HOOK(MEMSW), FLAGS(GUEST)),
#if defined(SUPPORT_LARGE_MEMORY)
	U16("ExMemory", INITYPE_UINT16, np2cfg.EXTMEM, 0, RESET, RANGE(0, MEMORY_MAXSIZE)),
#else
	/* The i286 core: an 8-bit field, and the core uses at most 13 MB
	   (pccore.c). A larger file value is clamped to 13 before it is stored,
	   not cut to 8 bits; upstream's PFMAX row (windows/ini.cpp) clamps too,
	   but to MEMORY_MAXSIZE (230). Without INIFLAG_MAX the store keeps the
	   low 8 bits: a row with RANGE(0, MEMORY_MAXSIZE) read 60000 as 96, which
	   is within 230. */
	U8("ExMemory", INITYPE_UINT8 | INIFLAG_MAX, np2cfg.EXTMEM, NP2A_I286_EXTMEM_MAX, RESET,
	   RANGE(0, NP2A_I286_EXTMEM_MAX)),
#endif
	U8("ITF_WORK", INITYPE_BOOL, np2cfg.ITF_WORK, 0, RESET),
	U8("USERAM_D", INITYPE_BOOL, np2cfg.useram_d, 0, RESET),
	U8("USE_BIOS", INITYPE_BOOL, np2cfg.usebios, 0, RESET),
	U8("BIOSIOEM", INITYPE_BOOL, np2cfg.biosioemu, 0, RESET),
	/* Read, but the port never asks the core for its timing (timing.c). */
	U32("CPUSPEED", INITYPE_UINT32, np2cfg.emuspeed, 0, RESET, FLAGS(HIDDEN)),
	U8("FPU_TYPE", INITYPE_UINT8, np2cfg.fpu_type, 0, RESET, RANGE(0, 2), FLAGS(PC9821_ONLY)),
	STR("cpu_vend", np2cfg.cpu_vendor_o, RESET, FLAGS(PC9821_ONLY)),
	U32("cpu_fami", INITYPE_UINT32, np2cfg.cpu_family, 0, RESET, FLAGS(PC9821_ONLY)),
	U32("cpu_mode", INITYPE_UINT32, np2cfg.cpu_model, 0, RESET, FLAGS(PC9821_ONLY)),
	U32("cpu_step", INITYPE_UINT32, np2cfg.cpu_stepping, 0, RESET, FLAGS(PC9821_ONLY)),
	U32("cpu_feat", INITYPE_HEX32, np2cfg.cpu_feature, 0, RESET, FLAGS(PC9821_ONLY)),
	U32("cpu_f_ex", INITYPE_HEX32, np2cfg.cpu_feature_ex, 0, RESET, FLAGS(PC9821_ONLY)),
	STR("cpu_bran", np2cfg.cpu_brandstring_o, RESET, FLAGS(PC9821_ONLY)),
	U32("cpu_brid", INITYPE_HEX32, np2cfg.cpu_brandid, 0, RESET, FLAGS(PC9821_ONLY)),
	U32("cpu_fecx", INITYPE_HEX32, np2cfg.cpu_feature_ecx, 0, RESET, FLAGS(PC9821_ONLY)),
	U32("cpu_fxcx", INITYPE_HEX32, np2cfg.cpu_feature_ex_ecx, 0, RESET, FLAGS(PC9821_ONLY)),
	U32("cpu_eflg", INITYPE_HEX32, np2cfg.cpu_eflags_mask, 0, RESET, FLAGS(PC9821_ONLY)),
	U8("MODELNUM", INITYPE_HEX8, np2cfg.modelnum, 0, RESET, FLAGS(PC9821_ONLY)),
	U8("CONSTTSC", INITYPE_BOOL, np2cfg.consttsc, 0, LIVE, FLAGS(PC9821_ONLY)),
	/* No reader in the core. */
	U8("TIMERFIX", INITYPE_BOOL, np2cfg.timerfix, 0, RESET, FLAGS(HIDDEN)),
	U8("WINNTFIX", INITYPE_BOOL, np2cfg.winntfix, 0, RESET, FLAGS(PC9821_ONLY)),
	U16("SYSIOMSK", INITYPE_HEX16, np2cfg.sysiomsk, 0, RESET, FLAGS(PC9821_ONLY)),
	/* bios.c forces it to 0. */
	U8("MEMCHKMX", INITYPE_UINT8, np2cfg.memchkmx, 0, RESET, FLAGS(HIDDEN)),
	U8("memckspd", INITYPE_UINT8, np2cfg.memcheckspeed, 0, RESET, RANGE(1, 255)),
	U8("USEMOVCS", INITYPE_BOOL, np2cfg.allowMOVCS, 0, RESET, FLAGS(PC9821_ONLY)),
	/* Read only under SUPPORT_TEXTHOOK, which NP2A does not define. */
	U8("USETHOOK", INITYPE_BOOL, np2cfg.usetexthook, 0, RESET, FLAGS(HIDDEN)),

	/* The port finds the BIOS ROM in the ROM folder. */
	STR("biospath", np2cfg.biospath, RESET, FLAGS(HIDDEN | PATH)),
	U8("FONT_ROM", INITYPE_BOOL, np2a_external_rom[NP2A_ROM_FONT], 0, RESET),
	U8("SND_ROM", INITYPE_BOOL, np2a_external_rom[NP2A_ROM_SOUND], 0, RESET),
	U8("GPIB_ROM", INITYPE_BOOL, np2a_external_rom[NP2A_ROM_GPIB], 0, RESET),
	U8("SCSI_ROM", INITYPE_BOOL, np2a_external_rom[NP2A_ROM_SCSI], 0, RESET),
#if defined(SUPPORT_PCI)
	U8("PCI_ROM", INITYPE_BOOL, np2a_external_rom[NP2A_ROM_PCI], 0, RESET, FLAGS(PC9821_ONLY)),
#endif
	STR("fontfile", np2cfg.fontfile, RESET, FLAGS(PATH)),
	STR("fontface", np2cfg.fontface, RESET),

	STR("HDD1FILE", np2cfg.sasihdd[0], RESET, FLAGS(PATH)),
	STR("HDD2FILE", np2cfg.sasihdd[1], RESET, FLAGS(PATH)),
#if defined(SUPPORT_IDEIO)
	/* Without the IDE controller (the i286 core) there are two units, and
	   np2cfg.sasihdd has two entries. */
	STR("HDD3FILE", np2cfg.sasihdd[2], RESET, FLAGS(PATH)),
	STR("HDD4FILE", np2cfg.sasihdd[3], RESET, FLAGS(PATH)),
	U8("IDE1TYPE", INITYPE_UINT8, np2cfg.idetype[0], 0, RESET, RANGE(0, 2)),
	U8("IDE2TYPE", INITYPE_UINT8, np2cfg.idetype[1], 0, RESET, RANGE(0, 2)),
	U8("IDE3TYPE", INITYPE_UINT8, np2cfg.idetype[2], 0, RESET, RANGE(0, 2)),
	U8("IDE4TYPE", INITYPE_UINT8, np2cfg.idetype[3], 0, RESET, RANGE(0, 2)),
	U8("IDE_BIOS", INITYPE_BOOL, np2cfg.idebios, 0, RESET),
	U8("AIDEBIOS", INITYPE_BOOL, np2cfg.autoidebios, 0, RESET),
	U8("IDEBADDR", INITYPE_HEX8, np2cfg.idebaddr, 0, RESET),
	U32("IDERWAIT", INITYPE_UINT32, np2cfg.iderwait, 0, RESET, RANGE(0, 100000000)),
	U32("IDEWWAIT", INITYPE_UINT32, np2cfg.idewwait, 0, RESET, RANGE(0, 100000000)),
	/* No reader in the core. */
	U32("IDEMWAIT", INITYPE_UINT32, np2cfg.idemwait, 0, RESET, FLAGS(HIDDEN)),
#endif
	U8("USECDECC", INITYPE_BOOL, np2cfg.usecdecc, 0, LIVE, FLAGS(PC9821_ONLY)),
	U8("CDDTSKIP", INITYPE_BOOL, np2cfg.cddtskip, 0, LIVE, FLAGS(PC9821_ONLY)),
	STR("SCSIHDD0", np2cfg.scsihdd[0], RESET, FLAGS(PATH)),
	STR("SCSIHDD1", np2cfg.scsihdd[1], RESET, FLAGS(PATH)),
	STR("SCSIHDD2", np2cfg.scsihdd[2], RESET, FLAGS(PATH)),
	STR("SCSIHDD3", np2cfg.scsihdd[3], RESET, FLAGS(PATH)),
	U8("RASCSI92", INITYPE_BOOL, np2cfg.rascsi92, 0, RESET),

	/* Read at reset by the i286 core only: io/fdc.c sets support144 from it
	   without SUPPORT_PC9821 and to 1 with it, whatever this says. Settings >
	   Drives offers it in PC-9801 mode (1.44 MB floppy support, the
	   3.5-inch drives of later PC-9801 models). */
	U8("USE144FD", INITYPE_BOOL, np2cfg.usefd144, 0, RESET, FLAGS(PC9801_ONLY)),
	U8("FDDRIVE1", INITYPE_BITMAP, np2cfg.fddequip, 0, RESET),
	U8("FDDRIVE2", INITYPE_BITMAP, np2cfg.fddequip, 1, RESET),
	U8("FDDRIVE3", INITYPE_BITMAP, np2cfg.fddequip, 2, RESET),
	U8("FDDRIVE4", INITYPE_BITMAP, np2cfg.fddequip, 3, RESET),
	/* No sound yet: the port does not play sampled sounds
	   (soundmng_pcmplay). */
	U8("Seek_Snd", INITYPE_BOOL, np2cfg.MOTOR, 0, RESET),
	U8("Seek_Vol", INITYPE_UINT8 | INIFLAG_MAX, np2cfg.MOTORVOL, 100, RESET, RANGE(0, 100)),

	U8("use_hdrv", INITYPE_BOOL, np2cfg.hdrvenable, 0, RESET),
	STR("hdrvroot", np2cfg.hdrvroot, RESET, FLAGS(PATH)),
	U8("hdrv_acc", INITYPE_UINT8, np2cfg.hdrvacc, 0, RESET, RANGE(0, 7)),

	/* Applied to np2cfg.samplingrate at np2a_reset() (np2a_facade.c). */
	U32("SampleHz", INITYPE_UINT32, np2a_sample_rate_setting, 0, RESET, CHOICES(s_samplerates)),
	U16("Latencys", INITYPE_UINT16, np2cfg.delayms, 0, RESET, RANGE(20, 1000)),
	U8("SNDboard", INITYPE_HEX8, np2cfg.SOUND_SW, 0, RESET),
	U8("BEEP_vol", INITYPE_UINT8 | INIFLAG_AND, np2cfg.BEEP_VOL, 3, LIVE, RANGE(0, 3), HOOK(BEEP)),
	U8("xspeaker", INITYPE_BOOL, np2cfg.snd_x, 0, RESET),
	U8("SBEEPLEN", INITYPE_UINT8, np2cfg.sbeeplen, 0, RESET),
	U8("SBEEPADJ", INITYPE_BOOL, np2cfg.sbeepadj, 0, RESET),
	U8("NBEEPOFS", INITYPE_BOOL, np2cfg.nbeepofs, 0, LIVE),
	ARGH8("SND14vol", np2cfg.vol14, LIVE, RANGE(0, 15), HOOK(SND14)),
	U8("opt26BRD", INITYPE_HEX8, np2cfg.snd26opt, 0, RESET),
	U8("opt86BRD", INITYPE_HEX8, np2cfg.snd86opt, 0, RESET),
	U8("optSPBRD", INITYPE_HEX8, np2cfg.spbopt, 0, RESET),
	U8("optSPBVR", INITYPE_HEX8, np2cfg.spb_vrc, 0, RESET),
	U8("optSPBVL", INITYPE_UINT8 | INIFLAG_MAX, np2cfg.spb_vrl, 24, RESET, RANGE(0, 24)),
	U8("optSPB_X", INITYPE_BOOL, np2cfg.spb_x, 0, RESET),
	U8("USEMPU98", INITYPE_BOOL, np2cfg.mpuenable, 0, RESET),
	U8("optMPU98", INITYPE_HEX8, np2cfg.mpuopt, 0, RESET),
	U8("optMPUAT", INITYPE_BOOL, np2cfg.mpu_at, 0, RESET),
	U8("USE_SMPU", INITYPE_BOOL, np2cfg.smpuenable, 0, RESET),
	U8("opt_SMPU", INITYPE_HEX8, np2cfg.smpuopt, 0, RESET),
	U8("SMPUMUTB", INITYPE_BOOL, np2cfg.smpumuteB, 0, RESET),
#if defined(NP2A_MIDI)
	/* MIDI output (absent from builds without it, NP2A_MIDI=0); port-owned
	   (np2a_midi.c). The modules are NeiroKit's profile numbers, with the
	   module names of NP2kai for Windows (mpu98mdl, cmmidi.cpp) each stands
	   for, should an import ever translate them:
	   0 Automatic (none, or an unknown name), 1 GM (GM),
	   2 SC-55 (SC-55, CM-300, CM-500(GS)), 3 SC-55 map (GS),
	   4 SC-88 (SC-88), 5 SC-88Pro (none), 6 XG (XG),
	   7 MT-32 / CM-32L / CM-64 LA part (MT-32, CM-32L, CM-64, CM-500(LA),
	   LA): NeiroKit's SoundFont approximation; uploaded timbres are
	   ignored. 8 XGlite, 9 XGlite Extended, 10 GM2 tone selection. */
	STR("sf2_file", np2a_midicfg.sf2_file, LIVE, HOOK(SOUNDFONT), FLAGS(PATH)),
	U8("mpu98mod", INITYPE_UINT8, np2a_midicfg.mpu98mod, 0, LIVE, RANGE(0, 10), HOOK(MIDIMOD)),
	U8("smpuAmod", INITYPE_UINT8, np2a_midicfg.smpuAmod, 0, LIVE, RANGE(0, 10), HOOK(MIDIMOD)),
	U8("smpuBmod", INITYPE_UINT8, np2a_midicfg.smpuBmod, 0, LIVE, RANGE(0, 10), HOOK(MIDIMOD)),
#endif
	U16("opt118io", INITYPE_HEX16, np2cfg.snd118io, 0, RESET),
	U8("opt118id", INITYPE_HEX8, np2cfg.snd118id, 0, RESET),
	U8("opt118dm", INITYPE_UINT8, np2cfg.snd118dma, 0, RESET, CHOICES(s_dma013)),
	U8("opt118if", INITYPE_UINT8, np2cfg.snd118irqf, 0, RESET),
	U8("opt118ip", INITYPE_UINT8, np2cfg.snd118irqp, 0, RESET),
	U8("opt118im", INITYPE_UINT8, np2cfg.snd118irqm, 0, RESET),
	U8("opt118ro", INITYPE_UINT8, np2cfg.snd118rom, 0, RESET, RANGE(0, 1)),
	U8("optwssid", INITYPE_HEX8, np2cfg.sndwssid, 0, RESET),
	U8("optwssdm", INITYPE_UINT8, np2cfg.sndwssdma, 0, RESET, CHOICES(s_dma013)),
	U8("optwssip", INITYPE_UINT8, np2cfg.sndwssirq, 0, RESET),
	U16("optwsio", INITYPE_HEX16, np2cfg.sndwsio, 0, RESET),
	U8("optwsdm", INITYPE_UINT8, np2cfg.sndwsdma, 0, RESET, CHOICES(s_dma03)),
	U8("optwsirq", INITYPE_UINT8, np2cfg.sndwsirq, 0, RESET),
	U8("optwspnp", INITYPE_BOOL, np2cfg.sndwspnp, 0, RESET),
	U8("optwspcm", INITYPE_BOOL, np2cfg.sndwspcm, 0, RESET),
#if defined(SUPPORT_SOUND_SB16)
	/* Absent from builds without the Sound Blaster 16 (NP2A_SB16=0). */
	U8("optsb16p", INITYPE_HEX8, np2cfg.sndsb16io, 0, RESET),
	U8("optsb16d", INITYPE_UINT8, np2cfg.sndsb16dma, 0, RESET, CHOICES(s_dma03)),
	U8("optsb16i", INITYPE_UINT8, np2cfg.sndsb16irq, 0, RESET),
	U8("optsb16A", INITYPE_BOOL, np2cfg.sndsb16at, 0, RESET),
#endif
	U8("volume_F", INITYPE_UINT8 | INIFLAG_MAX, np2cfg.vol_fm, 128, LIVE, RANGE(0, 128), HOOK(VOLUME)),
	U8("volume_S", INITYPE_UINT8 | INIFLAG_MAX, np2cfg.vol_ssg, 128, LIVE, RANGE(0, 128), HOOK(VOLUME)),
	U8("volume_A", INITYPE_UINT8 | INIFLAG_MAX, np2cfg.vol_adpcm, 128, LIVE, RANGE(0, 128), HOOK(VOLUME)),
	U8("volume_P", INITYPE_UINT8 | INIFLAG_MAX, np2cfg.vol_pcm, 128, LIVE, RANGE(0, 128), HOOK(VOLUME)),
	U8("volume_R", INITYPE_UINT8 | INIFLAG_MAX, np2cfg.vol_rhythm, 128, LIVE, RANGE(0, 128), HOOK(VOLUME)),
#if defined(NP2A_MIDI)
	U8("volume_V", INITYPE_UINT8 | INIFLAG_MAX, np2cfg.vol_midi, 128, LIVE, RANGE(0, 128), HOOK(MIDIVOL)),
#endif
	U8("DAVOLUME", INITYPE_UINT8, np2cfg.davolume, 0, LIVE, RANGE(0, 255), FLAGS(PC9821_ONLY)),
#if defined(SUPPORT_FMGEN)
	U8("USEFMGEN", INITYPE_BOOL, np2cfg.usefmgen, 0, RESET),
#endif
#if defined(SUPPORT_GAMEPORT)
	U8("GAMEPORT", INITYPE_BOOL, np2cfg.gameport, 0, RESET),
	U8("ANLG_JOY", INITYPE_BOOL, np2cfg.analogjoy, 0, LIVE),
#endif

	U8("btnRAPID", INITYPE_BOOL, np2cfg.BTN_RAPID, 0, LIVE),
	U8("btn_MODE", INITYPE_BOOL, np2cfg.BTN_MODE, 0, LIVE),
	U8("MS_RAPID", INITYPE_BOOL, np2cfg.MOUSERAPID, 0, LIVE),
	U8("SLOWMOUS", INITYPE_BOOL, np2cfg.slowmous, 0, LIVE),
	U8("keyrepeat_enable", INITYPE_BOOL, np2cfg.keyrepeat_enable, 0, LIVE),
	U16("keyrepeat_delay", INITYPE_UINT16, np2cfg.keyrepeat_delay, 0, LIVE, RANGE(1, 10000)),
	U16("keyrepeat_interval", INITYPE_UINT16, np2cfg.keyrepeat_interval, 0, LIVE, RANGE(1, 10000)),
	/* NP2A keys: NP2kai for Windows has these as menu items only. */
	U8("KEY_MODE", INITYPE_UINT8, np2cfg.KEY_MODE, 0, LIVE, RANGE(0, 2), HOOK(JOYKEY)),
	U8("XSHIFT", INITYPE_UINT8, np2cfg.XSHIFT, 0, LIVE, RANGE(0, 7), HOOK(XSHIFT)),

	ARGH8("VRAMwait", np2cfg.wait, LIVE, RANGE(0, 32)),
	U8("DispSync", INITYPE_BOOL, np2cfg.DISPSYNC, 0, LIVE),
	U8("Real_Pal", INITYPE_BOOL, np2cfg.RASTER, 0, LIVE),
	U8("RPal_tim", INITYPE_UINT8 | INIFLAG_MAX, np2cfg.realpal, 64, LIVE, RANGE(0, 64)),
	U8("uPD72020", INITYPE_BOOL, np2cfg.uPD72020, 0, LIVE, HOOK(GRAPHICS)),
	U8("VSIRQEND", INITYPE_BOOL, np2a_vsync_irq_end, 0, LIVE),
	U8("GRCG_EGC", INITYPE_UINT8 | INIFLAG_AND, np2cfg.grcg, 3, RESET, RANGE(0, 3), FLAGS(PC9801_ONLY)),
	U8("color16b", INITYPE_BOOL, np2cfg.color16, 0, RESET, FLAGS(PC9801_ONLY)),
	U8("USEPEGCP", INITYPE_BOOL, np2cfg.usepegcplane, 0, RESET, FLAGS(PC9821_ONLY)),
	U8("GDCWOVRG", INITYPE_BOOL, np2cfg.gdcwovrg, 0, LIVE, HOOK(OVERRANGE)),
	U8("skipline", INITYPE_BOOL, np2cfg.skipline, 0, LIVE, HOOK(SKIPLINE)),
	U16("skplight", INITYPE_UINT16, np2cfg.skiplight, 0, LIVE, RANGE(0, 255), HOOK(SKIPLINE)),
	U8("LCD_MODE", INITYPE_UINT8 | INIFLAG_AND, np2cfg.LCD_MODE, 3, LIVE, RANGE(0, 3), HOOK(LCD)),
	U32("BG_COLOR", INITYPE_HEX32 | INIFLAG_AND, np2cfg.BG_COLOR, 0xffffff, LIVE, RANGE(0, 0xffffff), HOOK(LCD)),
	U32("FG_COLOR", INITYPE_HEX32 | INIFLAG_AND, np2cfg.FG_COLOR, 0xffffff, LIVE, RANGE(0, 0xffffff), HOOK(LCD)),
	/* Only silences the relay click, which the port does not play. */
	U8("WAB_ANSW", INITYPE_UINT8, np2cfg.wabasw, 0, RESET, RANGE(0, 1)),
	U8("USE_CLGD", INITYPE_BOOL, np2cfg.usegd5430, 0, RESET),
	U16("CLGDTYPE", INITYPE_HEX16, np2cfg.gd5430type, 0, RESET),
	U8("CLGDFCUR", INITYPE_BOOL, np2cfg.gd5430fakecur, 0, RESET),
	U8("GDMELOFS", INITYPE_UINT8, np2cfg.gd5430melofs, 0, RESET),
	U8("GANBBSEX", INITYPE_BOOL, np2cfg.ga98nb_bigscrn_ex, 0, RESET),
#if defined(SUPPORT_VGA_MODEX)
	U8("USEMODEX", INITYPE_BOOL, np2cfg.usemodex, 0, RESET),
#endif

	U8("pc9861_e", INITYPE_BOOL, np2cfg.pc9861enable, 0, RESET),
	ARGH8("pc9861_s", np2cfg.pc9861sw, RESET),
	/* No reader in the core: only NP2kai for Windows' jumper picture
	   (windows/dialog/d_serial.cpp) edits it. */
	ARGH8("pc9861_j", np2cfg.pc9861jmp, RESET, FLAGS(HIDDEN)),
	/* No reader in the core: the GPIB board is there unless memory switch
	   3 bit 5 is set. */
	U8("USE_GPIB", INITYPE_BOOL, np2cfg.usegpib, 0, RESET, FLAGS(HIDDEN)),
	U8("GPIB_IRQ", INITYPE_UINT8, np2cfg.gpibirq, 0, RESET),
	U8("GPIBMODE", INITYPE_UINT8, np2cfg.gpibmode, 0, RESET),
	U8("GPIBADDR", INITYPE_UINT8, np2cfg.gpibaddr, 0, RESET, RANGE(0, 30)),
	U8("GPIBEXIO", INITYPE_UINT8, np2cfg.gpibexio, 0, RESET),
#if defined(SUPPORT_PCI)
	U8("USE98PCI", INITYPE_BOOL, np2cfg.usepci, 0, RESET),
	U8("PCI_PCMC", INITYPE_UINT8, np2cfg.pci_pcmc, 0, RESET, RANGE(0, 2)),
	U8("P_BIOS32", INITYPE_BOOL, np2cfg.pci_bios32, 0, RESET),
#endif

	U8("calendar", INITYPE_BOOL, np2cfg.calendar, 0, LIVE),
	S64("CAL_VOFS", INITYPE_SINT64, np2cfg.cal_vofs, 0, RESET, FLAGS(GUEST)),
	/* No reader in the core; the port has its own state slots. */
	U8("STATSAVE", INITYPE_BOOL, np2cfg.statsave, 0, RESET, FLAGS(HIDDEN)),
};

#undef V
#undef A
#undef STR
#undef ARGH8
#undef U8
#undef U16
#undef U32
#undef S64
#undef LIVE
#undef RESET
#undef RANGE
#undef CHOICES
#undef HOOK
#undef FLAGS
#undef HIDDEN
#undef PATH
#undef GUEST
#undef PC9821_ONLY
#undef PC9801_ONLY

/* ---- value conversion --------------------------------------------------- */

static const char str_true[] = "true";
static const char str_false[] = "false";

static void appendf(char *buf, size_t size, size_t *pos, const char *fmt, ...) __attribute__((format(printf, 4, 5)));

static void appendf(char *buf, size_t size, size_t *pos, const char *fmt, ...)
{
	va_list ap;
	int n;
	if (*pos >= size) {
		return;
	}
	va_start(ap, fmt);
	n = vsnprintf(buf + *pos, size - *pos, fmt, ap);
	va_end(ap);
	if (n > 0) {
		*pos += (size_t)n;
		if (*pos >= size) {
			*pos = size - 1;
		}
	}
}

/* Formats the value of an entry as INI text. */
static void format_value(const INITBL *p, char *buf, size_t size)
{
	size_t pos = 0;
	UINT i;

	if (size == 0) {
		return;
	}
	buf[0] = '\0';
	switch (p->itemtype & INITYPE_MASK) {
	case INITYPE_STR:
		milstr_ncpy(buf, (const char *)p->value, (int)size);
		break;
	case INITYPE_BOOL:
		milstr_ncpy(buf, (*(const UINT8 *)p->value) ? str_true : str_false, (int)size);
		break;
	case INITYPE_BITMAP:
		milstr_ncpy(buf, ((*(const UINT8 *)p->value) & (1u << p->arg)) ? str_true : str_false, (int)size);
		break;
	case INITYPE_ARGH8:
	case INITYPE_BYTE3:
		for (i = 0; i < ((p->itemtype & INITYPE_MASK) == INITYPE_BYTE3 ? 3 : p->arg); i++) {
			appendf(buf, size, &pos, i ? " %02x" : "%02x", ((const UINT8 *)p->value)[i]);
		}
		break;
	case INITYPE_ARGS16:
		for (i = 0; i < p->arg; i++) {
			appendf(buf, size, &pos, i ? " %d" : "%d", ((const SINT16 *)p->value)[i]);
		}
		break;
	case INITYPE_ARGU32:
		for (i = 0; i < p->arg; i++) {
			appendf(buf, size, &pos, i ? " %u" : "%u", ((const UINT32 *)p->value)[i]);
		}
		break;
	case INITYPE_SINT8:
		appendf(buf, size, &pos, "%d", *(const SINT8 *)p->value);
		break;
	case INITYPE_SINT16:
		appendf(buf, size, &pos, "%d", *(const SINT16 *)p->value);
		break;
	case INITYPE_SINT32:
		appendf(buf, size, &pos, "%d", *(const SINT32 *)p->value);
		break;
	case INITYPE_SINT64:
		appendf(buf, size, &pos, "%" PRId64, (int64_t)*(const SINT64 *)p->value);
		break;
	case INITYPE_UINT8:
	case INITYPE_KB:
		appendf(buf, size, &pos, "%u", *(const UINT8 *)p->value);
		break;
	case INITYPE_UINT16:
		appendf(buf, size, &pos, "%u", *(const UINT16 *)p->value);
		break;
	case INITYPE_UINT32:
		appendf(buf, size, &pos, "%u", *(const UINT32 *)p->value);
		break;
	case INITYPE_UINT64:
		appendf(buf, size, &pos, "%" PRIu64, (uint64_t)*(const UINT64 *)p->value);
		break;
	case INITYPE_HEX8:
		appendf(buf, size, &pos, "%02x", *(const UINT8 *)p->value);
		break;
	case INITYPE_HEX16:
		appendf(buf, size, &pos, "%04x", *(const UINT16 *)p->value);
		break;
	case INITYPE_HEX32:
		appendf(buf, size, &pos, "%08x", *(const UINT32 *)p->value);
		break;
	case INITYPE_HEX64:
		appendf(buf, size, &pos, "%016" PRIx64, (uint64_t)*(const UINT64 *)p->value);
		break;
	default:
		break;
	}
}

static BRESULT parse_bool(const char *s, UINT8 *out)
{
	if (!strcasecmp(s, "true") || !strcasecmp(s, "1") || !strcasecmp(s, "yes") || !strcasecmp(s, "on")) {
		*out = 1;
		return SUCCESS;
	}
	if (!strcasecmp(s, "false") || !strcasecmp(s, "0") || !strcasecmp(s, "no") || !strcasecmp(s, "off")) {
		*out = 0;
		return SUCCESS;
	}
	return FAILURE;
}

static BRESULT parse_signed(const char *s, int base, long long lo, long long hi, long long *out)
{
	char *end;
	long long v;
	errno = 0;
	v = strtoll(s, &end, base);
	if ((end == s) || (*end != '\0') || (errno != 0) || (v < lo) || (v > hi)) {
		return FAILURE;
	}
	*out = v;
	return SUCCESS;
}

static BRESULT parse_unsigned(const char *s, int base, unsigned long long hi, unsigned long long *out)
{
	char *end;
	unsigned long long v;
	if (*s == '-') {
		return FAILURE;
	}
	errno = 0;
	v = strtoull(s, &end, base);
	if ((end == s) || (*end != '\0') || (errno != 0) || (v > hi)) {
		return FAILURE;
	}
	*out = v;
	return SUCCESS;
}

/* Parses a list of up to max numbers separated by spaces or commas. */
static UINT parse_list(const char *s, int base, BOOL sign, unsigned long long *uv, long long *sv, UINT max)
{
	UINT n = 0;
	char work[32];

	while ((*s != '\0') && (n < max)) {
		size_t len = 0;
		while ((*s == ' ') || (*s == ',') || (*s == '\t')) {
			s++;
		}
		while ((*s != '\0') && (*s != ' ') && (*s != ',') && (*s != '\t')) {
			if (len + 1 < sizeof(work)) {
				work[len++] = *s;
			}
			s++;
		}
		work[len] = '\0';
		if (len == 0) {
			break;
		}
		if (sign) {
			if (parse_signed(work, base, INT64_MIN, INT64_MAX, &sv[n]) != SUCCESS) {
				break;
			}
		} else if (parse_unsigned(work, base, UINT64_MAX, &uv[n]) != SUCCESS) {
			break;
		}
		n++;
	}
	return n;
}

/* Parses INI text into the value of an entry. */
static BRESULT parse_value(const INITBL *p, const char *s)
{
	unsigned long long u;
	long long v;
	unsigned long long ulist[256];
	long long slist[256];
	UINT8 b;
	UINT i, n, count;
	UINT type = p->itemtype & INITYPE_MASK;
	BOOL max = (p->itemtype & INIFLAG_MAX) ? TRUE : FALSE;
	BOOL and = (p->itemtype & INIFLAG_AND) ? TRUE : FALSE;

	switch (type) {
	case INITYPE_STR:
		milstr_ncpy((char *)p->value, s, (int)p->arg);
		return SUCCESS;
	case INITYPE_BOOL:
		if (parse_bool(s, &b) != SUCCESS) {
			return FAILURE;
		}
		*(UINT8 *)p->value = b;
		return SUCCESS;
	case INITYPE_BITMAP:
		if (parse_bool(s, &b) != SUCCESS) {
			return FAILURE;
		}
		if (b) {
			*(UINT8 *)p->value |= (UINT8)(1u << p->arg);
		} else {
			*(UINT8 *)p->value &= (UINT8)~(1u << p->arg);
		}
		return SUCCESS;
	case INITYPE_ARGH8:
	case INITYPE_BYTE3:
		count = (type == INITYPE_BYTE3) ? 3 : MIN(p->arg, 256u);
		n = parse_list(s, 16, FALSE, ulist, slist, count);
		for (i = 0; i < n; i++) {
			((UINT8 *)p->value)[i] = (UINT8)ulist[i];
		}
		return (n > 0) ? SUCCESS : FAILURE;
	case INITYPE_ARGS16:
		n = parse_list(s, 10, TRUE, ulist, slist, MIN(p->arg, 256u));
		for (i = 0; i < n; i++) {
			((SINT16 *)p->value)[i] = (SINT16)slist[i];
		}
		return (n > 0) ? SUCCESS : FAILURE;
	case INITYPE_ARGU32:
		n = parse_list(s, 10, FALSE, ulist, slist, MIN(p->arg, 256u));
		for (i = 0; i < n; i++) {
			((UINT32 *)p->value)[i] = (UINT32)ulist[i];
		}
		return (n > 0) ? SUCCESS : FAILURE;
	case INITYPE_SINT8:
	case INITYPE_SINT16:
	case INITYPE_SINT32:
	case INITYPE_SINT64:
		if (parse_signed(s, 10, INT64_MIN, INT64_MAX, &v) != SUCCESS) {
			return FAILURE;
		}
		if (max && (v > (long long)p->arg)) {
			v = (long long)p->arg;
		}
		if (type == INITYPE_SINT8) {
			*(SINT8 *)p->value = (SINT8)v;
		} else if (type == INITYPE_SINT16) {
			*(SINT16 *)p->value = (SINT16)v;
		} else if (type == INITYPE_SINT32) {
			*(SINT32 *)p->value = (SINT32)v;
		} else {
			*(SINT64 *)p->value = (SINT64)v;
		}
		return SUCCESS;
	case INITYPE_UINT8:
	case INITYPE_UINT16:
	case INITYPE_UINT32:
	case INITYPE_UINT64:
	case INITYPE_HEX8:
	case INITYPE_HEX16:
	case INITYPE_HEX32:
	case INITYPE_HEX64:
	case INITYPE_KB:
		if (parse_unsigned(s, ((type >= INITYPE_HEX8) && (type <= INITYPE_HEX64)) ? 16 : 10, UINT64_MAX, &u) != SUCCESS) {
			return FAILURE;
		}
		if (max && (u > p->arg)) {
			u = p->arg;
		}
		if (and) {
			u &= p->arg;
		}
		switch (type) {
		case INITYPE_UINT8:
		case INITYPE_HEX8:
		case INITYPE_KB:
			*(UINT8 *)p->value = (UINT8)u;
			break;
		case INITYPE_UINT16:
		case INITYPE_HEX16:
			*(UINT16 *)p->value = (UINT16)u;
			break;
		case INITYPE_UINT32:
		case INITYPE_HEX32:
			*(UINT32 *)p->value = (UINT32)u;
			break;
		default:
			*(UINT64 *)p->value = (UINT64)u;
			break;
		}
		return SUCCESS;
	default:
		return FAILURE;
	}
}

/* ---- INI file ----------------------------------------------------------- */

/* Reads a whole file into a NUL-terminated buffer (NULL if missing). */
static char *read_file(const char *path)
{
	FILE *fp = fopen(path, "rb");
	char *buf = NULL;
	size_t len = 0, cap = 0, n;

	if (fp == NULL) {
		return NULL;
	}
	for (;;) {
		if (cap - len < 4096) {
			char *p = (char *)realloc(buf, cap + 65536);
			if (p == NULL) {
				free(buf);
				fclose(fp);
				return NULL;
			}
			buf = p;
			cap += 65536;
		}
		n = fread(buf + len, 1, cap - len - 1, fp);
		len += n;
		if (n == 0) {
			break;
		}
	}
	fclose(fp);
	buf[len] = '\0';
	return buf;
}

static char *trim(char *s)
{
	char *e;
	while ((*s == ' ') || (*s == '\t')) {
		s++;
	}
	e = s + strlen(s);
	while ((e > s) && ((e[-1] == ' ') || (e[-1] == '\t') || (e[-1] == '\r') || (e[-1] == '\n'))) {
		e--;
	}
	*e = '\0';
	return s;
}

/* Classifies one line (modified in place). Returns 1 for a section header
   (*name set), 2 for key=value (*name, *value set), 0 otherwise. */
static int parse_line(char *line, char **name, char **value)
{
	char *s = trim(line);
	char *eq;

	if ((*s == '\0') || (*s == ';') || (*s == '#')) {
		return 0;
	}
	if (*s == '[') {
		char *close = strchr(s, ']');
		if (close == NULL) {
			return 0;
		}
		*close = '\0';
		*name = trim(s + 1);
		return 1;
	}
	eq = strchr(s, '=');
	if (eq == NULL) {
		return 0;
	}
	*eq = '\0';
	*name = trim(s);
	*value = trim(eq + 1);
	return 2;
}

static const INITBL *find_item(const INITBL *tbl, UINT count, const char *key)
{
	UINT i;
	for (i = 0; i < count; i++) {
		if (!strcasecmp(tbl[i].item, key)) {
			return &tbl[i];
		}
	}
	return NULL;
}

void ini_read(const OEMCHAR *path, const OEMCHAR *title, const INITBL *tbl, UINT count)
{
	char *buf = read_file(path);
	char *line, *next, *name, *value;
	BOOL insection = FALSE;

	if (buf == NULL) {
		return;
	}
	for (line = buf; line != NULL; line = next) {
		next = strchr(line, '\n');
		if (next != NULL) {
			*next++ = '\0';
		}
		switch (parse_line(line, &name, &value)) {
		case 1:
			insection = (strcasecmp(name, title) == 0) ? TRUE : FALSE;
			break;
		case 2:
			if (insection) {
				const INITBL *p = find_item(tbl, count, name);
				if ((p != NULL) && ((p->itemtype & INITYPE_MASK) != INITYPE_USER)) {
					parse_value(p, value);
				}
			}
			break;
		default:
			break;
		}
	}
	free(buf);
}

typedef struct {
	char *buf;
	size_t len;
	size_t cap;
	BOOL failed;
} OUTBUF;

static void out_append(OUTBUF *o, const char *s, size_t n)
{
	if (o->failed) {
		return;
	}
	if (o->len + n + 1 > o->cap) {
		size_t cap = (o->cap ? o->cap * 2 : 65536);
		char *p;
		while (cap < o->len + n + 1) {
			cap *= 2;
		}
		p = (char *)realloc(o->buf, cap);
		if (p == NULL) {
			o->failed = TRUE;
			return;
		}
		o->buf = p;
		o->cap = cap;
	}
	memcpy(o->buf + o->len, s, n);
	o->len += n;
	o->buf[o->len] = '\0';
}

static void out_puts(OUTBUF *o, const char *s)
{
	out_append(o, s, strlen(s));
}

/* Writes the entries of tbl. Read-only entries (INIFLAG_RO) are written only
   if present[i] (they were in the file before). */
static void out_items(OUTBUF *o, const INITBL *tbl, UINT count, const UINT8 *present)
{
	char value[4096];
	UINT i;
	for (i = 0; i < count; i++) {
		if ((tbl[i].itemtype & INITYPE_MASK) == INITYPE_USER) {
			continue;
		}
		if ((tbl[i].itemtype & INIFLAG_RO) && !(present && present[i])) {
			continue;
		}
		format_value(&tbl[i], value, sizeof(value));
		out_puts(o, tbl[i].item);
		out_puts(o, "=");
		out_puts(o, value);
		out_puts(o, "\n");
	}
}

void ini_write(const OEMCHAR *path, const OEMCHAR *title, const INITBL *tbl, UINT count)
{
	char *old = read_file(path);
	OUTBUF o;
	UINT8 *present = (UINT8 *)calloc(count ? count : 1, 1);
	char tmppath[MAX_PATH + 8];
	char *line, *next, *name, *value;
	BOOL insection = FALSE;
	BOOL written = FALSE;
	FILE *fp;

	memset(&o, 0, sizeof(o));
	if (present == NULL) {
		free(old);
		return;
	}

	/* which read-only entries are already in the file */
	if (old != NULL) {
		char *copy = strdup(old);
		if (copy != NULL) {
			for (line = copy; line != NULL; line = next) {
				next = strchr(line, '\n');
				if (next != NULL) {
					*next++ = '\0';
				}
				switch (parse_line(line, &name, &value)) {
				case 1:
					insection = (strcasecmp(name, title) == 0) ? TRUE : FALSE;
					break;
				case 2:
					if (insection) {
						const INITBL *p = find_item(tbl, count, name);
						if (p != NULL) {
							present[p - tbl] = 1;
						}
					}
					break;
				default:
					break;
				}
			}
			free(copy);
		}
	}

	/* copy the file, replacing the entries of tbl in section [title] */
	insection = FALSE;
	if (old != NULL) {
		for (line = old; line != NULL; line = next) {
			char work[4096];
			int kind;
			next = strchr(line, '\n');
			if (next != NULL) {
				*next++ = '\0';
			}
			if ((next == NULL) && (*line == '\0')) {
				break;
			}
			milstr_ncpy(work, line, sizeof(work));
			kind = parse_line(work, &name, &value);
			if (kind == 1) {
				insection = (strcasecmp(name, title) == 0) ? TRUE : FALSE;
				out_puts(&o, line);
				out_puts(&o, "\n");
				if (insection && !written) {
					out_items(&o, tbl, count, present);
					written = TRUE;
				}
				continue;
			}
			if (insection && (kind == 2) && (find_item(tbl, count, name) != NULL)) {
				continue;
			}
			out_puts(&o, line);
			out_puts(&o, "\n");
		}
	}
	if (!written) {
		if (o.len > 0) {
			out_puts(&o, "\n");
		}
		out_puts(&o, "[");
		out_puts(&o, title);
		out_puts(&o, "]\n");
		out_items(&o, tbl, count, present);
	}
	free(old);
	free(present);
	if (o.failed) {
		free(o.buf);
		return;
	}

	/* write a temporary file and move it into place */
	snprintf(tmppath, sizeof(tmppath), "%s.tmp", path);
	fp = fopen(tmppath, "wb");
	if (fp != NULL) {
		size_t n = (o.len > 0) ? fwrite(o.buf, 1, o.len, fp) : 0;
		BOOL ok = (n == o.len) ? TRUE : FALSE;
		if (fclose(fp) != 0) {
			ok = FALSE;
		}
		if (ok && (rename(tmppath, path) == 0)) {
			/* done */
		} else {
			remove(tmppath);
		}
	}
	free(o.buf);
}

/* ---- the port's settings file ------------------------------------------- */

void initgetfile(OEMCHAR *lpPath, unsigned int cchPath)
{
	np2a_base_path(NP2A_INI_FILE, lpPath, cchPath);
}

void initload(void)
{
	char path[MAX_PATH];
	initgetfile(path, sizeof(path));
	ini_read(path, NP2A_INI_SECTION, s_items, NELEMENTS(s_items));
}

void initsave(void)
{
	char path[MAX_PATH];
	initgetfile(path, sizeof(path));
	ini_write(path, NP2A_INI_SECTION, s_items, NELEMENTS(s_items));
}

/* ---- facade: generic access --------------------------------------------- */

size_t np2a_ini_count(void)
{
	return NELEMENTS(s_items);
}

const char *np2a_ini_key(size_t index)
{
	return (index < NELEMENTS(s_items)) ? s_items[index].item : NULL;
}

BRESULT np2a_ini_get(const char *key, char *buf, size_t size)
{
	const INITBL *p;
	if ((key == NULL) || (buf == NULL) || (size == 0)) {
		return FAILURE;
	}
	p = find_item(s_items, NELEMENTS(s_items), key);
	if (p == NULL) {
		return FAILURE;
	}
	format_value(p, buf, size);
	return SUCCESS;
}

/* ---- facade: metadata, validation and defaults --------------------------- */

/* Largest value a number field holds. */
static UINT64 field_max(UINT type)
{
	switch (type) {
	case INITYPE_BOOL:
	case INITYPE_BITMAP:
		return 1;
	case INITYPE_UINT8:
	case INITYPE_HEX8:
	case INITYPE_ARGH8:
		return 0xff;
	case INITYPE_UINT16:
	case INITYPE_HEX16:
		return 0xffff;
	case INITYPE_UINT32:
	case INITYPE_HEX32:
		return 0xffffffffu;
	case INITYPE_SINT64:
		return (UINT64)INT64_MAX;
	default:
		return UINT64_MAX;
	}
}

/* Effective range of a number, or of each element of a list. */
static void item_range(const INITBL *p, SINT64 *lo, UINT64 *hi)
{
	const UINT type = p->itemtype & INITYPE_MASK;
	if (p->maximum != 0) {
		*lo = p->minimum;
		*hi = p->maximum;
	} else if (type == INITYPE_SINT64) {
		*lo = INT64_MIN;
		*hi = (UINT64)INT64_MAX;
	} else {
		*lo = 0;
		*hi = field_max(type);
	}
}

static BOOL is_choice(const INITBL *p, UINT64 u)
{
	UINT i;
	if (p->choices == NULL) {
		return TRUE;
	}
	for (i = 0; i < p->choicecount; i++) {
		if (p->choices[i] == u) {
			return TRUE;
		}
	}
	return FALSE;
}

static BOOL unsigned_ok(const INITBL *p, UINT64 u)
{
	SINT64 lo;
	UINT64 hi;
	item_range(p, &lo, &hi);
	return ((lo <= 0) || (u >= (UINT64)lo)) && (u <= hi) && is_choice(p, u);
}

static UINT64 get_unsigned(const INITBL *p)
{
	switch (p->itemtype & INITYPE_MASK) {
	case INITYPE_UINT16:
	case INITYPE_HEX16:
		return *(const UINT16 *)p->value;
	case INITYPE_UINT32:
	case INITYPE_HEX32:
		return *(const UINT32 *)p->value;
	default:
		return *(const UINT8 *)p->value;
	}
}

static void put_unsigned(const INITBL *p, UINT64 u)
{
	switch (p->itemtype & INITYPE_MASK) {
	case INITYPE_UINT16:
	case INITYPE_HEX16:
		*(UINT16 *)p->value = (UINT16)u;
		break;
	case INITYPE_UINT32:
	case INITYPE_HEX32:
		*(UINT32 *)p->value = (UINT32)u;
		break;
	default:
		*(UINT8 *)p->value = (UINT8)u;
		break;
	}
}

static BOOL is_unsigned_type(UINT type)
{
	return (type == INITYPE_UINT8) || (type == INITYPE_UINT16) || (type == INITYPE_UINT32) ||
		(type == INITYPE_HEX8) || (type == INITYPE_HEX16) || (type == INITYPE_HEX32);
}

/* The machine model names pc_model takes (pccore.c compares them in upper
   case: VM, VX and EPSON). */
static const char *model_name(const char *s)
{
	static const char *const names[] = {"VM", "VX", "EPSON"};
	UINT i;
	for (i = 0; i < NELEMENTS(names); i++) {
		if (!strcasecmp(s, names[i])) {
			return names[i];
		}
	}
	return NULL;
}

/* Splits a list into exactly count numbers in base; FAILURE for another
   count or an element that is not a number of at most 31 characters. */
static BRESULT parse_exact_list(const char *s, int base, UINT count, UINT64 *out)
{
	UINT n = 0;
	char work[32];

	for (;;) {
		size_t len = 0;
		while ((*s == ' ') || (*s == ',') || (*s == '\t')) {
			s++;
		}
		if (*s == '\0') {
			break;
		}
		while ((*s != '\0') && (*s != ' ') && (*s != ',') && (*s != '\t')) {
			if (len + 1 >= sizeof(work)) {
				return FAILURE;
			}
			work[len++] = *s++;
		}
		work[len] = '\0';
		if ((n >= count) || (parse_unsigned(work, base, UINT64_MAX, &out[n]) != SUCCESS)) {
			return FAILURE;
		}
		n++;
	}
	return (n == count) ? SUCCESS : FAILURE;
}

BRESULT np2a_ini_set(const char *key, const char *value)
{
	const INITBL *p;
	char work[MAX_PATH * 2];
	const char *s;
	UINT t;
	UINT64 u;
	long long v;
	SINT64 lo;
	UINT64 hi;
	UINT64 list[256];
	UINT i;

	if ((key == NULL) || (value == NULL)) {
		return FAILURE;
	}
	p = find_item(s_items, NELEMENTS(s_items), key);
	if (p == NULL) {
		return FAILURE;
	}
	t = p->itemtype & INITYPE_MASK;
	if (t == INITYPE_STR) {
		if (p->flags & INIMETA_MODEL) {
			const char *name = model_name(value);
			if (name == NULL) {
				return FAILURE;
			}
			milstr_ncpy((char *)p->value, name, (int)p->arg);
			return SUCCESS;
		}
		if (strlen(value) >= p->arg) {
			return FAILURE;
		}
		milstr_ncpy((char *)p->value, value, (int)p->arg);
		return SUCCESS;
	}
	if (strlen(value) >= sizeof(work)) {
		return FAILURE;
	}
	milstr_ncpy(work, value, sizeof(work));
	s = trim(work);
	item_range(p, &lo, &hi);
	switch (t) {
	case INITYPE_BOOL:
	case INITYPE_BITMAP:
		return parse_value(p, s);
	case INITYPE_ARGH8:
		if ((p->arg > NELEMENTS(list)) || (parse_exact_list(s, 16, p->arg, list) != SUCCESS)) {
			return FAILURE;
		}
		for (i = 0; i < p->arg; i++) {
			if (((lo > 0) && (list[i] < (UINT64)lo)) || (list[i] > hi)) {
				return FAILURE;
			}
		}
		for (i = 0; i < p->arg; i++) {
			((UINT8 *)p->value)[i] = (UINT8)list[i];
		}
		return SUCCESS;
	case INITYPE_SINT64:
		if (parse_signed(s, 10, (long long)lo, (long long)hi, &v) != SUCCESS) {
			return FAILURE;
		}
		*(SINT64 *)p->value = (SINT64)v;
		return SUCCESS;
	default:
		if (!is_unsigned_type(t)) {
			return FAILURE;
		}
		if (parse_unsigned(s, ((t >= INITYPE_HEX8) && (t <= INITYPE_HEX64)) ? 16 : 10, field_max(t), &u) != SUCCESS) {
			return FAILURE;
		}
		if (!unsigned_ok(p, u)) {
			return FAILURE;
		}
		put_unsigned(p, u);
		return SUCCESS;
	}
}

/* ---- defaults ----------------------------------------------------------- */

/*
 * The defaults are np2cfg after pccore_setdefault() and the host overrides.
 * Before the first core exists, take_defaults() borrows np2cfg and puts
 * it back; s_defaults_lock keeps that apart from np2a_initialize(), which
 * runs pccore_setdefault() through np2a_ini_setdefault(), and from readers
 * of the snapshot on other threads (the app asks for defaults on its main
 * thread while a session may be starting).
 */
static pthread_mutex_t s_defaults_lock = PTHREAD_MUTEX_INITIALIZER;
static NP2CFG s_default_cfg;
static UINT32 s_default_rate;
/* The defaults of the port's own MIDI settings (np2a_midicfg): all zero,
   the state np2a_initialize() clears the struct to. */
static NP2AMIDICFG s_default_midicfg;
static BOOL s_defaults_taken;

static void apply_and_snapshot_defaults(void)
{
	pccore_setdefault();
	/* N88-BASIC needs the real system image. IDE option ROMs vary
	   by model. Default to emulation and respect explicit INI choices. */
	np2cfg.usebios = 0;
#if defined(SUPPORT_IDEIO)
	np2cfg.idebios = 0;
#endif
#if defined(NP2A_RS)
	np2cfg.hdrvntenable = 0;
#endif
#if defined(NP2A_MIDI)
	np2cfg.vol_midi = NP2A_MIDI_VOLUME_DEFAULT;
#endif
	s_default_cfg = np2cfg;
	s_default_rate = np2cfg.samplingrate;
	s_defaults_taken = TRUE;
}

void np2a_ini_setdefault(void)
{
	pthread_mutex_lock(&s_defaults_lock);
	apply_and_snapshot_defaults();
	np2a_vsync_irq_end = s_default_irq_end;
	memcpy(np2a_external_rom, s_default_rom, sizeof(np2a_external_rom));
#if defined(NP2A_RS)
	rs_mp_requested = s_default_rs_cpus;
	rs_apic_requested = s_default_rs_apic;
	rs_nd2_requested = s_default_rs_nd2;
	rs_v2_requested = s_default_rs_v2;
	rs_stor_requested = s_default_rs_stor;
	rs_clip_requested = s_default_rs_clip;
	rs_joy_requested = s_default_rs_joy;
#endif
	pthread_mutex_unlock(&s_defaults_lock);
}

/* The caller holds s_defaults_lock. */
static void take_defaults(void)
{
	static NP2CFG saved;
	if (s_defaults_taken) {
		return;
	}
	saved = np2cfg;
	apply_and_snapshot_defaults();
	np2cfg = saved;
}

/* The entry p with its value pointer moved to the default's place. The
   caller holds s_defaults_lock while it uses out. */
static BRESULT default_item(const INITBL *p, INITBL *out)
{
	const char *v = (const char *)p->value;
	const char *base = (const char *)&np2cfg;

	take_defaults();
	*out = *p;
	for (UINT i = 0; i < NP2A_ROM_COUNT; ++i) {
		if (p->value == &np2a_external_rom[i]) {
			out->value = &s_default_rom[i];
			return SUCCESS;
		}
	}
	if (p->value == &np2a_vsync_irq_end) {
		out->value = &s_default_irq_end;
		return SUCCESS;
	}
#if defined(NP2A_RS)
	if (p->value == (void *)&rs_mp_requested) {
		out->value = &s_default_rs_cpus;
		return SUCCESS;
	}
	if (p->value == (void *)&rs_apic_requested) {
		out->value = &s_default_rs_apic;
		return SUCCESS;
	}
	if (p->value == (void *)&rs_v2_requested) {
		out->value = &s_default_rs_v2;
		return SUCCESS;
	}
	if (p->value == (void *)&rs_nd2_requested) {
		out->value = &s_default_rs_nd2;
		return SUCCESS;
	}
	if (p->value == (void *)&rs_clip_requested) {
		out->value = &s_default_rs_clip;
		return SUCCESS;
	}
	if (p->value == (void *)&rs_joy_requested) {
		out->value = &s_default_rs_joy;
		return SUCCESS;
	}
	if (p->value == (void *)&rs_stor_requested) {
		out->value = &s_default_rs_stor;
		return SUCCESS;
	}
#endif
	if (p->value == (void *)&np2a_sample_rate_setting) {
		out->value = &s_default_rate;
		return SUCCESS;
	}
	if ((v >= base) && (v < base + sizeof(np2cfg))) {
		out->value = (char *)&s_default_cfg + (v - base);
		return SUCCESS;
	}
	if ((v >= (const char *)&np2a_midicfg) && (v < (const char *)&np2a_midicfg + sizeof(np2a_midicfg))) {
		out->value = (char *)&s_default_midicfg + (v - (const char *)&np2a_midicfg);
		return SUCCESS;
	}
	return FAILURE;
}

BRESULT np2a_ini_default(const char *key, char *buf, size_t size)
{
	const INITBL *p;
	INITBL d;
	if ((key == NULL) || (buf == NULL) || (size == 0)) {
		return FAILURE;
	}
	p = find_item(s_items, NELEMENTS(s_items), key);
	if (p == NULL) {
		return FAILURE;
	}
	pthread_mutex_lock(&s_defaults_lock);
	if (default_item(p, &d) != SUCCESS) {
		pthread_mutex_unlock(&s_defaults_lock);
		return FAILURE;
	}
	format_value(&d, buf, size);
	pthread_mutex_unlock(&s_defaults_lock);
	return SUCCESS;
}

BRESULT np2a_ini_info(const char *key, NP2AINIINFO *info)
{
	const INITBL *p;
	UINT type;
	SINT64 lo;
	UINT64 hi;

	if ((key == NULL) || (info == NULL)) {
		return FAILURE;
	}
	p = find_item(s_items, NELEMENTS(s_items), key);
	if (p == NULL) {
		return FAILURE;
	}
	memset(info, 0, sizeof(*info));
	type = p->itemtype & INITYPE_MASK;
	item_range(p, &lo, &hi);
	switch (type) {
	case INITYPE_STR:
		info->info.kind = NP2A_SETTING_STRING;
		info->info.size = p->arg - 1;
		lo = 0;
		hi = 0;
		break;
	case INITYPE_BOOL:
	case INITYPE_BITMAP:
		info->info.kind = NP2A_SETTING_BOOL;
		info->info.size = 1;
		break;
	case INITYPE_ARGH8:
		info->info.kind = NP2A_SETTING_BYTES;
		info->info.size = p->arg;
		break;
	case INITYPE_SINT64:
		info->info.kind = NP2A_SETTING_SINT;
		info->info.size = 8;
		break;
	case INITYPE_HEX8:
	case INITYPE_HEX16:
	case INITYPE_HEX32:
		info->info.kind = NP2A_SETTING_HEX;
		info->info.size = (type == INITYPE_HEX8) ? 1 : (type == INITYPE_HEX16) ? 2 : 4;
		break;
	default:
		info->info.kind = NP2A_SETTING_UINT;
		info->info.size = (type == INITYPE_UINT8) ? 1 : (type == INITYPE_UINT16) ? 2 : 4;
		break;
	}
	info->info.minimum = lo;
	info->info.maximum = hi;
	info->info.apply = p->apply;
	info->info.flags = p->flags & (NP2A_SETTING_HIDDEN | NP2A_SETTING_PATH | NP2A_SETTING_GUEST_OWNED |
				       NP2A_SETTING_UNUSED_BY_CORE);
	info->hook = p->hook;
	info->in_np2cfg = (((const char *)p->value >= (const char *)&np2cfg) &&
			   ((const char *)p->value < (const char *)&np2cfg + sizeof(np2cfg))) ? TRUE : FALSE;
	return SUCCESS;
}

size_t np2a_ini_choices(const char *key, uint64_t *values, size_t capacity)
{
	const INITBL *p;
	size_t i;
	if (key == NULL) {
		return 0;
	}
	p = find_item(s_items, NELEMENTS(s_items), key);
	if ((p == NULL) || (p->choices == NULL)) {
		return 0;
	}
	for (i = 0; (i < p->choicecount) && (i < capacity) && (values != NULL); i++) {
		values[i] = p->choices[i];
	}
	return p->choicecount;
}

void np2a_ini_sanitize(void)
{
	UINT n, i;
	INITBL d;

	pthread_mutex_lock(&s_defaults_lock);
	for (n = 0; n < NELEMENTS(s_items); n++) {
		const INITBL *p = &s_items[n];
		const UINT type = p->itemtype & INITYPE_MASK;
		SINT64 lo;
		UINT64 hi;

		item_range(p, &lo, &hi);
		if (type == INITYPE_STR) {
			char *s = (char *)p->value;
			s[p->arg - 1] = '\0';
			if (p->flags & INIMETA_MODEL) {
				const char *name = model_name(s);
				if (name != NULL) {
					milstr_ncpy(s, name, (int)p->arg);
				} else if (default_item(p, &d) == SUCCESS) {
					milstr_ncpy(s, (const char *)d.value, (int)p->arg);
				}
			}
		} else if ((type == INITYPE_BOOL) || (type == INITYPE_BITMAP)) {
			/* parse_bool stores only 0 and 1 */
		} else if (type == INITYPE_ARGH8) {
			UINT8 *a = (UINT8 *)p->value;
			for (i = 0; i < p->arg; i++) {
				if ((lo > 0) && (a[i] < (UINT64)lo)) {
					a[i] = (UINT8)lo;
				} else if (a[i] > hi) {
					a[i] = (UINT8)hi;
				}
			}
		} else if (is_unsigned_type(type)) {
			UINT64 u = get_unsigned(p);
			if (!is_choice(p, u)) {
				if (default_item(p, &d) == SUCCESS) {
					put_unsigned(p, get_unsigned(&d));
				}
			} else if ((lo > 0) && (u < (UINT64)lo)) {
				put_unsigned(p, (UINT64)lo);
			} else if (u > hi) {
				put_unsigned(p, hi);
			}
		}
	}
	pthread_mutex_unlock(&s_defaults_lock);
}
