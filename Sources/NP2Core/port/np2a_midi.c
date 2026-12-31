/*
 * NP2A port layer: MIDI output through NeiroKit's NeiroCore, a SoundFont
 * synthesizer (Vendor/NeiroKit). Compiled in every build; without
 * NP2A_MIDI (NP2A_MIDI=0 builds) every entry point is a stub and every port
 * keeps the "no device" handle.
 *
 * One unit per MIDI port: the MPU-PC98II, S-MPU port A and S-MPU port B.
 * Each unit is one static COMMNG handle, one synthesizer (while connected and
 * a SoundFont is loaded) and one entry in the core's table of stream
 * callbacks. The handles are never freed: commng_destroy() only calls
 * release, so the many creates and destroys of the boards (resets, state
 * loads, the lazy creates in their I/O handlers) cannot leak or leave a
 * stream callback pointing at freed memory.
 *
 * A unit is connected when its board was enabled at the last reset or state
 * load (mpu98.enable, smpu98.enable; never np2cfg) and a SoundFont is chosen
 * (sf2_file is not empty), whether or not the file could be opened. Its
 * stream is registered when its board is enabled, SoundFont or not, so that
 * choosing or removing a SoundFont while the machine runs needs no
 * registration. Everything here runs on the emulation thread, except
 * np2a_midi_soundfont_open() and np2a_midi_soundfont_close(), which touch no
 * static data.
 *
 * State files: each connected unit's section (COMMSG_GETFLAG, SETFLAG)
 * holds NeiroKit's snapshot of its synthesizer (programs, controllers,
 * modes, parser state; no sounding voices) and the keys sounding, which the
 * port keeps itself from the bytes the unit took, because a snapshot holds
 * no voices: after a load they are struck again, so a held chord goes on.
 *
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 */

#define NP2A_PORT_SOURCE 1
#include <compiler.h>
#include "np2a_port.h"

#include <commng.h>

NP2AMIDICFG np2a_midicfg;

#if defined(NP2A_MIDI)

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <pccore.h>
#include <sound/sound.h>
#include <cbus/mpu98ii.h>
#include <cbus/smpu98.h>

#include <NeiroCore.h>

/* Each emulated UART sends a byte stream on the emulation thread.
   NeiroKit 0.51 adds the GM2 profile and preserves it in snapshots. */
#if !defined(NEIRO_VERSION_MAJOR) || !defined(NEIRO_VERSION_MINOR) || !defined(NEIRO_VERSION_PATCH) || \
    ((NEIRO_VERSION_MAJOR == 0) && (NEIRO_VERSION_MINOR < 51))
#error "np2a_midi.c needs NeiroKit 0.51.0 or later (Vendor/NeiroKit)"
#endif

#define NP2A_STRINGIFY_IMPL(x) #x
#define NP2A_STRINGIFY(x) NP2A_STRINGIFY_IMPL(x)
const char *np2a_neirokit_version(void)
{
	return NP2A_STRINGIFY(NEIRO_VERSION_MAJOR) "." NP2A_STRINGIFY(NEIRO_VERSION_MINOR)
	       "." NP2A_STRINGIFY(NEIRO_VERSION_PATCH);
}

/* The module settings (mpu98mod, smpuAmod, smpuBmod) are NeiroKit's profile
   numbers, which NeiroKit keeps stable (new ones are appended); a reordered
   NeiroProfile must not change what a saved value means. */
_Static_assert((NEIRO_AUTO == 0) && (NEIRO_GM == 1) && (NEIRO_SC55 == 2) && (NEIRO_SC55_MAP == 3) &&
	       (NEIRO_SC88 == 4) && (NEIRO_SC88_PRO == 5) && (NEIRO_XG == 6) && (NEIRO_MT32 == 7) &&
	       (NEIRO_XG_LITE == 8) && (NEIRO_XG_LITE_EXTENDED == 9) && (NEIRO_GM2 == 10),
	       "np2a_midi.c: the module settings are NeiroProfile values");

#define NP2A_MIDI_UNITS		3
/* NeiroKit's reference gain at the centre of the mixer slider. */
#define NP2A_MIDI_BASE_GAIN	0.5f

/* ---- the keys a port sounds --------------------------------------------- */

/* Bytes after F0h kept of a SysEx message: enough to tell the mode
   messages (GM System On, GS reset, XG System On, MT-32 reset). */
#define MIDI_SYSEX_KEEP		8

/*
 * What the unit's port took, followed as NeiroKit's parser follows it
 * (NeiroEngine/MIDI.swift: a status byte F0h-F7h ends running status, F7h ends a
 * SysEx message): the keys sounding on each channel, so that a state load
 * can strike them again. Bytes only, the same in every build: it is part of
 * the state file.
 */
typedef struct {
	UINT8 running;		/* running status (80h-EFh), 0 none */
	UINT8 pending;		/* the first data byte of a two-byte message came */
	UINT8 first;		/* ... and is this */
	UINT8 sysex;		/* inside a SysEx message */
	UINT8 sysexlen;		/* its bytes after F0h, counted up to 255 */
	UINT8 sysexbuf[MIDI_SYSEX_KEEP];
	UINT8 sustain[16];	/* the channel's hold pedal (CC64) is down */
	/* 0: the key is not sounding; else bits 0-6 its note-on velocity and
	   bit 7 set once its note off came while the hold pedal was down. */
	UINT8 key[16][128];
} MIDIKEYS;

/* What became of the state the unit last loaded (np2a_debug_midi_state). */
enum {
	MIDIRESTORE_NONE = 0,
	MIDIRESTORE_SAME = 1,		/* restored, with the SoundFont it was saved with */
	MIDIRESTORE_OTHER = 2,		/* restored, with another SoundFont */
	MIDIRESTORE_PENDING = 3,	/* kept until the port has a synthesizer */
	MIDIRESTORE_REJECTED = 4	/* a section the port cannot read: not restored */
};

/*
 * A unit's section in a state file (COMMSG_GETFLAG, SETFLAG), followed by
 * the snapshot of its synthesizer (neiro_synth_snapshot, its own versioned,
 * variable-size format). Host byte order, as every
 * section of NP2kai's state files. The SoundFont is named by its title,
 * preset count and size only: no path or file name goes into a state.
 */
#define NP2A_MIDI_STATE_VERSION	1
#define NP2A_MIDI_STATE_MAGIC	0x4d413250	/* "P2AM" */
#define NP2A_MIDI_STATE_LIMIT	(4u << 20)	/* the snapshot sizes SETFLAG takes */

typedef struct {
	_COMFLAG flag;		/* size (all of it), COMSIG_MIDI, NP2A_MIDI_STATE_VERSION, 0 */
	UINT32 magic;		/* NP2A_MIDI_STATE_MAGIC */
	UINT32 snapshot;	/* bytes of the snapshot that follows */
	UINT32 presets;		/* the SoundFont the state was saved with: presets, */
	UINT32 reserved;
	UINT64 filesize;	/* size in bytes */
	char name[64];		/* and title */
	MIDIKEYS keys;
} MIDISTATE;

/* NP2kai for Windows' block (COMSIG_MIDI, 528 bytes, checked by size and
   signature in cmmidi.cpp) can never be taken for this one, nor this one
   for that. */
