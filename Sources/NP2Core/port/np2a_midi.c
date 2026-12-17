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
 * registration. Everything here runs on the emulation thread.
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
#include <unistd.h>

#include <pccore.h>
#include <sound/sound.h>
#include <cbus/mpu98ii.h>
#include <cbus/smpu98.h>

#include <NeiroCore.h>

/* The _ex calls, borrowed file descriptors, NEIRO_MT32 and a mix that
   ignores NaN came with NeiroKit 0.4 and 0.5. 0.5.1 fixed the module
   setting Automatic: an MT-32 reset starts an MT-32 song even after a GM,
   GS or XG one (0.5.0 ignored it once a System On had chosen that mode). */
#if !defined(NEIRO_VERSION_MAJOR) || !defined(NEIRO_VERSION_PATCH) || \
    ((NEIRO_VERSION_MAJOR == 0) && \
     ((NEIRO_VERSION_MINOR < 5) || ((NEIRO_VERSION_MINOR == 5) && (NEIRO_VERSION_PATCH < 1))))
#error "np2a_midi.c needs NeiroKit 0.5.1 or later (Vendor/NeiroKit)"
#endif

/* The module settings (mpu98mod, smpuAmod, smpuBmod) are NeiroKit's profile
   numbers, which NeiroKit keeps stable (new ones are appended); a reordered
   NeiroProfile must not change what a saved value means. */
_Static_assert((NEIRO_AUTO == 0) && (NEIRO_GM == 1) && (NEIRO_SC55 == 2) && (NEIRO_SC55_MAP == 3) &&
	       (NEIRO_SC88 == 4) && (NEIRO_SC88_PRO == 5) && (NEIRO_XG == 6) && (NEIRO_MT32 == 7),
	       "np2a_midi.c: the module settings are NeiroProfile values");

#define NP2A_MIDI_UNITS		3
/* Host gain of every synthesizer at volume_V 128: NeiroKit's own default.
   Tune by ear against the FM boards (design slice 8). */
#define NP2A_MIDI_BASE_GAIN	0.5f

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
} MIDIUNIT;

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

static MIDIUNIT s_unit[NP2A_MIDI_UNITS] = {
	{{COMCONNECT_OFF, midi_read, midi_write, midi_writeretry, midi_blocktransfer, midi_blocktransfer,
	  midi_lastwritesuccess, midi_getstat, midi_msg, midi_release, 0, 0, 0}, 0, NULL, 0, FALSE, FALSE},
	{{COMCONNECT_OFF, midi_read, midi_write, midi_writeretry, midi_blocktransfer, midi_blocktransfer,
	  midi_lastwritesuccess, midi_getstat, midi_msg, midi_release, 0, 0, 0}, 1, NULL, 0, FALSE, FALSE},
	{{COMCONNECT_OFF, midi_read, midi_write, midi_writeretry, midi_blocktransfer, midi_blocktransfer,
	  midi_lastwritesuccess, midi_getstat, midi_msg, midi_release, 0, 0, 0}, 2, NULL, 0, FALSE, FALSE},
};

static NeiroBank *s_bank;
static np2a_soundfont_state s_soundfont;
static np2a_midi_problem s_problem;	/* why the bank or a synthesizer failed */
static char s_name[64];
static char s_detail[256];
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

static UINT8 module_setting(UINT n)
{
	const UINT8 v = (n == 0) ? np2a_midicfg.mpu98mod : (n == 1) ? np2a_midicfg.smpuAmod : np2a_midicfg.smpuBmod;
	return (v <= NEIRO_MT32) ? v : NEIRO_AUTO;
}

