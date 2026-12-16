/*
 * NP2A port layer: settings file.
 *
 * np2a.ini in the base directory is a classic INI file. Section [NP2A] holds
 * the core settings (np2cfg) listed in s_items below; other sections (e.g.
 * the window accelerator's) are kept as they are when the file is rewritten.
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
#include <stdarg.h>
#include <inttypes.h>
#include <stdio.h>
#include <strings.h>

#include <dosio.h>
#include <pccore.h>
#include <np2.h>
#include <ini.h>

#if !defined(SUPPORT_IDEIO) || !defined(SUPPORT_SCSI) || !defined(SUPPORT_LARGE_MEMORY) || \
	!defined(SUPPORT_WAB) || !defined(SUPPORT_CL_GD5430) || !defined(SUPPORT_PCI) || \
	!defined(SUPPORT_GPIB) || !defined(SUPPORT_VGA_MODEX) || \
	!defined(SUPPORT_SMPU98) || !defined(SUPPORT_FAST_MEMORYCHECK) || !defined(SUPPORT_GAMEPORT) || \
	!defined(SUPPORT_HOSTDRV) || !defined(SUPPORT_STATSAVE)
#error "np2a_ini.c: the settings table assumes the feature set of Package.swift"
#endif

#define NP2A_INI_SECTION	"NP2A"
#define NP2A_INI_FILE		"np2a.ini"

/*
 * Table entries. The _Generic selections make a type mismatch between an
 * entry and its np2cfg field a compile error instead of a memory overwrite.
 */
#define V(lv, T)	_Generic(&(lv), T *: (void *)&(lv))
#define A(arr, T)	_Generic((arr), T *: (void *)(arr))
#define STR(key, arr)			{key, INITYPE_STR, A(arr, char), sizeof(arr)}
#define ARGH8(key, arr)			{key, INITYPE_ARGH8, A(arr, UINT8), NELEMENTS(arr)}
#define U8(key, type, lv, arg)		{key, type, V(lv, UINT8), arg}
#define U16(key, type, lv, arg)		{key, type, V(lv, UINT16), arg}
#define U32(key, type, lv, arg)		{key, type, V(lv, UINT32), arg}
#define S64(key, type, lv, arg)		{key, type, V(lv, SINT64), arg}

