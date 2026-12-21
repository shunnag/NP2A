/*
 * NP2A port layer: CPU type presets.
 *
 * The CPU types of NP2kai for Windows' Configure dialog. The table and the
 * matching rules are transcribed from upstream's
 * windows/dialog/d_config.cpp (s_cputype, CConfigureDlg::SetCpuTypeIndex
 * and GetCpuTypeIndex) and the names from windows/resources/1252/np2.rc
 * (IDS_CPU_*). Those files carry no licence header of their own and are
 * covered by upstream's LICENSES/LICENSE.TXT (BSD 3-clause, the Neko Project
 * II developer team), quoted in THIRD-PARTY-NOTICES.md. The values are the
 * CPU_* macros of upstream's i386c/ia32/cpu.h, not copied numbers. The i286
 * core (NP2Core98) has no CPUID and therefore no presets.
 *
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 */

#define NP2A_PORT_SOURCE 1
#include <compiler.h>
#include <string.h>
#include "np2a_port.h"

#include <pccore.h>
#include <cpucore.h>

#if defined(CPUCORE_IA32)
#if defined(NP2A_RS)
#include "../rs/model.h"
#endif

typedef struct {
	const char *name;
	const char *vendor;
	BOOL amd;
	UINT32 family;
	UINT32 model;
	UINT32 stepping;
	UINT32 feature;
	UINT32 feature_ecx;
	UINT32 feature_ex;
	UINT32 feature_ex_ecx;
	UINT32 eflags_mask;
	const char *brandstring;
	UINT32 brandid;
} CPUPRESET;

#define PRESET(n, v, id) { \
	n, CPU_VENDOR_##v, IS_AMD_##v, \
	CPU_##id##_FAMILY, CPU_##id##_MODEL, CPU_##id##_STEPPING, \
	CPU_FEATURES_##id, CPU_FEATURES_ECX_##id, CPU_FEATURES_EX_##id, CPU_FEATURES_EX_ECX_##id, \
	CPU_EFLAGS_MASK_##id, CPU_BRAND_STRING_##id, CPU_BRAND_ID_##id }

#define IS_AMD_INTEL	FALSE
#define IS_AMD_AMD	TRUE

/* Keep upstream order, with the optional RS profile beside Intel's.
   The INI and saved settings identify a CPU by its fields, not this index. */
static const CPUPRESET s_presets[] = {
	PRESET("Intel 80386", INTEL, 80386),
	PRESET("Intel i486SX", INTEL, I486SX),
	PRESET("Intel i486DX", INTEL, I486DX),
	PRESET("Intel Pentium", INTEL, PENTIUM),
	PRESET("Intel MMX Pentium", INTEL, MMX_PENTIUM),
	PRESET("Intel Pentium Pro", INTEL, PENTIUM_PRO),
	PRESET("Intel Pentium II", INTEL, PENTIUM_II),
	PRESET("Intel Pentium III", INTEL, PENTIUM_III),
	PRESET("Intel Pentium M", INTEL, PENTIUM_M),
	PRESET("Intel Pentium 4", INTEL, PENTIUM_4),
	PRESET("Intel Core 2 Gen 1", INTEL, CORE_2_DUO),
	PRESET("Intel Core 2 Gen 2", INTEL, CORE_2_DUOW),
	PRESET("Intel Core i Gen 1", INTEL, CORE_I),
#if defined(NP2A_RS)
	{ RS_PRESET_NAME, CPU_VENDOR_INTEL, FALSE, RS_FAMILY, RS_MODEL, RS_STEPPING,
	  CPU_FEATURES_CORE_I & CPU_FEATURES_ALL, CPU_FEATURES_ECX_CORE_I & CPU_FEATURES_ECX_ALL,
	  0, 0, 0, RS_BRAND, 0 },
#endif
	PRESET("AMD K6-2", AMD, AMD_K6_2),
	PRESET("AMD K6-III", AMD, AMD_K6_III),
	PRESET("AMD K7 Athlon", AMD, AMD_K7_ATHLON),
	PRESET("AMD K7 Athlon XP", AMD, AMD_K7_ATHLON_XP),
	PRESET("AMD K8 Athlon 64", AMD, AMD_K8_ATHLON_64),
	PRESET("AMD K8 Athlon 64X2", AMD, AMD_K8_ATHLON_64X2),
	PRESET("AMD K10 Phenom", AMD, AMD_K10_PHENOM),
};