_Static_assert(sizeof(MIDISTATE) > 528, "np2a_midi.c: the state section must differ from Windows' in size");

typedef struct {
	_COMMNG com;		/* first: the core casts COMMNG to this */
	UINT8 index;		/* 0 MPU-PC98II, 1 S-MPU port A, 2 S-MPU port B */
	NeiroSynth *synth;	/* NULL: not connected, or connected but silent */
	UINT8 profile;		/* the NeiroProfile the synth was last configured with */
	/* np2a_midi_bind_streams() put the unit into the core's table since the
	   stream last restarted. Only observed (liveness, debug); it guards
	   nothing. */
	BOOL registered;
	/* The stream callback ran since the stream last restarted. */
	BOOL mixed;
	MIDIKEYS keys;
	/* A state's section loaded while the unit had no synthesizer: restored
	   when it gets one, dropped by a reset, a panic, a module change or a
	   byte the unit takes meanwhile. */
	MIDISTATE *pending;
	/* A frame ran since the pending state was loaded: the guest played on
	   without the port, so the keys and the parser in it are out of date. */
	BOOL aged;
	UINT8 restore;		/* MIDIRESTORE_* */
	UINT16 restruck;	/* notes struck again by the last restore */
} MIDIUNIT;

/* A SoundFont opened off the emulation thread (np2a_soundfont_open). */
struct np2a_soundfont {
	NeiroBank *bank;
	np2a_soundfont_info info;
	char path[MAX_PATH];
};

static UINT midi_read(COMMNG self, UINT8 *data);
static UINT midi_write(COMMNG self, UINT8 data);
static UINT midi_writeretry(COMMNG self);
static void midi_blocktransfer(COMMNG self);
static UINT midi_lastwritesuccess(COMMNG self);
static UINT8 midi_getstat(COMMNG self);
static INTPTR midi_msg(COMMNG self, UINT msg, INTPTR param);
static void midi_release(COMMNG self);

static const _COMMNG s_template = {
	COMCONNECT_OFF, midi_read, midi_write, midi_writeretry, midi_blocktransfer,
	midi_blocktransfer, midi_lastwritesuccess, midi_getstat, midi_msg, midi_release,
	0, 0, 0
};

/* The handles are complete from the start (np2a_midi_initialize() sets them
   again for each core). */
static MIDIUNIT s_unit[NP2A_MIDI_UNITS] = {
	{{COMCONNECT_OFF, midi_read, midi_write, midi_writeretry, midi_blocktransfer, midi_blocktransfer,
	  midi_lastwritesuccess, midi_getstat, midi_msg, midi_release, 0, 0, 0}, 0},
	{{COMCONNECT_OFF, midi_read, midi_write, midi_writeretry, midi_blocktransfer, midi_blocktransfer,
	  midi_lastwritesuccess, midi_getstat, midi_msg, midi_release, 0, 0, 0}, 1},
	{{COMCONNECT_OFF, midi_read, midi_write, midi_writeretry, midi_blocktransfer, midi_blocktransfer,
	  midi_lastwritesuccess, midi_getstat, midi_msg, midi_release, 0, 0, 0}, 2},
};

static NeiroBank *s_bank;
static np2a_soundfont_state s_soundfont;
static np2a_midi_problem s_problem;	/* why the bank or a synthesizer failed */
static char s_name[64];
static char s_detail[256];
static UINT32 s_presets;	/* the loaded SoundFont's presets */
static UINT64 s_filesize;	/* ... and its size in bytes */
static UINT s_rate;		/* the stream's rate; 0 while there is no stream */
static UINT64 s_bytes;		/* bytes accepted by connected ports */
static float s_gain;		/* the host gain last set */

/* ---- settings and the predicate ----------------------------------------- */

static BOOL soundfont_chosen(void)
{
	return (np2a_midicfg.sf2_file[0] != '\0') ? TRUE : FALSE;
}

/* The unit's board was enabled at the last reset or state load. */
static BOOL board_enabled(UINT n)
{
	return ((n == 0) ? mpu98.enable : smpu98.enable) ? TRUE : FALSE;
}

/* The unit is to be connected: its board is enabled and a SoundFont is
   chosen. */
static BOOL unit_wanted(UINT n)
{
	return (board_enabled(n) && soundfont_chosen()) ? TRUE : FALSE;
}

static UINT8 module_setting(UINT n)
{
	const UINT8 v = (n == 0) ? np2a_midicfg.mpu98mod : (n == 1) ? np2a_midicfg.smpuAmod : np2a_midicfg.smpuBmod;
	return (v <= NEIRO_GM2) ? v : NEIRO_AUTO;
}

static float midi_gain(void)
{
	return NP2A_MIDI_BASE_GAIN * (float)np2cfg.vol_midi / NP2A_MIDI_VOLUME_DEFAULT;
}

static BOOL any_synth(void)
{
	UINT n;
	for (n = 0; n < NP2A_MIDI_UNITS; n++) {
		if (s_unit[n].synth != NULL) {
			return TRUE;
		}
	}
	return FALSE;
}

/* NeiroKit's error codes as NP2A's problems: the frontend words them; the
   NeiroKit message goes to the detail, for diagnostics only. */
static np2a_midi_problem bank_problem(NeiroErrorCode code)
{
	switch (code) {
	case NEIRO_ERROR_NOT_SF2:
		return NP2A_MIDI_PROBLEM_NOT_SOUNDFONT;
	case NEIRO_ERROR_UNSUPPORTED:
		return NP2A_MIDI_PROBLEM_UNSUPPORTED;
	case NEIRO_ERROR_CORRUPT:
		return NP2A_MIDI_PROBLEM_DAMAGED;
	case NEIRO_ERROR_IO:
		return NP2A_MIDI_PROBLEM_READ_FAILED;
	case NEIRO_ERROR_OUT_OF_MEMORY:
		return NP2A_MIDI_PROBLEM_OUT_OF_MEMORY;
	default:
		return NP2A_MIDI_PROBLEM_INTERNAL;
	}
}

static np2a_midi_problem synth_problem(NeiroErrorCode code)
{
	return (code == NEIRO_ERROR_OUT_OF_MEMORY) ? NP2A_MIDI_PROBLEM_OUT_OF_MEMORY : NP2A_MIDI_PROBLEM_SYNTHESIZER;
}

static void set_problem(np2a_midi_problem problem, const NeiroErrorInfo *info)
{
	s_problem = problem;
	milstr_ncpy(s_detail, info->message, sizeof(s_detail));
}

/* ---- the keys sounding -------------------------------------------------- */

static void keys_clear(MIDIKEYS *k)
{
	memset(k, 0, sizeof(*k));
}

/* Every key of a channel: off, or held by the pedal when it is down. */
static void keys_notes_off(MIDIKEYS *k, UINT ch)
{
	UINT key;
	for (key = 0; key < 128; key++) {
		if (k->key[ch][key] != 0) {
			k->key[ch][key] = k->sustain[ch] ? (UINT8)(k->key[ch][key] | 0x80) : 0;
		}
	}
}

/* The keys of a channel that only the pedal held. */
static void keys_pedal_up(MIDIKEYS *k, UINT ch)
{
	UINT key;
	k->sustain[ch] = 0;
	for (key = 0; key < 128; key++) {
		if (k->key[ch][key] & 0x80) {
			k->key[ch][key] = 0;
		}
	}
}

