/*
 * NP2A port layer: the C facade (NP2A.h). Drives the upstream core: machine
 * lifecycle, frames, drives, state files, messages and settings.
 *
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 */

#define NP2A_PORT_SOURCE 1
#include <compiler.h>
#include "np2a_port.h"

#include <os/lock.h>
#include <sys/stat.h>

#include <dosio.h>
#include <np2.h>
#include <ini.h>
#include <pccore.h>
#include <keystat.h>
#include <statsave.h>
#include <fontmng.h>
#include <joymng.h>
#include <mousemng.h>
#include <scrnmng.h>
#include <sysmng.h>
#include <taskmng.h>
#include <commng.h>
#include <fdd/diskdrv.h>
#include <fdd/sxsi.h>
#include <diskimage/fddfile.h>
#include <sound/s98.h>
#include <sound/sound.h>
#include <vram/scrndraw.h>
#if defined(SUPPORT_WAB)
#include <wab/wab.h>
#endif
#if defined(SUPPORT_CL_GD5430)
#include <wab/cirrus_vga_extern.h>
#endif

BOOL np2a_initialized;

static BOOL s_save_settings;
static UINT64 s_frames;
static UINT64 s_frames_since_reset;
static char s_base_dir[MAX_PATH];

/* ---- messages ----------------------------------------------------------- */

#define NP2A_MESSAGE_QUEUE	32

typedef struct {
	np2a_message_level level;
	char title[128];
	char text[1024];
} MESSAGE;

static os_unfair_lock s_msg_lock = OS_UNFAIR_LOCK_INIT;
static np2a_message_callback s_msg_callback;
static void *s_msg_context;
static MESSAGE s_msgs[NP2A_MESSAGE_QUEUE];
static UINT s_msg_head;
static UINT s_msg_count;

void np2a_set_message_callback(np2a_message_callback callback, void *context)
{
	os_unfair_lock_lock(&s_msg_lock);
	s_msg_callback = callback;
	s_msg_context = context;
	os_unfair_lock_unlock(&s_msg_lock);
}

void np2a_post_message(np2a_message_level level, const char *title, const char *text)
{
	np2a_message_callback cb;
	void *ctx;
	MESSAGE *m;

	os_unfair_lock_lock(&s_msg_lock);
	cb = s_msg_callback;
	ctx = s_msg_context;
	if (cb == NULL) {
		if (s_msg_count == NP2A_MESSAGE_QUEUE) {
			/* drop the oldest */
			s_msg_head = (s_msg_head + 1) % NP2A_MESSAGE_QUEUE;
			s_msg_count--;
		}
		m = &s_msgs[(s_msg_head + s_msg_count) % NP2A_MESSAGE_QUEUE];
		m->level = level;
		milstr_ncpy(m->title, title ? title : "", sizeof(m->title));
		milstr_ncpy(m->text, text ? text : "", sizeof(m->text));
		s_msg_count++;
	}
	os_unfair_lock_unlock(&s_msg_lock);
	if (cb != NULL) {
		cb(ctx, level, title ? title : "", text ? text : "");
	}
}

bool np2a_poll_message(np2a_message_level *level, char *title, size_t title_size,
		       char *text, size_t text_size)
{
	MESSAGE m;
	BOOL have = FALSE;

	os_unfair_lock_lock(&s_msg_lock);
	if (s_msg_count > 0) {
		m = s_msgs[s_msg_head];
		s_msg_head = (s_msg_head + 1) % NP2A_MESSAGE_QUEUE;
		s_msg_count--;
		have = TRUE;
	}
	os_unfair_lock_unlock(&s_msg_lock);
	if (!have) {
		return false;
	}
	if (level != NULL) {
		*level = m.level;
	}
	if ((title != NULL) && (title_size > 0)) {
		milstr_ncpy(title, m.title, (int)title_size);
	}
	if ((text != NULL) && (text_size > 0)) {
		milstr_ncpy(text, m.text, (int)text_size);
	}
	return true;
}

static void clear_messages(void)
{
	os_unfair_lock_lock(&s_msg_lock);
	s_msg_head = 0;
	s_msg_count = 0;
	os_unfair_lock_unlock(&s_msg_lock);
}

/* ---- configuration ------------------------------------------------------ */

void np2a_config_init(np2a_config *config)
{
	if (config == NULL) {
		return;
	}
	memset(config, 0, sizeof(*config));
	config->model = NP2A_MODEL_KEEP;
	config->memory_mb = UINT32_MAX;
	config->load_settings = true;
}