static float midi_gain(void)
{
	return NP2A_MIDI_BASE_GAIN * (float)np2cfg.vol_midi / 128.0f;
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
   NeiroKit message goes to s_detail, for diagnostics only. */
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

/* ---- synthesizers -------------------------------------------------------- */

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

/* Creates the unit's synthesizer when a bank is loaded and the stream
   exists: at the stream's rate, with the unit's module and the MIDI volume.
   On failure the unit stays connected and silent, and the status says why.
   The state of a saved machine (slice 4: NeiroKit's synthesizer snapshot,
   kept by COMMSG_GETFLAG and COMMSG_SETFLAG) is to be restored here, after
   the module is set. */
static void create_synth(MIDIUNIT *u)
{
	const UINT8 profile = module_setting(u->index);
	NeiroErrorInfo info;

	if ((u->synth != NULL) || (s_bank == NULL) || (s_rate == 0)) {
		return;
	}
	/* NeiroKit takes 8000..384000 Hz, which covers every rate of
	   sound_create(). Polyphony: no-wait mode renders everything, so keep
	   the worst case per synth bounded. */
	u->synth = neiro_synth_create_ex(s_bank, (double)s_rate, (s_rate <= 96000) ? 128 : 64, &info);
	if (u->synth == NULL) {
		set_problem(synth_problem(info.code), &info);
		return;
	}
	if (!neiro_synth_configure_ex(u->synth, profile, 0, NULL, 0, &info)) {
		set_problem(synth_problem(info.code), &info);
	}
	u->profile = profile;
	s_gain = midi_gain();
	neiro_synth_set_gain(u->synth, s_gain);
}

/* Brings one unit in line with the predicate: its connection, and a
   synthesizer while it is connected. Never registers a stream. */
static void sync_unit(UINT n)
{
	MIDIUNIT *u = &s_unit[n];
	const BOOL want = (board_enabled(n) && soundfont_chosen()) ? TRUE : FALSE;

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

/* ---- the SoundFont -------------------------------------------------------- */

static void close_soundfont(void)
{
	free_synths();
	if (s_bank != NULL) {
		neiro_bank_free(s_bank);
		s_bank = NULL;
	}
	s_soundfont = NP2A_SOUNDFONT_NONE;
	s_problem = NP2A_MIDI_PROBLEM_NONE;
	s_name[0] = '\0';
	s_detail[0] = '\0';
}

/* Loads the bank from an open file, read from byte 0, mapped read-only (a
   SoundFont can be gigabytes: never copied). NeiroKit neither closes nor
   moves fd and keeps its own mapping, so the caller may close it at once. */
static void load_bank_fd(int fd)
{
	NeiroErrorInfo info;

	s_bank = neiro_bank_open_fd(fd, NEIRO_BANK_MAPPED, &info);
	if (s_bank == NULL) {
		s_soundfont = NP2A_SOUNDFONT_UNUSABLE;
		set_problem(bank_problem(info.code), &info);
		return;
	}
	s_soundfont = NP2A_SOUNDFONT_LOADED;
	milstr_ncpy(s_name, (neiro_bank_name(s_bank) != NULL) ? neiro_bank_name(s_bank) : "", sizeof(s_name));
}

/* Opens sf2_file: an absolute path, or a name relative to the base
   directory. A file that cannot be used is a state, never an error. */
static void open_soundfont(void)
{
	char path[MAX_PATH];
	int fd;

	close_soundfont();
	if (!soundfont_chosen()) {
		return;
	}
	if (np2a_midicfg.sf2_file[0] == '/') {
		milstr_ncpy(path, np2a_midicfg.sf2_file, sizeof(path));
	} else {
		np2a_base_path(np2a_midicfg.sf2_file, path, sizeof(path));
	}
	/* The port opens the file itself, so a missing file is told from one
	   without access (errno), and NeiroKit reads the same descriptor a
	   sandboxed frontend would hand over (np2a_midi_soundfont_fd). */
	fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
	if (fd < 0) {
		const int e = errno;
		s_soundfont = ((e == ENOENT) || (e == ENOTDIR)) ? NP2A_SOUNDFONT_NOT_FOUND : NP2A_SOUNDFONT_NO_ACCESS;
		snprintf(s_detail, sizeof(s_detail), "%s", strerror(e));
		return;
	}
	load_bank_fd(fd);
	close(fd);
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

	if (u->com.connect == COMCONNECT_OFF) {
		return 0;
	}
	/* Real-time messages: NeiroKit ignores F8-FE and takes FF as a full
	   reset; NP2kai for Windows drops them before its backend too. */
	if (data >= 0xf8) {
		return 1;
	}
	if (u->synth != NULL) {
		/* A write right after a stream restart inside the frame comes
		   before the drain binds the streams. Then render up to now, so
		   the byte takes effect at its time. */
		np2a_sound_bind_host_streams();
		sound_sync();
		neiro_synth_write_port(u->synth, 0, data);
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

/*
 * MIDI panic (np2a_midi_panic) and the start of every state load send
 * COMMSG_MIDIRESET. As NP2kai for Windows, which sends only all-notes-off
 * for an unnamed module and the module's reset otherwise: with the module
 * at Automatic every voice is released and the setup stays; with an
 * explicit module the synthesizer is reset. COMMSG_GETFLAG and
 * COMMSG_SETFLAG return 0, so state files get no MIDI section yet; slice 4
 * answers them with the synthesizer's NeiroKit snapshot.
 */
static INTPTR midi_msg(COMMNG self, UINT msg, INTPTR param)
{
	MIDIUNIT *u = (MIDIUNIT *)self;

	(void)param;
	if ((msg != COMMSG_MIDIRESET) || (u->com.connect == COMCONNECT_OFF)) {
		return 0;
	}
	if (u->synth != NULL) {
		sound_sync();
		if (module_setting(u->index) == NEIRO_AUTO) {
			neiro_synth_release_notes(u->synth);
		} else {
			neiro_synth_reset(u->synth);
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
	close_soundfont();
	for (n = 0; n < NP2A_MIDI_UNITS; n++) {
		s_unit[n].com = s_template;
		s_unit[n].index = (UINT8)n;
		s_unit[n].synth = NULL;
		s_unit[n].profile = 0;
		s_unit[n].registered = FALSE;
		s_unit[n].mixed = FALSE;
	}
	s_rate = 0;
	s_bytes = 0;
	s_gain = 0.0f;
	open_soundfont();
}

void np2a_midi_terminate(void)
{
	close_soundfont();
	s_rate = 0;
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
		if ((u->synth == NULL) || (u->profile == profile)) {
			continue;
		}
		sound_sync();
		/* Configuring resets the synthesizer to the module's power-on
		   state. */
		if (!neiro_synth_configure(u->synth, profile, 0, NULL, 0)) {
			snprintf(s_detail, sizeof(s_detail), "The synthesizer rejected module %u.", (unsigned)profile);
		}
		u->profile = profile;
	}
}

BOOL np2a_midi_soundfont_fd(int fd)
{
	if ((fd < 0) || !soundfont_chosen()) {
		return FALSE;
	}
	if (any_synth()) {
		sound_sync();
	}
	close_soundfont();
	load_bank_fd(fd);
	np2a_midi_sync();
	return TRUE;
}

void np2a_midi_soundfont_changed(void)
{
	/* Render what the old synthesizers owe up to now, then let go of
	   them and of the old bank before the new file is opened. */
	if (any_synth()) {
		sound_sync();
	}
	open_soundfont();
	np2a_midi_sync();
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
	out->preset_count = (s_bank != NULL) ? (uint32_t)neiro_bank_preset_count(s_bank) : 0;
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

#else /* !defined(NP2A_MIDI) */

/* Builds without MIDI output: every MIDI port keeps the no-device handle. */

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

void np2a_midi_status_fill(np2a_midi_status *out)
{
	(void)out;
}

void np2a_midi_debug_fill(np2a_debug_midi *out)
{
	(void)out;
}

#endif /* defined(NP2A_MIDI) */