/* Every key and pedal: what a mode message or a reset does to the parts. */
static void keys_all_off(MIDIKEYS *k)
{
	memset(k->sustain, 0, sizeof(k->sustain));
	memset(k->key, 0, sizeof(k->key));
}

static void keys_message(MIDIKEYS *k, UINT8 status, UINT8 d1, UINT8 d2)
{
	const UINT ch = status & 0x0f;

	switch (status & 0xf0) {
	case 0x90:
		if (d2 != 0) {
			k->key[ch][d1] = d2;
			break;
		}
		/* velocity 0: a note off */
		/* FALLTHROUGH */
	case 0x80:
		if (k->key[ch][d1] != 0) {
			k->key[ch][d1] = k->sustain[ch] ? (UINT8)(k->key[ch][d1] | 0x80) : 0;
		}
		break;
	case 0xb0:
		switch (d1) {
		case 64:		/* hold pedal */
			if (d2 >= 64) {
				k->sustain[ch] = 1;
			} else {
				keys_pedal_up(k, ch);
			}
			break;
		case 120:		/* all sound off */
			memset(k->key[ch], 0, sizeof(k->key[ch]));
			break;
		case 121:		/* reset all controllers: the pedal goes up */
			keys_pedal_up(k, ch);
			break;
		case 123:		/* all notes off, and the mode messages */
		case 124:
		case 125:
		case 126:
		case 127:
			keys_notes_off(k, ch);
			break;
		default:
			break;
		}
		break;
	default:
		break;
	}
}

/* A complete SysEx message: the mode messages initialise the parts, which
   silences them (GM System On/Off, GS reset and System Mode Set, XG System
   On, MT-32 reset). */
static void keys_sysex(MIDIKEYS *k)
{
	const UINT8 *b = k->sysexbuf;
	const UINT len = k->sysexlen;
	BOOL reset = FALSE;

	if ((len >= 4) && (b[0] == 0x7e) && (b[2] == 0x09)) {
		reset = TRUE;
	} else if ((len >= 7) && (b[0] == 0x41) && (b[2] == 0x42) && (b[3] == 0x12) && (b[6] == 0x7f) &&
		   (((b[4] == 0x40) && (b[5] == 0x00)) || ((b[4] == 0x00) && (b[5] == 0x00)))) {
		reset = TRUE;
	} else if ((len >= 6) && (b[0] == 0x43) && ((b[1] & 0xf0) == 0x10) && (b[2] == 0x4c) &&
		   (b[3] == 0x00) && (b[4] == 0x00) && (b[5] == 0x7e)) {
		reset = TRUE;
	} else if ((len >= 5) && (b[0] == 0x41) && (b[2] == 0x16) && (b[3] == 0x12) && (b[4] == 0x7f)) {
		reset = TRUE;
	}
	if (reset) {
		keys_all_off(k);
	}
}

/* A byte below F8h, as NeiroEngine's MIDI parser takes it. */
static void keys_byte(MIDIKEYS *k, UINT8 b)
{
	if (b & 0x80) {
		if ((b == 0xf7) && k->sysex) {
			keys_sysex(k);
		}
		k->running = (b < 0xf0) ? b : 0;
		k->sysex = (b == 0xf0) ? 1 : 0;
		k->pending = 0;
		k->sysexlen = 0;
		return;
	}
	if (k->sysex) {
		if (k->sysexlen < MIDI_SYSEX_KEEP) {
			k->sysexbuf[k->sysexlen] = b;
		}
		if (k->sysexlen < 0xff) {
			k->sysexlen++;
		}
	} else if (k->running) {
		const BOOL single = ((k->running & 0xe0) == 0xc0) ? TRUE : FALSE;
		if (single || k->pending) {
			keys_message(k, k->running, single ? b : k->first, single ? 0 : b);
			k->pending = 0;
		} else {
			k->first = b;
			k->pending = 1;
		}
	}
}

/*
 * After a restore (which leaves no voice sounding): strikes again every key
 * the unit's state says is sounding, on the channels that play an
 * instrument (a drum hit is short, and many sequencers send no note off for
 * one), and a key held only by the pedal is released at once, so that the
 * restored pedal holds it. Then the running status and a pending data byte
 * go to the synthesizer again, as they were: the guest's next byte carries
 * on. Nothing is struck in the middle of a SysEx message, which the
 * snapshot keeps and a status byte would end.
 */
static void restrike(MIDIUNIT *u)
{
	MIDIKEYS *k = &u->keys;
	UINT ch, key;
	UINT count = 0;

	u->restruck = 0;
	if ((u->synth == NULL) || k->sysex) {
		return;
	}
	for (ch = 0; ch < 16; ch++) {
		NeiroSelection s;
		if (neiro_synth_selection(u->synth, ch, &s) && ((s.kind == NEIRO_DRUM) || (s.kind == NEIRO_SFX_KIT))) {
			continue;
		}
		for (key = 0; key < 128; key++) {
			const UINT8 v = k->key[ch][key];
			if (v == 0) {
				continue;
			}
			neiro_synth_write_port(u->synth, 0, (UINT8)(0x90 | ch));
			neiro_synth_write_port(u->synth, 0, (UINT8)key);
			neiro_synth_write_port(u->synth, 0, (UINT8)(((v & 0x7f) != 0) ? (v & 0x7f) : 1));
			if (v & 0x80) {
				neiro_synth_write_port(u->synth, 0, (UINT8)(0x80 | ch));
				neiro_synth_write_port(u->synth, 0, (UINT8)key);
				neiro_synth_write_port(u->synth, 0, 0);
			}
			count++;
		}
	}
	if (count != 0) {
		if (k->running) {
			neiro_synth_write_port(u->synth, 0, k->running);
			if (k->pending) {
				neiro_synth_write_port(u->synth, 0, k->first);
			}
		} else {
			/* No running status: a status byte that ends none and
			   starts no message (F7h outside SysEx). */
			neiro_synth_write_port(u->synth, 0, 0xf7);
		}
	}
	u->restruck = (UINT16)count;
}

/* ---- the synthesizers ----------------------------------------------------- */

static void free_synth(MIDIUNIT *u)
{
	if (u->synth != NULL) {
		neiro_synth_free(u->synth);
		u->synth = NULL;
	}
}

static void free_synths(void)
{
	UINT n;
	for (n = 0; n < NP2A_MIDI_UNITS; n++) {
		free_synth(&s_unit[n]);
	}
}

static void drop_pending(MIDIUNIT *u)
{
	if (u->pending != NULL) {
		_MFREE(u->pending);
		u->pending = NULL;
	}
}

/* A state waiting for the synthesizer is out of date: the guest played on,
   or the user or the guest reset the port. */
static void forget_pending(MIDIUNIT *u)
{
	if (u->pending != NULL) {
		drop_pending(u);
		u->restore = MIDIRESTORE_NONE;
	}
}

/* A synthesizer of bank at the stream's rate, with the module and the MIDI
   volume. NULL on failure, with *problem and the detail set; a module the
   synthesizer rejects leaves it at its default and is a problem too. */
