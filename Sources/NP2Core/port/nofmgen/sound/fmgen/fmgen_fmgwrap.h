/*
 * NP2A port layer: stand-in for upstream sound/fmgen/fmgen_fmgwrap.h in
 * builds without fmgen (NP2A_FMGEN=0).
 *
 * Package.swift puts this directory ahead of the upstream tree only in those
 * builds, so that upstream sound/opna.c, which is compiled with
 * SUPPORT_FMGEN (see Package.swift), includes no fmgen code. It declares the
 * part of the fmgen wrapper API that the core calls; np2a_nofmgen.c defines
 * it as no-ops. The core never calls it as long as np2cfg.usefmgen is 0,
 * which the facade enforces.
 *
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 */

#ifndef NP2A_NOFMGEN_FMGWRAP_H
#define NP2A_NOFMGEN_FMGWRAP_H

#include <compiler.h>

#if !defined(NP2A_WITHOUT_FMGEN)
#error "port/nofmgen is only for builds without fmgen (NP2A_FMGEN=0)"
#endif

#ifdef __cplusplus
extern "C" {
#endif

extern int fmgen_opnadata_size;

void *OPNA_Construct(void);
void OPNA_Destruct(void *opna);
bool OPNA_Init(void *opna, unsigned int clock, unsigned int rate, bool interpolation, const char *path);
bool OPNA_LoadRhythmSample(void *opna, const char *path);
void OPNA_SetVolumeFM(void *opna, int db);
void OPNA_SetVolumePSG(void *opna, int db);
void OPNA_SetVolumeADPCM(void *opna, int db);
void OPNA_SetVolumeRhythmTotal(void *opna, int db);
void OPNA_Reset(void *opna);
void OPNA_SetReg(void *opna, unsigned int addr, unsigned int data);
void OPNA_Mix(void *opna, SINT32 *buffer, int nsamples);
void OPNA_DataSave(void *opna, void *data);
void OPNA_DataLoad(void *opna, void *data);

#ifdef __cplusplus
}
#endif

#endif /* NP2A_NOFMGEN_FMGWRAP_H */