static BOOL valid_rate(uint32_t rate)
{
	switch (rate) {
	case 11025:
	case 22050:
	case 44100:
	case 48000:
	case 88200:
	case 96000:
		return TRUE;
	default:
		return FALSE;
	}
}

/*
 * Builds without fmgen (NP2A_FMGEN=0) still compile the core with
 * SUPPORT_FMGEN (see Package.swift) but contain no fmgen code, only the
 * no-ops in np2a_nofmgen.c, so the core must never switch fmgen on. The core
 * reads np2cfg.usefmgen in pccore_init() and pccore_reset(); state files do
 * not restore np2cfg.
 */
static void keep_fmgen_off(void)
{
#if defined(NP2A_WITHOUT_FMGEN)
	np2cfg.usefmgen = 0;
#endif
}

static void apply_config(const np2a_config *config)
{
	switch (config->model) {
	case NP2A_MODEL_VX:
		milstr_ncpy(np2cfg.model, "VX", sizeof(np2cfg.model));
		break;
	case NP2A_MODEL_VM:
		milstr_ncpy(np2cfg.model, "VM", sizeof(np2cfg.model));
		break;
	case NP2A_MODEL_EPSON:
		milstr_ncpy(np2cfg.model, "EPSON", sizeof(np2cfg.model));
		break;
	default:
		break;
	}
	if (config->cpu_multiplier != 0) {
		np2cfg.multiple = config->cpu_multiplier;
	}
	if (config->memory_mb != UINT32_MAX) {
		np2cfg.EXTMEM = (UINT16)MIN(config->memory_mb, 0xffffu);
	}
	if (config->sample_rate != 0) {
		np2cfg.samplingrate = config->sample_rate;
	}
}

/* ---- lifecycle ---------------------------------------------------------- */

np2a_result np2a_initialize(const np2a_config *config)
{
	struct stat sb;
	size_t len;

	if ((config == NULL) || (config->base_dir == NULL) || (config->base_dir[0] == '\0')) {
		return NP2A_ERROR_INVALID_ARGUMENT;
	}
	if ((config->model < NP2A_MODEL_KEEP) || (config->model > NP2A_MODEL_EPSON)) {
		return NP2A_ERROR_INVALID_ARGUMENT;
	}
	if ((config->sample_rate != 0) && !valid_rate(config->sample_rate)) {
		return NP2A_ERROR_INVALID_ARGUMENT;
	}
	if (np2a_initialized) {
		return NP2A_ERROR_STATE;
	}
	len = strlen(config->base_dir);
	if (len + 32 >= sizeof(s_base_dir)) {
		return NP2A_ERROR_INVALID_ARGUMENT;
	}
	if ((stat(config->base_dir, &sb) != 0) || !S_ISDIR(sb.st_mode)) {
		return NP2A_ERROR_IO;
	}
	milstr_ncpy(s_base_dir, config->base_dir, sizeof(s_base_dir));
	file_setseparator(s_base_dir, sizeof(s_base_dir));

	np2a_clock_init(config->deterministic ? TRUE : FALSE);
	dosio_init();
	file_setcd(s_base_dir);
	initgetfile(modulefile, sizeof(modulefile));

	pccore_setdefault();
	memset(&np2oscfg, 0, sizeof(np2oscfg));
	if (config->load_settings) {
		initload();
	}
	apply_config(config);
	keep_fmgen_off();
	s_save_settings = config->save_settings ? TRUE : FALSE;

	clear_messages();
	np2a_input_init();
	np2a_sound_init();
	np2a_scrn_init();

	TRACEINIT();
	fontmng_init();
	keystat_initialize();
	joymng_initialize();
	mousemng_initialize();
	scrnmng_initialize();
	if (scrnmng_create(0) != SUCCESS) {
		fontmng_term();
		dosio_term();
		return NP2A_ERROR_FAILED;
	}
	commng_initialize();
	sysmng_initialize();
	taskmng_initialize();
	pccore_init();
	S98_init();
#if defined(SUPPORT_WAB)
	np2wab_init();
#endif
#if defined(SUPPORT_CL_GD5430)
	pc98_cirrus_vga_init();
#endif
	scrndraw_redraw();
	pccore_reset();

	s_frames = 0;
	s_frames_since_reset = 0;
	np2a_initialized = TRUE;
	return NP2A_OK;
}