static NeiroSynth *new_synth(NeiroBank *bank, UINT8 profile, np2a_midi_problem *problem, char *detail,
			     size_t detail_size)
{
	NeiroErrorInfo info;
	NeiroSynth *synth;

	/* NeiroKit takes 8000..384000 Hz, which covers every rate of
	   sound_create(). Polyphony: no-wait mode renders everything, so keep
	   the worst case per synth bounded. */
	synth = neiro_synth_create_ex(bank, (double)s_rate, (s_rate <= 96000) ? 128 : 64, &info);
	if (synth == NULL) {
		*problem = synth_problem(info.code);
		milstr_ncpy(detail, info.message, (UINT)detail_size);
		return NULL;
	}
	if (!neiro_synth_configure_ex(synth, profile, 0, NULL, 0, &info)) {
		*problem = synth_problem(info.code);
		milstr_ncpy(detail, info.message, (UINT)detail_size);
	}
	neiro_synth_set_gain(synth, midi_gain());
	return synth;
}

/*
 * A state's section: restores the unit's synthesizer from the snapshot (its
 * programs, controllers, modes and parser), takes the keys that sounded,
 * and strikes them again. The synthesizer keeps the SoundFont, module and
 * gain it has; a SoundFont other than the state's resolves the programs
 * against its own presets (NeiroKit re-resolves every tone request).
 * A state that waited while the machine ran (aged) brings back the setup
 * only: its keys and its parser are out of date, so nothing is struck and
 * the parser is cleared (F4h, an undefined status byte, ends running status
 * and drops a SysEx message in progress without acting on it).
 */
static void restore_unit(MIDIUNIT *u, const MIDISTATE *st, BOOL aged)
{
	u->restruck = 0;
	if (!neiro_synth_restore(u->synth, st + 1, st->snapshot)) {
		/* The synthesizer is as it was: at its power-on state. */
		u->restore = MIDIRESTORE_REJECTED;
		keys_clear(&u->keys);
		return;
	}
	u->restore = ((st->presets == s_presets) && (st->filesize == s_filesize) &&
		      (strncmp(st->name, s_name, sizeof(st->name)) == 0))
	    ? MIDIRESTORE_SAME : MIDIRESTORE_OTHER;
	if (aged) {
		keys_clear(&u->keys);
		neiro_synth_write_port(u->synth, 0, 0xf4);
		return;
	}
	u->keys = st->keys;
	restrike(u);
}

/* Creates the unit's synthesizer when a bank is loaded and the stream
   exists. On failure the unit stays connected and silent, and the status
   says why. A state that waited for the synthesizer is restored into it. */
static void create_synth(MIDIUNIT *u)
{
	const UINT8 profile = module_setting(u->index);

	if ((u->synth != NULL) || (s_bank == NULL) || (s_rate == 0)) {
		return;
	}
	u->synth = new_synth(s_bank, profile, &s_problem, s_detail, sizeof(s_detail));
	if (u->synth == NULL) {
		return;
	}
	u->profile = profile;
	s_gain = midi_gain();
	keys_clear(&u->keys);
	if (u->pending != NULL) {
		restore_unit(u, u->pending, u->aged);
		drop_pending(u);
	}
}

/* Brings one unit in line with the predicate: its connection, and a
   synthesizer while it is connected. Never registers a stream. */
static void sync_unit(UINT n)
{
	MIDIUNIT *u = &s_unit[n];
	const BOOL want = unit_wanted(n);

	u->com.connect = want ? COMCONNECT_MIDI : COMCONNECT_OFF;
	if (!want) {
		free_synth(u);
		return;
	}
	create_synth(u);
}

/*
 * The S-MPU's two rules, while the board is latched enabled (never
 * otherwise; the user's SMPUMUTB setting in np2cfg is never written):
 * - Outside native mode upstream copies every port A byte to port B unless
 *   muteB is set; with a synthesizer on each port every note would sound
 *   twice. So muteB is forced on while a SoundFont is chosen. A state load
 *   restores the saved struct, so this runs again after it.
 * - portBready is computed at reset only; it follows the connection here,
 *   so port B works at once after a live SoundFont choice and after a load.
 */
static void sync_smpu(void)
{
	BOOL connected;

	if (!smpu98.enable) {
		return;
	}
	connected = soundfont_chosen();
	smpu98.portBready = connected ? 1 : 0;
	if (connected) {
		smpu98.muteB = 1;
	}
}

void np2a_midi_sync(void)
{
	UINT n;
	for (n = 0; n < NP2A_MIDI_UNITS; n++) {
		sync_unit(n);
	}
	sync_smpu();
}

void np2a_midi_frame(void)
{
	UINT n;
	for (n = 0; n < NP2A_MIDI_UNITS; n++) {
		if (s_unit[n].pending != NULL) {
			s_unit[n].aged = TRUE;
		}
	}
	np2a_midi_sync();
}

/* ---- the SoundFont -------------------------------------------------------- */

static void soundfont_info_clear(np2a_soundfont_info *info)
{
	memset(info, 0, sizeof(*info));
}

/*
 * Keep one private copy for all the ports. A mapped bank could fault on
 * the emulation thread if the user edits or truncates the original file.
 * NeiroKit reads from byte 0 without closing or moving fd.
 * Touches no static data: any thread. NULL only when memory runs out; a
 * file that cannot be used gives a handle that says why.
 */
static np2a_soundfont *soundfont_from_fd(int fd, const char *path)
{
	np2a_soundfont *sf;
	NeiroErrorInfo error;
	struct stat st;

	sf = (np2a_soundfont *)calloc(1, sizeof(*sf));
	if (sf == NULL) {
		return NULL;
	}
	milstr_ncpy(sf->path, (path != NULL) ? path : "", sizeof(sf->path));
	if (fstat(fd, &st) == 0) {
		sf->info.file_size = (uint64_t)st.st_size;
	}
	sf->bank = neiro_bank_open_fd(fd, NEIRO_BANK_COPY, &error);
	if (sf->bank == NULL) {
		sf->info.state = NP2A_SOUNDFONT_UNUSABLE;
		sf->info.problem = bank_problem(error.code);
		milstr_ncpy(sf->info.detail, error.message, sizeof(sf->info.detail));
		return sf;
	}
	sf->info.state = NP2A_SOUNDFONT_LOADED;
	sf->info.preset_count = (uint32_t)neiro_bank_preset_count(sf->bank);
	milstr_ncpy(sf->info.name, (neiro_bank_name(sf->bank) != NULL) ? neiro_bank_name(sf->bank) : "",
		    sizeof(sf->info.name));
	return sf;
}

/* Opens a SoundFont by its absolute path; see soundfont_from_fd(). The port
   opens the file itself, so a missing file is told from one without access
   (errno), and NeiroKit reads the same descriptor a sandboxed frontend
   would hand over (np2a_midi_load_soundfont_fd). */
