/*
 * NP2A port layer: no-op fmgen wrapper API for builds without fmgen
 * (NP2A_FMGEN=0). See port/nofmgen/sound/fmgen/fmgen_fmgwrap.h.
 *
 * With np2cfg.usefmgen forced to 0 (np2a_facade.c), upstream never sets
 * enable_fmgen and so never calls these; they exist so that the core links
 * without the fmgen sources, and they are safe if they are called anyway.
 *
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 */

#define NP2A_PORT_SOURCE 1
#include <compiler.h>

#if defined(NP2A_WITHOUT_FMGEN)

#include <sound/fmgen/fmgen_fmgwrap.h>

/* No fmgen chip state is ever written to or read from state files. */
int fmgen_opnadata_size = 0;

void *OPNA_Construct(void)
{
	return NULL;
}

void OPNA_Destruct(void *opna)
{
	(void)opna;
}

bool OPNA_Init(void *opna, unsigned int clock, unsigned int rate, bool interpolation, const char *path)
{
	(void)opna;
	(void)clock;
	(void)rate;
	(void)interpolation;
	(void)path;
	return false;
}

bool OPNA_LoadRhythmSample(void *opna, const char *path)
{
	(void)opna;
	(void)path;
	return false;
}

void OPNA_SetVolumeFM(void *opna, int db)
{
	(void)opna;
	(void)db;
}

void OPNA_SetVolumePSG(void *opna, int db)
{
	(void)opna;
	(void)db;
}

void OPNA_SetVolumeADPCM(void *opna, int db)
{
	(void)opna;
	(void)db;
}

void OPNA_SetVolumeRhythmTotal(void *opna, int db)
{
	(void)opna;
	(void)db;
}

void OPNA_Reset(void *opna)
{
	(void)opna;
}

void OPNA_SetReg(void *opna, unsigned int addr, unsigned int data)
{
	(void)opna;
	(void)addr;
	(void)data;
}

void OPNA_Mix(void *opna, SINT32 *buffer, int nsamples)
{
	/* Adds nothing to the mix. */
	(void)opna;
	(void)buffer;
	(void)nsamples;
}

void OPNA_DataSave(void *opna, void *data)
{
	(void)opna;
	(void)data;
}

void OPNA_DataLoad(void *opna, void *data)
{
	(void)opna;
	(void)data;
}

#else

/* fmgen is compiled (NP2A_FMGEN unset or 1): nothing to provide here. */
typedef int np2a_nofmgen_unused;

#endif /* NP2A_WITHOUT_FMGEN */