#undef PRESET
#undef IS_AMD_INTEL
#undef IS_AMD_AMD

/* The last preset: every feature the core has (all CPUID fields zero). */
#define NEKO_INDEX	NELEMENTS(s_presets)
static const char s_neko_name[] = "Neko Processor II";

size_t np2a_cpu_preset_count(void)
{
	return NELEMENTS(s_presets) + 1;
}

const char *np2a_cpu_preset_name(size_t index)
{
	if (index < NELEMENTS(s_presets)) {
		return s_presets[index].name;
	}
	return (index == NEKO_INDEX) ? s_neko_name : NULL;
}

/* A preset whose features this build of the core does not all have; the
   Windows dialog stops looking among that vendor's presets there. */
static BOOL preset_unsupported(const CPUPRESET *p)
{
	return ((CPU_FEATURES_ALL & p->feature) != p->feature) ||
		(p->amd && ((CPU_FEATURES_EX_ALL & p->feature_ex) != p->feature_ex));
}

static BOOL preset_matches(const CPUPRESET *p, const np2a_cpuid *v)
{
	return (v->family == p->family) &&
		(v->model == p->model) &&
		(v->stepping == p->stepping) &&
		((v->feature & CPU_FEATURES_ALL) == p->feature) &&
		((v->feature_ecx & CPU_FEATURES_ECX_ALL) == p->feature_ecx) &&
		((v->feature_ex & CPU_FEATURES_EX_ALL) == p->feature_ex) &&
		((v->feature_ex_ecx & CPU_FEATURES_EX_ECX_ALL) == p->feature_ex_ecx) &&
		(v->eflags_mask == p->eflags_mask);
}

np2a_result np2a_cpu_preset_cpuid(size_t index, np2a_cpuid *cpuid)
{
	const CPUPRESET *p;

	if (cpuid == NULL) {
		return NP2A_ERROR_INVALID_ARGUMENT;
	}
	memset(cpuid, 0, sizeof(*cpuid));
	if (index == NEKO_INDEX) {
		/* As np2a_cpu_preset_apply: everything zero, the ECX extended
		   features left as they are. */
		cpuid->keeps_feature_ex_ecx = true;
		return NP2A_OK;
	}
	if (index >= NELEMENTS(s_presets)) {
		return NP2A_ERROR_INVALID_ARGUMENT;
	}
	p = &s_presets[index];
	cpuid->family = p->family;
	cpuid->model = p->model;
	cpuid->stepping = p->stepping;
	cpuid->feature = p->feature;
	cpuid->feature_ecx = p->feature_ecx;
	cpuid->feature_ex = p->feature_ex;
	cpuid->feature_ex_ecx = p->feature_ex_ecx;
	cpuid->eflags_mask = p->eflags_mask;
	cpuid->brandid = p->brandid;
	return NP2A_OK;
}

int np2a_cpu_preset_match(const np2a_cpuid *v)
{
	size_t i = 0;

	if (v == NULL) {
		return -1;
	}

	/* GetCpuTypeIndex: Intel presets until one is unsupported, then AMD
	   presets likewise, then Neko Processor II. */
	while ((i < NELEMENTS(s_presets)) && !s_presets[i].amd) {
		if (preset_unsupported(&s_presets[i])) {
			break;
		}
		if (preset_matches(&s_presets[i], v)) {
			return (int)i;
		}
		i++;
	}
	while ((i < NELEMENTS(s_presets)) && !s_presets[i].amd) {
		i++;
	}
	while (i < NELEMENTS(s_presets)) {
		if (preset_unsupported(&s_presets[i])) {
			break;
		}
		if (preset_matches(&s_presets[i], v)) {
			return (int)i;
		}
		i++;
	}
	if ((v->family == 0) && (v->model == 0) && (v->stepping == 0) &&
	    (v->feature == 0) && (v->feature_ecx == 0) && (v->feature_ex == 0)) {
		return (int)NEKO_INDEX;
	}
	return -1;
}