static np2a_soundfont *soundfont_from_path(const char *path)
{
	np2a_soundfont *sf;
	int fd;

	if (strlen(path) >= MAX_PATH) {
		sf = (np2a_soundfont *)calloc(1, sizeof(*sf));
		if (sf != NULL) {
			sf->info.state = NP2A_SOUNDFONT_NOT_FOUND;
			milstr_ncpy(sf->info.detail, "The path is too long.", sizeof(sf->info.detail));
		}
		return sf;
	}
	fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
	if (fd < 0) {
		const int e = errno;
		sf = (np2a_soundfont *)calloc(1, sizeof(*sf));
		if (sf != NULL) {
			milstr_ncpy(sf->path, path, sizeof(sf->path));
			sf->info.state = ((e == ENOENT) || (e == ENOTDIR)) ? NP2A_SOUNDFONT_NOT_FOUND : NP2A_SOUNDFONT_NO_ACCESS;
			snprintf(sf->info.detail, sizeof(sf->info.detail), "%s", strerror(e));
		}
		return sf;
	}
	sf = soundfont_from_fd(fd, path);
	close(fd);
	return sf;
}

static void soundfont_free(np2a_soundfont *sf)
{
	if (sf != NULL) {
		if (sf->bank != NULL) {
			neiro_bank_free(sf->bank);
		}
		free(sf);
	}
}

/* Frees every synthesizer and the bank, rendering first what the
   synthesizers owe up to now. The keys and states they had go too. */
static void close_soundfont(void)
{
	UINT n;

	if (any_synth()) {
		sound_sync();
	}
	free_synths();
	if (s_bank != NULL) {
		neiro_bank_free(s_bank);
		s_bank = NULL;
	}
	for (n = 0; n < NP2A_MIDI_UNITS; n++) {
		keys_clear(&s_unit[n].keys);
	}
	s_soundfont = NP2A_SOUNDFONT_NONE;
	s_problem = NP2A_MIDI_PROBLEM_NONE;
	s_name[0] = '\0';
	s_detail[0] = '\0';
	s_presets = 0;
	s_filesize = 0;
}

/* The status of a SoundFont that could not be used: the previous one is
   closed, and the ports stay connected and silent. */
static void fail_soundfont(const np2a_soundfont_info *info)
{
	close_soundfont();
	s_soundfont = info->state;
	s_problem = info->problem;
	milstr_ncpy(s_detail, info->detail, sizeof(s_detail));
}

/* The bank of sf becomes the loaded one (the old one is freed already). */
static void take_bank(np2a_soundfont *sf)
{
	s_bank = sf->bank;
	sf->bank = NULL;
	s_soundfont = NP2A_SOUNDFONT_LOADED;
	s_problem = NP2A_MIDI_PROBLEM_NONE;
	s_detail[0] = '\0';
	milstr_ncpy(s_name, sf->info.name, sizeof(s_name));
	s_presets = sf->info.preset_count;
	s_filesize = sf->info.file_size;
}

/*
 * Installs an opened, usable SoundFont (emulation thread), so that what
 * plays goes on with it: first a synthesizer of the new bank for every port
 * that is to have one, so that a failure changes nothing; then the old
 * synthesizers' snapshots and keys go to the new ones, and the keys that
 * sounded are struck again (a snapshot holds no voices). The old
 * synthesizers and bank are freed before this returns, so nothing in the
 * core refers to the old file afterwards. Takes the bank from sf (not sf
 * itself). FALSE, changing nothing, when a synthesizer cannot be created.
 */
static BOOL adopt_soundfont(np2a_soundfont *sf, np2a_midi_problem *problem, char *detail, size_t detail_size)
{
	NeiroSynth *fresh[NP2A_MIDI_UNITS] = {NULL, NULL, NULL};
	void *snapshot[NP2A_MIDI_UNITS] = {NULL, NULL, NULL};
	size_t snapshot_size[NP2A_MIDI_UNITS] = {0, 0, 0};
	UINT n;

	*problem = NP2A_MIDI_PROBLEM_NONE;
	if (s_rate != 0) {
		for (n = 0; n < NP2A_MIDI_UNITS; n++) {
			if (!board_enabled(n)) {
				continue;
			}
			fresh[n] = new_synth(sf->bank, module_setting(n), problem, detail, detail_size);
			if (fresh[n] == NULL) {
				UINT m;
				for (m = 0; m < n; m++) {
					neiro_synth_free(fresh[m]);
				}
				return FALSE;
			}
		}
	}
	/* What the old synthesizers play. A snapshot that cannot be taken
	   leaves the new synthesizer at its power-on state. */
	for (n = 0; n < NP2A_MIDI_UNITS; n++) {
		const NeiroSynth *old = s_unit[n].synth;
		size_t size;
		if ((old == NULL) || (fresh[n] == NULL)) {
			continue;
		}
		size = neiro_synth_snapshot_size(old);
		snapshot[n] = (size != 0) ? malloc(size) : NULL;
		if (snapshot[n] != NULL) {
			snapshot_size[n] = neiro_synth_snapshot(old, snapshot[n], size);
		}
	}
	/* The old synthesizers render what they owe up to now, then go with
	   the old bank. */
	if (any_synth()) {
		sound_sync();
	}
	free_synths();
	if (s_bank != NULL) {
		neiro_bank_free(s_bank);
	}
	take_bank(sf);
	s_problem = *problem;
	milstr_ncpy(s_detail, (*problem != NP2A_MIDI_PROBLEM_NONE) ? detail : "", sizeof(s_detail));
	s_gain = midi_gain();
	for (n = 0; n < NP2A_MIDI_UNITS; n++) {
		MIDIUNIT *u = &s_unit[n];
		u->synth = fresh[n];
		if (u->synth == NULL) {
			keys_clear(&u->keys);
			continue;
		}
		u->profile = module_setting(n);
		if ((snapshot[n] != NULL) && (snapshot_size[n] != 0) &&
		    neiro_synth_restore(u->synth, snapshot[n], snapshot_size[n])) {
			restrike(u);
		} else if (u->pending != NULL) {
			restore_unit(u, u->pending, u->aged);
			drop_pending(u);
		} else {
			keys_clear(&u->keys);
		}
		free(snapshot[n]);
	}
	return TRUE;
}

/* sf2_file as an absolute path: as it is, or relative to the base
   directory. */
static void soundfont_path(char *path, size_t size)
{
	if (np2a_midicfg.sf2_file[0] == '/') {
		milstr_ncpy(path, np2a_midicfg.sf2_file, (UINT)size);
	} else {
		np2a_base_path(np2a_midicfg.sf2_file, path, (UINT)size);
	}
}

/* Opens sf2_file and installs it (np2a_initialize, the sf2_file hook). A
   file that cannot be used is a state, never an error: the old SoundFont
   is closed, and the status says why. */
static void open_soundfont(void)
{
	char path[MAX_PATH];
	np2a_soundfont *sf;
	np2a_midi_problem problem;
	char detail[256];

	if (!soundfont_chosen()) {
		close_soundfont();
		return;
	}
	soundfont_path(path, sizeof(path));
	sf = soundfont_from_path(path);
	if (sf == NULL) {
		np2a_soundfont_info info;
		soundfont_info_clear(&info);
		info.state = NP2A_SOUNDFONT_UNUSABLE;
		info.problem = NP2A_MIDI_PROBLEM_OUT_OF_MEMORY;
		fail_soundfont(&info);
	} else if (sf->info.state != NP2A_SOUNDFONT_LOADED) {
		fail_soundfont(&sf->info);
	} else if (!adopt_soundfont(sf, &problem, detail, sizeof(detail))) {
		/* As before the two-phase load: the bank is loaded, and the
		   ports stay silent with the synthesizer's problem. */
		close_soundfont();
		take_bank(sf);
		s_problem = problem;
		milstr_ncpy(s_detail, detail, sizeof(s_detail));
	}
	soundfont_free(sf);
}