static const INITBL s_items[] = {
	STR("pc_model", np2cfg.model),
	U32("clk_base", INITYPE_UINT32, np2cfg.baseclock, 0),
	U32("clk_mult", INITYPE_UINT32, np2cfg.multiple, 0),
	ARGH8("DIPswtch", np2cfg.dipsw),
	ARGH8("MEMswtch", np2cfg.memsw),
	U16("ExMemory", INITYPE_UINT16, np2cfg.EXTMEM, 0),
	U8("ITF_WORK", INITYPE_BOOL, np2cfg.ITF_WORK, 0),
	U8("USERAM_D", INITYPE_BOOL, np2cfg.useram_d, 0),
	U32("CPUSPEED", INITYPE_UINT32, np2cfg.emuspeed, 0),
	U8("FPU_TYPE", INITYPE_UINT8, np2cfg.fpu_type, 0),
	STR("cpu_vend", np2cfg.cpu_vendor_o),
	U32("cpu_fami", INITYPE_UINT32, np2cfg.cpu_family, 0),
	U32("cpu_mode", INITYPE_UINT32, np2cfg.cpu_model, 0),
	U32("cpu_step", INITYPE_UINT32, np2cfg.cpu_stepping, 0),
	U32("cpu_feat", INITYPE_HEX32, np2cfg.cpu_feature, 0),
	U32("cpu_f_ex", INITYPE_HEX32, np2cfg.cpu_feature_ex, 0),
	STR("cpu_bran", np2cfg.cpu_brandstring_o),
	U32("cpu_brid", INITYPE_HEX32, np2cfg.cpu_brandid, 0),
	U32("cpu_fecx", INITYPE_HEX32, np2cfg.cpu_feature_ecx, 0),
	U32("cpu_eflg", INITYPE_HEX32, np2cfg.cpu_eflags_mask, 0),
	U8("CONSTTSC", INITYPE_BOOL, np2cfg.consttsc, 0),
	U8("TIMERFIX", INITYPE_BOOL, np2cfg.timerfix, 0),
	U8("WINNTFIX", INITYPE_BOOL, np2cfg.winntfix, 0),
	U16("SYSIOMSK", INITYPE_HEX16, np2cfg.sysiomsk, 0),
	U8("MEMCHKMX", INITYPE_UINT8, np2cfg.memchkmx, 0),
	U8("memckspd", INITYPE_UINT8, np2cfg.memcheckspeed, 0),
	U8("USEMOVCS", INITYPE_BOOL, np2cfg.allowMOVCS, 0),
	U8("USETHOOK", INITYPE_BOOL, np2cfg.usetexthook, 0),

	STR("biospath", np2cfg.biospath),
	STR("fontfile", np2cfg.fontfile),
	STR("fontface", np2cfg.fontface),

	STR("HDD1FILE", np2cfg.sasihdd[0]),
	STR("HDD2FILE", np2cfg.sasihdd[1]),
	STR("HDD3FILE", np2cfg.sasihdd[2]),
	STR("HDD4FILE", np2cfg.sasihdd[3]),
	U8("IDE1TYPE", INITYPE_UINT8, np2cfg.idetype[0], 0),
	U8("IDE2TYPE", INITYPE_UINT8, np2cfg.idetype[1], 0),
	U8("IDE3TYPE", INITYPE_UINT8, np2cfg.idetype[2], 0),
	U8("IDE4TYPE", INITYPE_UINT8, np2cfg.idetype[3], 0),
	U8("IDE_BIOS", INITYPE_BOOL, np2cfg.idebios, 0),
	U8("AIDEBIOS", INITYPE_BOOL, np2cfg.autoidebios, 0),
	U8("IDEBADDR", INITYPE_HEX8, np2cfg.idebaddr, 0),
	U32("IDERWAIT", INITYPE_UINT32, np2cfg.iderwait, 0),
	U32("IDEWWAIT", INITYPE_UINT32, np2cfg.idewwait, 0),
	U32("IDEMWAIT", INITYPE_UINT32, np2cfg.idemwait, 0),
	STR("SCSIHDD0", np2cfg.scsihdd[0]),
	STR("SCSIHDD1", np2cfg.scsihdd[1]),
	STR("SCSIHDD2", np2cfg.scsihdd[2]),
	STR("SCSIHDD3", np2cfg.scsihdd[3]),
	U8("RASCSI92", INITYPE_BOOL, np2cfg.rascsi92, 0),

	U8("USE144FD", INITYPE_BOOL, np2cfg.usefd144, 0),
	U8("FDDRIVE1", INITYPE_BITMAP, np2cfg.fddequip, 0),
	U8("FDDRIVE2", INITYPE_BITMAP, np2cfg.fddequip, 1),
	U8("FDDRIVE3", INITYPE_BITMAP, np2cfg.fddequip, 2),
	U8("FDDRIVE4", INITYPE_BITMAP, np2cfg.fddequip, 3),
	U8("Seek_Snd", INITYPE_BOOL, np2cfg.MOTOR, 0),
	U8("Seek_Vol", INITYPE_UINT8 | INIFLAG_MAX, np2cfg.MOTORVOL, 100),

	U8("use_hdrv", INITYPE_BOOL, np2cfg.hdrvenable, 0),
	STR("hdrvroot", np2cfg.hdrvroot),
	U8("hdrv_acc", INITYPE_UINT8, np2cfg.hdrvacc, 0),

	/* Applied to np2cfg.samplingrate at np2a_reset() (np2a_facade.c). */
	U32("SampleHz", INITYPE_UINT32, np2a_sample_rate_setting, 0),
	U16("Latencys", INITYPE_UINT16, np2cfg.delayms, 0),
	U8("SNDboard", INITYPE_HEX8, np2cfg.SOUND_SW, 0),
	U8("BEEP_vol", INITYPE_UINT8 | INIFLAG_AND, np2cfg.BEEP_VOL, 3),
	U8("xspeaker", INITYPE_BOOL, np2cfg.snd_x, 0),
	U8("SBEEPLEN", INITYPE_UINT8, np2cfg.sbeeplen, 0),
	U8("SBEEPADJ", INITYPE_BOOL, np2cfg.sbeepadj, 0),
	U8("NBEEPOFS", INITYPE_BOOL, np2cfg.nbeepofs, 0),
	ARGH8("SND14vol", np2cfg.vol14),
	U8("opt26BRD", INITYPE_HEX8, np2cfg.snd26opt, 0),
	U8("opt86BRD", INITYPE_HEX8, np2cfg.snd86opt, 0),
	U8("optSPBRD", INITYPE_HEX8, np2cfg.spbopt, 0),
	U8("optSPBVR", INITYPE_HEX8, np2cfg.spb_vrc, 0),
	U8("optSPBVL", INITYPE_UINT8 | INIFLAG_MAX, np2cfg.spb_vrl, 24),
	U8("optSPB_X", INITYPE_BOOL, np2cfg.spb_x, 0),
	U8("USEMPU98", INITYPE_BOOL, np2cfg.mpuenable, 0),
	U8("optMPU98", INITYPE_HEX8, np2cfg.mpuopt, 0),
	U8("optMPUAT", INITYPE_BOOL, np2cfg.mpu_at, 0),
	U8("USE_SMPU", INITYPE_BOOL, np2cfg.smpuenable, 0),
	U8("opt_SMPU", INITYPE_HEX8, np2cfg.smpuopt, 0),
	U8("SMPUMUTB", INITYPE_BOOL, np2cfg.smpumuteB, 0),
	U16("opt118io", INITYPE_HEX16, np2cfg.snd118io, 0),
	U8("opt118id", INITYPE_HEX8, np2cfg.snd118id, 0),
	U8("opt118dm", INITYPE_UINT8, np2cfg.snd118dma, 0),
	U8("opt118if", INITYPE_UINT8, np2cfg.snd118irqf, 0),
	U8("opt118ip", INITYPE_UINT8, np2cfg.snd118irqp, 0),
	U8("opt118im", INITYPE_UINT8, np2cfg.snd118irqm, 0),
	U8("opt118ro", INITYPE_UINT8, np2cfg.snd118rom, 0),
	U8("optwssid", INITYPE_HEX8, np2cfg.sndwssid, 0),
	U8("optwssdm", INITYPE_UINT8, np2cfg.sndwssdma, 0),
	U8("optwssip", INITYPE_UINT8, np2cfg.sndwssirq, 0),
	U16("optwsio", INITYPE_HEX16, np2cfg.sndwsio, 0),
	U8("optwsdm", INITYPE_UINT8, np2cfg.sndwsdma, 0),
	U8("optwsirq", INITYPE_UINT8, np2cfg.sndwsirq, 0),
	U8("optwspnp", INITYPE_BOOL, np2cfg.sndwspnp, 0),
	U8("optwspcm", INITYPE_BOOL, np2cfg.sndwspcm, 0),
#if defined(SUPPORT_SOUND_SB16)
	/* Absent from builds without the Sound Blaster 16 (NP2A_SB16=0). */
	U8("optsb16p", INITYPE_HEX8, np2cfg.sndsb16io, 0),
	U8("optsb16d", INITYPE_UINT8, np2cfg.sndsb16dma, 0),
	U8("optsb16i", INITYPE_UINT8, np2cfg.sndsb16irq, 0),
	U8("optsb16A", INITYPE_BOOL, np2cfg.sndsb16at, 0),
#endif
	U8("volume_F", INITYPE_UINT8 | INIFLAG_MAX, np2cfg.vol_fm, 128),
	U8("volume_S", INITYPE_UINT8 | INIFLAG_MAX, np2cfg.vol_ssg, 128),
	U8("volume_A", INITYPE_UINT8 | INIFLAG_MAX, np2cfg.vol_adpcm, 128),
	U8("volume_P", INITYPE_UINT8 | INIFLAG_MAX, np2cfg.vol_pcm, 128),
	U8("volume_R", INITYPE_UINT8 | INIFLAG_MAX, np2cfg.vol_rhythm, 128),
	U8("DAVOLUME", INITYPE_UINT8 | INIFLAG_MAX, np2cfg.davolume, 128),
#if defined(SUPPORT_FMGEN) && !defined(NP2A_WITHOUT_FMGEN)
	U8("USEFMGEN", INITYPE_BOOL, np2cfg.usefmgen, 0),
#endif
	U8("GAMEPORT", INITYPE_BOOL, np2cfg.gameport, 0),
	U8("ANLG_JOY", INITYPE_BOOL, np2cfg.analogjoy, 0),

	U8("btnRAPID", INITYPE_BOOL, np2cfg.BTN_RAPID, 0),
	U8("btn_MODE", INITYPE_BOOL, np2cfg.BTN_MODE, 0),
	U8("MS_RAPID", INITYPE_BOOL, np2cfg.MOUSERAPID, 0),
	U8("SLOWMOUS", INITYPE_BOOL, np2cfg.slowmous, 0),
	U8("keyrepeat_enable", INITYPE_BOOL, np2cfg.keyrepeat_enable, 0),
	U16("keyrepeat_delay", INITYPE_UINT16, np2cfg.keyrepeat_delay, 0),
	U16("keyrepeat_interval", INITYPE_UINT16, np2cfg.keyrepeat_interval, 0),

	ARGH8("VRAMwait", np2cfg.wait),
	U8("DispSync", INITYPE_BOOL, np2cfg.DISPSYNC, 0),
	U8("Real_Pal", INITYPE_BOOL, np2cfg.RASTER, 0),
	U8("RPal_tim", INITYPE_UINT8 | INIFLAG_MAX, np2cfg.realpal, 64),
	U8("uPD72020", INITYPE_BOOL, np2cfg.uPD72020, 0),
	U8("GRCG_EGC", INITYPE_UINT8 | INIFLAG_AND, np2cfg.grcg, 3),
	U8("color16b", INITYPE_BOOL, np2cfg.color16, 0),
	U8("skipline", INITYPE_BOOL, np2cfg.skipline, 0),
	U16("skplight", INITYPE_UINT16, np2cfg.skiplight, 0),
	U8("LCD_MODE", INITYPE_UINT8 | INIFLAG_AND, np2cfg.LCD_MODE, 3),
	U32("BG_COLOR", INITYPE_HEX32 | INIFLAG_AND, np2cfg.BG_COLOR, 0xffffff),
	U32("FG_COLOR", INITYPE_HEX32 | INIFLAG_AND, np2cfg.FG_COLOR, 0xffffff),
	U8("WAB_ANSW", INITYPE_UINT8, np2cfg.wabasw, 0),
	U8("USE_CLGD", INITYPE_BOOL, np2cfg.usegd5430, 0),
	U16("CLGDTYPE", INITYPE_HEX16, np2cfg.gd5430type, 0),
	U8("CLGDFCUR", INITYPE_BOOL, np2cfg.gd5430fakecur, 0),
	U8("GDMELOFS", INITYPE_UINT8, np2cfg.gd5430melofs, 0),
	U8("GANBBSEX", INITYPE_BOOL, np2cfg.ga98nb_bigscrn_ex, 0),
	U8("USEMODEX", INITYPE_BOOL, np2cfg.usemodex, 0),

	U8("pc9861_e", INITYPE_BOOL, np2cfg.pc9861enable, 0),
	ARGH8("pc9861_s", np2cfg.pc9861sw),
	ARGH8("pc9861_j", np2cfg.pc9861jmp),
	U8("USE_GPIB", INITYPE_BOOL, np2cfg.usegpib, 0),
	U8("GPIB_IRQ", INITYPE_UINT8, np2cfg.gpibirq, 0),
	U8("GPIBMODE", INITYPE_UINT8, np2cfg.gpibmode, 0),
	U8("GPIBADDR", INITYPE_UINT8, np2cfg.gpibaddr, 0),
	U8("GPIBEXIO", INITYPE_UINT8, np2cfg.gpibexio, 0),
	U8("USE98PCI", INITYPE_BOOL, np2cfg.usepci, 0),
	U8("PCI_PCMC", INITYPE_UINT8, np2cfg.pci_pcmc, 0),
	U8("P_BIOS32", INITYPE_BOOL, np2cfg.pci_bios32, 0),

	U8("calendar", INITYPE_BOOL, np2cfg.calendar, 0),
	S64("CAL_VOFS", INITYPE_SINT64, np2cfg.cal_vofs, 0),
	U8("STATSAVE", INITYPE_BOOL, np2cfg.statsave, 0),
};

#undef V
#undef A
#undef STR
#undef ARGH8
#undef U8
#undef U16
#undef U32
#undef S64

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

BRESULT np2a_ini_set(const char *key, const char *value)
{
	const INITBL *p;
	char work[MAX_PATH * 2];
	if ((key == NULL) || (value == NULL)) {
		return FAILURE;
	}
	p = find_item(s_items, NELEMENTS(s_items), key);
	if (p == NULL) {
		return FAILURE;
	}
	milstr_ncpy(work, value, sizeof(work));
	if ((p->itemtype & INITYPE_MASK) == INITYPE_STR) {
		return parse_value(p, value);
	}
	return parse_value(p, trim(work));
}
