/*
 * NP2A port layer: declarations shared between the port's own source files.
 * Not part of the core contract and not visible to Swift.
 *
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 */

#ifndef NP2A_PORT_INTERNAL_H
#define NP2A_PORT_INTERNAL_H

#include <compiler.h>
#include "NP2A.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- np2a_facade.c ---- */

/** True while the core is initialised. */
extern BOOL np2a_initialized;

/** Delivers a message to the callback or the message queue. */
void np2a_post_message(np2a_message_level level, const char *title, const char *text);

/** Writes base directory + name into path (the ROM directory is file_getcd). */
void np2a_base_path(const char *name, char *path, size_t size);

/**
 * The SampleHz setting (np2a.ini and np2a_setting_set), which np2a_reset()
 * applies to np2cfg.samplingrate. Always one of the rates sound_create()
 * accepts once the core is initialised.
 */
extern UINT32 np2a_sample_rate_setting;

/* ---- np2a_clock.c: host time inputs (tick, calendar) ---- */

/** Configures the clock source. deterministic: derive from emulated time. */
void np2a_clock_init(BOOL deterministic);
/** Called at the start of each frame with the emulated clocks run so far. */
void np2a_clock_frame_begin(void);
/** Called after each frame; returns the CPU clocks the frame took. */
UINT32 np2a_clock_frame_end(void);
/** Emulated time in milliseconds since initialisation. */
UINT64 np2a_clock_emulated_ms(void);
/** Emulated time in nanoseconds since initialisation, at a frame boundary. */
UINT64 np2a_clock_emulated_ns(void);

/* ---- np2a_scrnmng.c ---- */

void np2a_scrn_init(void);
void np2a_scrn_term(void);
/** Current frame; clears the dirty/size flags. */
void np2a_scrn_get(np2a_framebuffer *fb);

/* ---- np2a_soundmng.c ---- */

void np2a_sound_init(void);
void np2a_sound_term(void);
/** Moves the audio of 'clocks' emulated CPU clocks from the core to the queue. */
void np2a_sound_drain(UINT32 clocks);
UINT np2a_sound_rate(void);
size_t np2a_sound_pull(int16_t *dst, size_t frames) NP2A_NONBLOCKING;
size_t np2a_sound_available(void) NP2A_NONBLOCKING;
size_t np2a_sound_capacity(void);
/**
 * Drops every frame queued so far (emulation thread). The consumer skips
 * them at its next pull, so the audio thread never sees a partial flush.
 */
void np2a_sound_discard(void);

/* ---- np2a_sysmng.c ---- */

/** Ages the drive-access indicators by one frame. */
void np2a_sysmng_frame(void);
UINT32 np2a_sysmng_drive_status(void);
void np2a_sysmng_reset(void);

/* ---- np2a_input.c ---- */

void np2a_input_init(void);
void np2a_input_term(void);
/** Applies queued input events to the core (emulation thread). */
void np2a_input_apply(void);

/* ---- np2a_ini.c ---- */

/** The settings table of the [NP2A] section of np2a.ini. */
size_t np2a_ini_count(void);
const char *np2a_ini_key(size_t index);
BRESULT np2a_ini_get(const char *key, char *buf, size_t size);
BRESULT np2a_ini_set(const char *key, const char *value);

/* ---- np2a_fontmng.c ---- */

/* (fontmng_* from fontmng.h) */

/* ---- np2a_fmgen.cpp ---- */

#if !defined(NP2A_WITHOUT_FMGEN)
/**
 * Moves an fmgen OPNA chip that synthesises at another output rate (one
 * just restored from a state file, before any frame runs) to rate; clock is
 * its clock as OPNA_Init() was given it. Returns TRUE if the rate changed.
 */
BOOL np2a_fmgen_follow_rate(void *chip, UINT clock, UINT rate);
#endif

/* ---- np2a_nofmgen.c ---- */

#if defined(NP2A_WITHOUT_FMGEN)
/**
 * Set by the fmgen stand-in when a state file being loaded holds fmgen chip
 * data, that is, when it was saved by a build that used fmgen. The facade
 * clears it before a load.
 */
extern int np2a_nofmgen_state_seen;
#endif

#ifdef __cplusplus
}
#endif

#endif /* NP2A_PORT_INTERNAL_H */