/* ---- the COMMNG handles --------------------------------------------------- */

static UINT midi_read(COMMNG self, UINT8 *data)
{
	(void)self;
	(void)data;
	return 0;
}

/*
 * A byte from the guest. 1 for every byte a connected port accepts, bank or
 * not: the MPU's busy pacing counts it (mpu98ii_o0), and guest timing must
 * not depend on a host file. 0 while disconnected, as the no-device handle.
 */
static UINT midi_write(COMMNG self, UINT8 data)
{
	MIDIUNIT *u = (MIDIUNIT *)self;

	/* Match the NP2kai Windows MIDI output. Keep guest real-time
	   messages from arming NeiroKit's Active Sensing timeout (FE)
	   or resetting the synthesizer (FF) inside a channel message. */
	if (data >= 0xf8) {
		return (u->com.connect == COMCONNECT_OFF) ? 0 : 1;
	}
	forget_pending(u);
	if (u->com.connect == COMCONNECT_OFF) {
		return 0;
	}
	if (u->synth != NULL) {
		/* A write right after a stream restart inside the frame comes
		   before the drain binds the streams. Then render up to now, so
		   the byte takes effect at its time. */
		np2a_sound_bind_host_streams();
		sound_sync();
		neiro_synth_write_port(u->synth, 0, data);
		keys_byte(&u->keys, data);
	}
	s_bytes++;
	np2a_sysmng_midiaccess();
	return 1;
}

static UINT midi_writeretry(COMMNG self)
{
	(void)self;
	return 1;
}

static void midi_blocktransfer(COMMNG self)
{
	(void)self;
}

static UINT midi_lastwritesuccess(COMMNG self)
{
	(void)self;
	return 1;
}

static UINT8 midi_getstat(COMMNG self)
{
	(void)self;
	return 0xa0;
}

/* COMMSG_GETFLAG: the unit's section of a state file, allocated with
   _MALLOC (flagsave_com writes it and frees it with _MFREE), or 0 for no
   section: a unit with neither a synthesizer nor a state waiting for one,
   so a machine without a SoundFont writes the sections it always did. Never
   renders (a save leaves the sound as it is). */
static INTPTR state_get(MIDIUNIT *u)
{
	MIDISTATE *st;
	size_t size;

	if (u->synth == NULL) {
		if (u->pending == NULL) {
			return 0;
		}
		st = (MIDISTATE *)_MALLOC(u->pending->flag.size, "MIDI state");
		if (st != NULL) {
			memcpy(st, u->pending, u->pending->flag.size);
		}
		return (INTPTR)st;
	}
	size = neiro_synth_snapshot_size(u->synth);
	if ((size == 0) || (size > NP2A_MIDI_STATE_LIMIT)) {
		return 0;
	}
	st = (MIDISTATE *)_MALLOC(sizeof(MIDISTATE) + size, "MIDI state");
	if (st == NULL) {
		return 0;
	}
	memset(st, 0, sizeof(*st));
	if (neiro_synth_snapshot(u->synth, st + 1, size) != size) {
		_MFREE(st);
		return 0;
	}
	st->flag.size = (UINT)(sizeof(MIDISTATE) + size);
	st->flag.sig = COMSIG_MIDI;
	st->flag.ver = NP2A_MIDI_STATE_VERSION;
	st->flag.param = 0;
	st->magic = NP2A_MIDI_STATE_MAGIC;
	st->snapshot = (UINT32)size;
	st->presets = s_presets;
	st->filesize = s_filesize;
	milstr_ncpy(st->name, s_name, sizeof(st->name));
	st->keys = u->keys;
	return (INTPTR)st;
}

/* COMMSG_SETFLAG: a section that flagload_com() read, after it re-created
   the handle (release, then create: the synthesizer is at its power-on
   state). Only a block of this port's own layout counts; anything else
   (Windows' block, a damaged one) changes nothing. Without a synthesizer
   the block waits for one. */
static INTPTR state_set(MIDIUNIT *u, const _COMFLAG *flag)
{
	const MIDISTATE *st = (const MIDISTATE *)flag;

	drop_pending(u);
	if ((flag == NULL) || (flag->size < sizeof(MIDISTATE)) || (flag->sig != COMSIG_MIDI) ||
	    (flag->ver != NP2A_MIDI_STATE_VERSION) || (st->magic != NP2A_MIDI_STATE_MAGIC) ||
	    (st->snapshot == 0) || (st->snapshot > NP2A_MIDI_STATE_LIMIT) ||
	    (flag->size != sizeof(MIDISTATE) + st->snapshot)) {
		u->restore = MIDIRESTORE_REJECTED;
		return 0;
	}
	if (u->synth != NULL) {
		restore_unit(u, st, FALSE);
		return 1;
	}
	u->pending = (MIDISTATE *)_MALLOC(flag->size, "MIDI state");
	if (u->pending == NULL) {
		u->restore = MIDIRESTORE_REJECTED;
		return 0;
	}
	memcpy(u->pending, st, flag->size);
	u->pending->name[sizeof(u->pending->name) - 1] = '\0';
	u->profile = module_setting(u->index);
	u->aged = FALSE;
	u->restore = MIDIRESTORE_PENDING;
	u->restruck = 0;
	return 1;
}

/*
 * MIDI panic (np2a_midi_panic) and the start of every state load send
 * COMMSG_MIDIRESET. As NP2kai for Windows, which sends only all-notes-off
 * for an unnamed module and the module's reset otherwise: with the module
 * at Automatic every voice is released and the setup stays; with an
 * explicit module the synthesizer is reset. COMMSG_GETFLAG and
 * COMMSG_SETFLAG save and load the unit's section of a state file.
 */
static INTPTR midi_msg(COMMNG self, UINT msg, INTPTR param)
{
	MIDIUNIT *u = (MIDIUNIT *)self;

	switch (msg) {
	case COMMSG_GETFLAG:
		return state_get(u);
	case COMMSG_SETFLAG:
		return state_set(u, (const _COMFLAG *)param);
	case COMMSG_MIDIRESET:
		break;
	default:
		return 0;
	}
	forget_pending(u);
	if (u->com.connect == COMCONNECT_OFF) {
		return 0;
	}
	if (u->synth != NULL) {
		sound_sync();
		if (module_setting(u->index) == NEIRO_AUTO) {
			/* Every voice goes, pedals or not; the pedals stay down. */
			neiro_synth_release_notes(u->synth);
			memset(u->keys.key, 0, sizeof(u->keys.key));
		} else {
			neiro_synth_reset(u->synth);
			keys_clear(&u->keys);
		}
	}
	return 1;
}

/* Machine reset, state load and terminate (commng_destroy): the synthesizer
   returns to its power-on state; the handle stays. */
static void midi_release(COMMNG self)
{
	MIDIUNIT *u = (MIDIUNIT *)self;
	if (u->synth != NULL) {
		neiro_synth_reset(u->synth);
	}
	keys_clear(&u->keys);
	drop_pending(u);
	u->restore = MIDIRESTORE_NONE;
	u->restruck = 0;
}