void np2a_terminate(void)
{
	if (!np2a_initialized) {
		return;
	}
	pccore_cfgupdate();
	if (s_save_settings) {
		initsave();
	}
#if defined(SUPPORT_CL_GD5430)
	pc98_cirrus_vga_shutdown();
#endif
#if defined(SUPPORT_WAB)
	np2wab_shutdown();
#endif
	pccore_term();
	S98_trash();
	np2a_sound_term();
	sysmng_deinitialize();
	scrnmng_destroy();
	np2a_scrn_term();
	joymng_deinitialize();
	fontmng_term();
	TRACETERM();
	dosio_term();
	np2a_input_term();
	np2a_initialized = FALSE;
}

bool np2a_is_initialized(void)
{
	return np2a_initialized ? true : false;
}

void np2a_reset(void)
{
	if (!np2a_initialized) {
		return;
	}
	pccore_cfgupdate();
	keep_fmgen_off();
	pccore_reset();
	np2a_sysmng_reset();
	s_frames_since_reset = 0;
}

void np2a_run_frame(void)
{
	UINT32 clocks;

	if (!np2a_initialized) {
		return;
	}
	np2a_input_apply();
	np2a_clock_frame_begin();
	pccore_exec(TRUE);
	clocks = np2a_clock_frame_end();
	np2a_sound_drain(clocks);
	np2a_sysmng_frame();
	s_frames++;
	s_frames_since_reset++;
}

uint64_t np2a_frame_count(void)
{
	return s_frames;
}

const char *np2a_core_version(void)
{
	return NP2KAI_GIT_TAG " " NP2KAI_GIT_HASH;
}

/* ---- video -------------------------------------------------------------- */

np2a_result np2a_get_framebuffer(np2a_framebuffer *fb)
{
	if (fb == NULL) {
		return NP2A_ERROR_INVALID_ARGUMENT;
	}
	if (!np2a_initialized) {
		memset(fb, 0, sizeof(*fb));
		return NP2A_ERROR_STATE;
	}
	np2a_scrn_get(fb);
	return (fb->pixels != NULL) ? NP2A_OK : NP2A_ERROR_FAILED;
}

/* ---- audio -------------------------------------------------------------- */

uint32_t np2a_audio_sample_rate(void)
{
	return np2a_sound_rate();
}

size_t np2a_audio_pull(int16_t *dst, size_t frames)
{
	if ((dst == NULL) || (frames == 0)) {
		return 0;
	}
	return np2a_sound_pull(dst, frames);
}

size_t np2a_audio_available(void)
{
	return np2a_sound_available();
}

size_t np2a_audio_capacity(void)
{
	return np2a_sound_capacity();
}

/* ---- drives ------------------------------------------------------------- */

np2a_result np2a_fdd_insert(int drive, const char *path, bool read_only)
{
	if ((drive < 0) || (drive >= NP2A_FDD_COUNT) || (path == NULL) || (path[0] == '\0')) {
		return NP2A_ERROR_INVALID_ARGUMENT;
	}
	if (!np2a_initialized) {
		return NP2A_ERROR_STATE;
	}
	if (strlen(path) >= MAX_PATH) {
		return NP2A_ERROR_INVALID_ARGUMENT;
	}
	if (file_attr(path) == -1) {
		return NP2A_ERROR_IO;
	}
	if (s_frames_since_reset == 0) {
		diskdrv_readyfdd((REG8)drive, path, read_only ? 1 : 0);
	} else {
		diskdrv_setfdd((REG8)drive, path, read_only ? 1 : 0);
	}
	return NP2A_OK;
}

np2a_result np2a_fdd_eject(int drive)
{
	if ((drive < 0) || (drive >= NP2A_FDD_COUNT)) {
		return NP2A_ERROR_INVALID_ARGUMENT;
	}
	if (!np2a_initialized) {
		return NP2A_ERROR_STATE;
	}
	diskdrv_setfdd((REG8)drive, NULL, 0);
	return NP2A_OK;
}

np2a_result np2a_hdd_set(np2a_hdd_slot slot, const char *path)
{
	BOOL valid = (((UINT)slot <= 0x03) || (((UINT)slot >= 0x20) && ((UINT)slot <= 0x23))) ? TRUE : FALSE;

	if (!valid) {
		return NP2A_ERROR_INVALID_ARGUMENT;
	}
	if (!np2a_initialized) {
		return NP2A_ERROR_STATE;
	}
	if ((path != NULL) && (path[0] != '\0')) {
		if (strlen(path) >= MAX_PATH) {
			return NP2A_ERROR_INVALID_ARGUMENT;
		}
		if (file_attr(path) == -1) {
			return NP2A_ERROR_IO;
		}
		diskdrv_setsxsi((REG8)slot, path);
	} else {
		diskdrv_setsxsi((REG8)slot, NULL);
	}
	return NP2A_OK;
}