int np2a_cpu_preset_current(void)
{
	np2a_cpuid v;

	memset(&v, 0, sizeof(v));
	v.family = np2cfg.cpu_family;
	v.model = np2cfg.cpu_model;
	v.stepping = np2cfg.cpu_stepping;
	v.feature = np2cfg.cpu_feature;
	v.feature_ecx = np2cfg.cpu_feature_ecx;
	v.feature_ex = np2cfg.cpu_feature_ex;
	v.feature_ex_ecx = np2cfg.cpu_feature_ex_ecx;
	v.eflags_mask = np2cfg.cpu_eflags_mask;
	v.brandid = np2cfg.cpu_brandid;
	return np2a_cpu_preset_match(&v);
}

np2a_result np2a_cpu_preset_apply(size_t index)
{
	const CPUPRESET *p;

	if (index == NEKO_INDEX) {
		/* SetCpuTypeIndex(255) leaves cpu_feature_ex_ecx as it is; the core
		   ignores it while the other fields are zero (pccore.c). */
		np2cfg.cpu_family = 0;
		np2cfg.cpu_model = 0;
		np2cfg.cpu_stepping = 0;
		np2cfg.cpu_feature = 0;
		np2cfg.cpu_feature_ecx = 0;
		np2cfg.cpu_feature_ex = 0;
		np2cfg.cpu_eflags_mask = 0;
		milstr_ncpy(np2cfg.cpu_vendor, CPU_VENDOR_NEKOPRO, sizeof(np2cfg.cpu_vendor));
		milstr_ncpy(np2cfg.cpu_brandstring, CPU_BRAND_STRING_NEKOPRO, sizeof(np2cfg.cpu_brandstring));
		np2cfg.cpu_brandid = 0;
		return NP2A_OK;
	}
	if (index >= NELEMENTS(s_presets)) {
		return NP2A_ERROR_INVALID_ARGUMENT;
	}
	p = &s_presets[index];
	np2cfg.cpu_family = p->family;
	np2cfg.cpu_model = p->model;
	np2cfg.cpu_stepping = p->stepping;
	np2cfg.cpu_feature = p->feature;
	np2cfg.cpu_feature_ecx = p->feature_ecx;
	np2cfg.cpu_feature_ex = p->feature_ex;
	np2cfg.cpu_feature_ex_ecx = p->feature_ex_ecx;
	np2cfg.cpu_eflags_mask = p->eflags_mask;
	milstr_ncpy(np2cfg.cpu_vendor, p->vendor, sizeof(np2cfg.cpu_vendor));
	milstr_ncpy(np2cfg.cpu_brandstring, p->brandstring, sizeof(np2cfg.cpu_brandstring));
	np2cfg.cpu_brandid = p->brandid;
	return NP2A_OK;
}

#else /* !CPUCORE_IA32 */

size_t np2a_cpu_preset_count(void)
{
	return 0;
}

const char *np2a_cpu_preset_name(size_t index)
{
	(void)index;
	return NULL;
}

np2a_result np2a_cpu_preset_cpuid(size_t index, np2a_cpuid *cpuid)
{
	(void)index;
	if (cpuid != NULL) {
		memset(cpuid, 0, sizeof(*cpuid));
	}
	return NP2A_ERROR_INVALID_ARGUMENT;
}

int np2a_cpu_preset_match(const np2a_cpuid *v)
{
	(void)v;
	return -1;
}

int np2a_cpu_preset_current(void)
{
	return -1;
}

np2a_result np2a_cpu_preset_apply(size_t index)
{
	(void)index;
	return NP2A_ERROR_INVALID_ARGUMENT;
}

#endif /* CPUCORE_IA32 */