/* The stream callback: the unit, not the synth, is registered, so a synth
   can come and go while the entry stays. Adds nothing without a synth. */
static void SOUNDCALL midi_mix(void *hdl, SINT32 *pcm, UINT count)
{
	MIDIUNIT *u = (MIDIUNIT *)hdl;
	u->mixed = TRUE;
	neiro_synth_mix_i32(u->synth, (int32_t *)pcm, count);
}

/* ---- port entry points ---------------------------------------------------- */

void np2a_midi_initialize(void)
{
	UINT n;

	/* Several cores can run one after the other in a process (tests). */
	np2a_midi_terminate();
	for (n = 0; n < NP2A_MIDI_UNITS; n++) {
		MIDIUNIT *u = &s_unit[n];
		u->com = s_template;
		u->index = (UINT8)n;
		u->synth = NULL;
		u->profile = module_setting(n);
		u->registered = FALSE;
		u->mixed = FALSE;
		keys_clear(&u->keys);
		u->pending = NULL;
		u->aged = FALSE;
		u->restore = MIDIRESTORE_NONE;
		u->restruck = 0;
	}
	s_rate = 0;
	s_bytes = 0;
	s_gain = 0.0f;
	open_soundfont();
}

void np2a_midi_terminate(void)
{
	UINT n;

	/* After pccore_term(): no stream to render into. */
	free_synths();
	s_rate = 0;
	close_soundfont();
	for (n = 0; n < NP2A_MIDI_UNITS; n++) {
		drop_pending(&s_unit[n]);
	}
}

struct _commng *np2a_midi_open(UINT device)
{
	UINT n;

	switch (device) {
	case COMCREATE_MPU98II:
		n = 0;
		break;
	case COMCREATE_SMPU98_A:
		n = 1;
		break;
	case COMCREATE_SMPU98_B:
		n = 2;
		break;
	default:
		return NULL;
	}
	/* The boards create their handles right after they latch their enable
	   switch (mpu98ii_reset, smpu98_reset), so the connection is right from
	   the start. Only this unit: the other board may not be reset yet. The
	   S-MPU has latched its muteB too; smpu98_reset computes portBready
	   from port B's connection after this. */
	sync_unit(n);
	if (n != 0) {
		sync_smpu();
	}
	return &s_unit[n].com;
}

static void clear_stream_flags(void)
{
	UINT n;
	for (n = 0; n < NP2A_MIDI_UNITS; n++) {
		s_unit[n].registered = FALSE;
		s_unit[n].mixed = FALSE;
	}
}

void np2a_midi_stream_created(UINT rate)
{
	s_rate = rate;
	clear_stream_flags();
}

void np2a_midi_stream_destroyed(void)
{
	/* A synth's rate is fixed: the next np2a_midi_sync() creates new ones
	   at the new stream's rate. */
	free_synths();
	s_rate = 0;
	clear_stream_flags();
}

void np2a_midi_stream_restarted(void)
{
	clear_stream_flags();
}

void np2a_midi_bind_streams(void)
{
	UINT n;
	for (n = 0; n < NP2A_MIDI_UNITS; n++) {
		if (board_enabled(n)) {
			sound_streamregist(&s_unit[n], midi_mix);
			s_unit[n].registered = TRUE;
		}
	}
}

UINT np2a_midi_active_voices(void)
{
	UINT n;
	size_t voices = 0;
	for (n = 0; n < NP2A_MIDI_UNITS; n++) {
		voices += neiro_synth_active_voices(s_unit[n].synth);
	}
	return (UINT)voices;
}

void np2a_midi_volume_changed(void)
{
	UINT n;
	if (any_synth()) {
		sound_sync();
	}
	s_gain = midi_gain();
	for (n = 0; n < NP2A_MIDI_UNITS; n++) {
		neiro_synth_set_gain(s_unit[n].synth, s_gain);
	}
}

void np2a_midi_module_changed(void)
{
	UINT n;
	for (n = 0; n < NP2A_MIDI_UNITS; n++) {
		MIDIUNIT *u = &s_unit[n];
		const UINT8 profile = module_setting(n);
		if (u->profile == profile) {
			continue;
		}
		u->profile = profile;
		/* The user asked for another starting state: a state waiting
		   for the synthesizer would bring back the old one. */
		forget_pending(u);
		if (u->synth == NULL) {
			continue;
		}
		sound_sync();
		/* Configuring resets the synthesizer to the module's power-on
		   state. */
		if (!neiro_synth_configure(u->synth, profile, 0, NULL, 0)) {
			snprintf(s_detail, sizeof(s_detail), "The synthesizer rejected module %u.", (unsigned)profile);
		}
		keys_clear(&u->keys);
	}
}

BOOL np2a_midi_soundfont_fd(int fd)
{
	np2a_soundfont *sf;
	np2a_midi_problem problem;
	char path[MAX_PATH];
	char detail[256];

	if ((fd < 0) || !soundfont_chosen()) {
		return FALSE;
	}
	soundfont_path(path, sizeof(path));
	sf = soundfont_from_fd(fd, path);
	if (sf == NULL) {
		np2a_soundfont_info info;
		soundfont_info_clear(&info);
		info.state = NP2A_SOUNDFONT_UNUSABLE;
		info.problem = NP2A_MIDI_PROBLEM_OUT_OF_MEMORY;
		fail_soundfont(&info);
	} else if (sf->info.state != NP2A_SOUNDFONT_LOADED) {
		fail_soundfont(&sf->info);
	} else if (!adopt_soundfont(sf, &problem, detail, sizeof(detail))) {
		close_soundfont();
		take_bank(sf);
		s_problem = problem;
		milstr_ncpy(s_detail, detail, sizeof(s_detail));
	}
	soundfont_free(sf);
	np2a_midi_sync();
	return TRUE;
}

void np2a_midi_soundfont_changed(void)
{
	open_soundfont();
	np2a_midi_sync();
}

/* ---- the two-phase load --------------------------------------------------- */

np2a_soundfont *np2a_midi_soundfont_open(const char *path, np2a_soundfont_info *info)
{
	np2a_soundfont *sf;

	if (path == NULL) {
		if (info != NULL) {
			soundfont_info_clear(info);
		}
		return NULL;
	}
	if (path[0] != '/') {
		sf = (np2a_soundfont *)calloc(1, sizeof(*sf));
		if (sf != NULL) {
			sf->info.state = NP2A_SOUNDFONT_NOT_FOUND;
			milstr_ncpy(sf->info.detail, "The path is not absolute.", sizeof(sf->info.detail));
		}
	} else {
		sf = soundfont_from_path(path);
	}
	if (info != NULL) {
		if (sf != NULL) {
			*info = sf->info;
		} else {
			soundfont_info_clear(info);
			info->state = NP2A_SOUNDFONT_UNUSABLE;
			info->problem = NP2A_MIDI_PROBLEM_OUT_OF_MEMORY;
		}
	}
	return sf;
}

void np2a_midi_soundfont_close(np2a_soundfont *sf)
{
	soundfont_free(sf);
}