uint32_t np2a_drive_status(void)
{
	if (!np2a_initialized) {
		return 0;
	}
	return np2a_sysmng_drive_status();
}

/* ---- state -------------------------------------------------------------- */

np2a_result np2a_state_save(const char *path)
{
	int ret;
	if ((path == NULL) || (path[0] == '\0') || (strlen(path) >= MAX_PATH)) {
		return NP2A_ERROR_INVALID_ARGUMENT;
	}
	if (!np2a_initialized) {
		return NP2A_ERROR_STATE;
	}
	/* statsave_save() only records the request (other ports carry it out
	   between frames); this is between frames, so carry it out now. */
	statsave_save(path);
	ret = statsave_save_d();
	g_u8ControlState = 0;
	/* Restart the sound stream as statsave_load_d() does, so that running on
	   from here and running on after loading this state produce the same
	   samples. This drops the samples of the current partial chunk (at most
	   NP2A_SOUND_CHUNK frames). */
	sound_reset();
	return (ret == STATFLAG_SUCCESS) ? NP2A_OK : NP2A_ERROR_IO;
}

np2a_result np2a_state_load(const char *path)
{
	char info[1024];
	int ret;
	if ((path == NULL) || (path[0] == '\0') || (strlen(path) >= MAX_PATH)) {
		return NP2A_ERROR_INVALID_ARGUMENT;
	}
	if (!np2a_initialized) {
		return NP2A_ERROR_STATE;
	}
	if (file_attr(path) == -1) {
		return NP2A_ERROR_IO;
	}
	ret = statsave_check(path, info, sizeof(info));
	if (ret & ~(STATFLAG_DISKCHG | STATFLAG_VERCHG | STATFLAG_WARNING)) {
		return NP2A_ERROR_FAILED;
	}
#if defined(NP2A_WITHOUT_FMGEN)
	np2a_nofmgen_state_seen = 0;
#endif
	/* statsave_load() only records the request; see np2a_state_save(). */
	statsave_load(path);
	ret = statsave_load_d();
	g_u8ControlState = 0;
#if defined(NP2A_WITHOUT_FMGEN)
	if (np2a_nofmgen_state_seen || enable_fmgen) {
		/*
		 * The state comes from a build that used fmgen. This build cannot
		 * restore the fmgen chip data, and the OPNA records have been
		 * misread, so restart the machine rather than run from that state.
		 */
		keep_fmgen_off();
		pccore_reset();
		np2a_sysmng_reset();
		s_frames_since_reset = 0;
		np2a_post_message(NP2A_MESSAGE_ERROR, "State load",
		                  "The state was saved with fmgen, which this build does not include. The machine was reset.");
		return NP2A_ERROR_FAILED;
	}
#endif
	if (ret == STATFLAG_FAILURE) {
		return NP2A_ERROR_FAILED;
	}
	scrndraw_redraw();
	np2a_scrn_init();
	return NP2A_OK;
}

/* ---- settings ----------------------------------------------------------- */

size_t np2a_setting_count(void)
{
	return np2a_ini_count();
}

const char *np2a_setting_key(size_t index)
{
	return np2a_ini_key(index);
}

np2a_result np2a_setting_get(const char *key, char *buf, size_t buf_size)
{
	if ((key == NULL) || (buf == NULL) || (buf_size == 0)) {
		return NP2A_ERROR_INVALID_ARGUMENT;
	}
	return (np2a_ini_get(key, buf, buf_size) == SUCCESS) ? NP2A_OK : NP2A_ERROR_INVALID_ARGUMENT;
}

np2a_result np2a_setting_set(const char *key, const char *value)
{
	if ((key == NULL) || (value == NULL)) {
		return NP2A_ERROR_INVALID_ARGUMENT;
	}
	return (np2a_ini_set(key, value) == SUCCESS) ? NP2A_OK : NP2A_ERROR_INVALID_ARGUMENT;
}

np2a_result np2a_settings_save(void)
{
	char path[MAX_PATH];
	if (!np2a_initialized) {
		return NP2A_ERROR_STATE;
	}
	pccore_cfgupdate();
	initsave();
	initgetfile(path, sizeof(path));
	return (file_attr(path) != -1) ? NP2A_OK : NP2A_ERROR_IO;
}
