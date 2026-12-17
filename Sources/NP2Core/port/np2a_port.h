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

/** Messages np2a_port_msgbox() has posted so far (emulation thread). */
extern UINT32 np2a_msgbox_count;

/**
 * True from an exit() of upstream code until the machine is reset at the
 * end of the frame (np2a_port_exit). np2a_port_msgbox() drops messages
 * meanwhile: the guest runs on to the end of the frame and may repeat what
 * made the core give up many times.
 */
extern BOOL np2a_exit_pending;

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
/**
 * Registers the port's own sound streams with the core, once after each
 * restart of the core's stream (which empties its table of stream
 * callbacks); a no-op until the next restart. Call it after every core call
 * that restarts the stream and registers the core's sources again
 * (pccore_reset(), statsave_load_d()); np2a_sound_drain() also calls it, for
 * restarts the port does not see (a guest switching the sound board through
 * the NP2 system port).
 */
void np2a_sound_bind_host_streams(void);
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

/** What the facade runs after a setting changed (INITBL.hook). */
enum {
	NP2A_HOOK_NONE = 0,
	NP2A_HOOK_VOLUME,		/* FM, SSG, ADPCM, PCM, rhythm volumes */
	NP2A_HOOK_BEEP,			/* beeper volume */
	NP2A_HOOK_SND14,		/* PC-9801-14 volumes */
	NP2A_HOOK_LCD,			/* LCD palette */
	NP2A_HOOK_SKIPLINE,		/* skip-line palette */
	NP2A_HOOK_GRAPHICS,		/* redraw the graphics plane */
	NP2A_HOOK_OVERRANGE,	/* graphics wider than 80 columns */
	NP2A_HOOK_JOYKEY,		/* keyboard as joystick */
	NP2A_HOOK_XSHIFT,		/* SHIFT, CTRL, GRPH locks */
	NP2A_HOOK_DIPSW,		/* pending until reset */
	NP2A_HOOK_MEMSW			/* pending until reset */
};

/** A setting as the facade sees it (np2a_setting_info plus the hook). */
typedef struct {
	np2a_setting_info info;
	UINT hook;
	/** The value lives in np2cfg (not in np2a_sample_rate_setting). */
	BOOL in_np2cfg;
} NP2AINIINFO;

/** The settings table of the [NP2A] section of np2a.ini. */
size_t np2a_ini_count(void);
const char *np2a_ini_key(size_t index);
BRESULT np2a_ini_get(const char *key, char *buf, size_t size);
/** Parses and stores a value; FAILURE (nothing stored) if it is not valid. */
BRESULT np2a_ini_set(const char *key, const char *value);
BRESULT np2a_ini_info(const char *key, NP2AINIINFO *info);
/** Writes the default value as np2a_ini_get() formats it. */
BRESULT np2a_ini_default(const char *key, char *buf, size_t size);
size_t np2a_ini_choices(const char *key, uint64_t *values, size_t capacity);
/**
 * Takes the defaults from np2cfg; call right after pccore_setdefault().
 * Without a call the defaults are taken at their first use.
 */
/** pccore_setdefault() and a snapshot of its result for np2a_ini_default(). */
void np2a_ini_setdefault(void);
/**
 * Brings values read from np2a.ini into their ranges: numbers are clamped,
 * a value that is not one of a setting's choices and an unknown pc_model
 * become the default.
 */
void np2a_ini_sanitize(void);

/* ---- np2a_cpu_presets.c ---- */

/* (np2a_cpu_preset_* from NP2A.h) */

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