np2a_result np2a_midi_install(np2a_soundfont *sf, np2a_soundfont_info *info)
{
	np2a_midi_problem problem;
	char detail[256];

	if (info != NULL) {
		soundfont_info_clear(info);
	}
	if (sf == NULL) {
		/* No SoundFont: the ports disconnect. */
		close_soundfont();
		np2a_midicfg.sf2_file[0] = '\0';
		np2a_midi_sync();
		return NP2A_OK;
	}
	if (info != NULL) {
		*info = sf->info;
	}
	if (sf->info.state != NP2A_SOUNDFONT_LOADED) {
		soundfont_free(sf);
		return NP2A_ERROR_FAILED;
	}
	if (!adopt_soundfont(sf, &problem, detail, sizeof(detail))) {
		if (info != NULL) {
			info->problem = problem;
			milstr_ncpy(info->detail, detail, sizeof(info->detail));
		}
		soundfont_free(sf);
		return NP2A_ERROR_FAILED;
	}
	milstr_ncpy(np2a_midicfg.sf2_file, sf->path, sizeof(np2a_midicfg.sf2_file));
	soundfont_free(sf);
	np2a_midi_sync();
	return NP2A_OK;
}

/* ---- status --------------------------------------------------------------- */

static UINT32 dropped_units(void)
{
	const UINT32 margin = np2a_sound_liveness_frames();
	UINT32 bits = 0;
	UINT n;

	if ((margin == 0) || (np2a_sound_stream_frames() < margin)) {
		return 0;
	}
	for (n = 0; n < NP2A_MIDI_UNITS; n++) {
		if (s_unit[n].registered && !s_unit[n].mixed) {
			bits |= 1u << n;
		}
	}
	return bits;
}

void np2a_midi_status_fill(np2a_midi_status *out)
{
	UINT n;

	out->soundfont = s_soundfont;
	out->problem = s_problem;
	for (n = 0; n < NP2A_MIDI_UNITS; n++) {
		if (board_enabled(n)) {
			out->boards |= 1u << n;
		}
		if (s_unit[n].com.connect != COMCONNECT_OFF) {
			out->ports |= 1u << n;
		}
		if (s_unit[n].synth != NULL) {
			out->synths |= 1u << n;
		}
	}
	out->dropped = dropped_units();
	out->active_voices = np2a_midi_active_voices();
	out->preset_count = (s_bank != NULL) ? s_presets : 0;
	out->bytes = s_bytes;
	milstr_ncpy(out->name, s_name, sizeof(out->name));
	milstr_ncpy(out->detail, s_detail, sizeof(out->detail));
}

void np2a_midi_debug_fill(np2a_debug_midi *out)
{
	UINT n, p;

	for (n = 0; n < NP2A_MIDI_UNITS; n++) {
		const MIDIUNIT *u = &s_unit[n];
		np2a_debug_midi_unit *d = &out->unit[n];
		d->board = board_enabled(n) ? 1 : 0;
		d->connected = (u->com.connect != COMCONNECT_OFF) ? 1 : 0;
		d->synth = (u->synth != NULL) ? 1 : 0;
		d->registered = u->registered ? 1 : 0;
		d->mixed = u->mixed ? 1 : 0;
		d->profile = u->profile;
		d->voices = (uint16_t)neiro_synth_active_voices(u->synth);
		for (p = 0; p < 16; p++) {
			NeiroSelection s;
			memset(&s, 0, sizeof(s));
			if ((u->synth != NULL) && neiro_synth_selection(u->synth, p, &s)) {
				d->part[p].map = s.map;
				d->part[p].kind = s.kind;
				d->part[p].msb = s.msb;
				d->part[p].lsb = s.lsb;
				d->part[p].program = s.program;
				d->part[p].resolution = s.resolution;
				d->part[p].has_preset = s.has_preset;
				d->part[p].reason = s.reason;
				d->part[p].bank = s.bank;
				d->part[p].preset = s.preset;
			}
		}
	}
	out->smpu_mute_b = smpu98.muteB;
	out->smpu_port_b_ready = smpu98.portBready;
	out->stream_frames = np2a_sound_stream_frames();
	out->liveness_frames = np2a_sound_liveness_frames();
	out->gain = s_gain;
}

void np2a_midi_debug_state_fill(np2a_debug_midi_state *out)
{
	UINT n, ch, key;

	for (n = 0; n < NP2A_MIDI_UNITS; n++) {
		const MIDIUNIT *u = &s_unit[n];
		np2a_debug_midi_state_unit *d = &out->unit[n];
		UINT held = 0;
		for (ch = 0; ch < 16; ch++) {
			for (key = 0; key < 128; key++) {
				held += (u->keys.key[ch][key] != 0) ? 1 : 0;
			}
			if (u->keys.sustain[ch]) {
				d->sustain |= (uint16_t)(1u << ch);
			}
		}
		d->restore = u->restore;
		d->pending = (u->pending != NULL) ? 1 : 0;
		d->running = u->keys.running;
		d->in_sysex = u->keys.sysex;
		d->held = (uint16_t)held;
		d->restruck = u->restruck;
		d->section_bytes = (u->synth != NULL) ? (uint32_t)(sizeof(MIDISTATE) + neiro_synth_snapshot_size(u->synth))
			: (u->pending != NULL) ? (uint32_t)u->pending->flag.size : 0;
	}
	out->file_size = s_filesize;
}

#else /* !defined(NP2A_MIDI) */

/* Builds without MIDI output: every MIDI port keeps the no-device handle. */

const char *np2a_neirokit_version(void)
{
	return NULL;
}

void np2a_midi_initialize(void)
{
}

void np2a_midi_terminate(void)
{
}

struct _commng *np2a_midi_open(UINT device)
{
	(void)device;
	return NULL;
}

void np2a_midi_sync(void)
{
}

void np2a_midi_frame(void)
{
}

void np2a_midi_stream_created(UINT rate)
{
	(void)rate;
}

void np2a_midi_stream_destroyed(void)
{
}

void np2a_midi_stream_restarted(void)
{
}

void np2a_midi_bind_streams(void)
{
}

UINT np2a_midi_active_voices(void)
{
	return 0;
}

void np2a_midi_volume_changed(void)
{
}

void np2a_midi_module_changed(void)
{
}

BOOL np2a_midi_soundfont_fd(int fd)
{
	(void)fd;
	return FALSE;
}

void np2a_midi_soundfont_changed(void)
{
}

np2a_soundfont *np2a_midi_soundfont_open(const char *path, np2a_soundfont_info *info)
{
	(void)path;
	if (info != NULL) {
		memset(info, 0, sizeof(*info));
	}
	return NULL;
}

void np2a_midi_soundfont_close(np2a_soundfont *sf)
{
	(void)sf;
}

np2a_result np2a_midi_install(np2a_soundfont *sf, np2a_soundfont_info *info)
{
	if (info != NULL) {
		memset(info, 0, sizeof(*info));
	}
	/* No handle exists in this build (np2a_soundfont_open gives NULL). */
	return (sf == NULL) ? NP2A_OK : NP2A_ERROR_FAILED;
}

void np2a_midi_status_fill(np2a_midi_status *out)
{
	(void)out;
}

void np2a_midi_debug_fill(np2a_debug_midi *out)
{
	(void)out;
}

void np2a_midi_debug_state_fill(np2a_debug_midi_state *out)
{
	(void)out;
}

#endif /* defined(NP2A_MIDI) */
