/*
 * NP2A port layer: the C facade (NP2A.h). Drives the upstream core: machine
 * lifecycle, frames, drives, state files, messages and settings.
 *
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 */

#define NP2A_PORT_SOURCE 1
#include <compiler.h>
#include "np2a_port.h"
#if defined(NP2A_RS)
#include "../rs/runtime.h"
#include "../rs/rs_display.h"
#include "../rs/rs_mp.h"
#include "../rs/boost.h"
#include "../rs/file_timing.h"
#include "../rs/clip.h"
#include "../rs/ntshare.h"
#endif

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
#include <fdd/newdisk.h>
#include <cpucore.h>
#include <sound/s98.h>
#include <sound/sound.h>
#include <sound/fmboard.h>
#include <sound/beep.h>
#include <fdd/fdd_mtr.h>
#include <wab/wab_rly.h>
#if defined(SUPPORT_IDEIO)
#include <cbus/ideio.h>
#include <nevent.h>
/* The pending CD is kept outside the saved machine, in fdd/sxsi.c. */
extern char cdchange_flag;
extern REG8 cdchange_drv;
extern OEMCHAR cdchange_fname[MAX_PATH];
#endif
#include <io/iocore.h>
#include <font/font.h>
#include <vram/palettes.h>
#include <vram/scrndraw.h>
#include <vram/dispsync.h>
#include <sound/tms3631.h>
#include <np2_ymfm.h>
#include <math.h>
#include <timemng.h>
#include <calendar.h>
#include <generic/hostdrvs.h>
#include <io/serial.h>
#include <cbus/mpu98ii.h>
#include <cbus/smpu98.h>
#include <cbus/pc9861k.h>
#if defined(SUPPORT_WAB)
#include <wab/wab.h>
#endif
#if defined(SUPPORT_CL_GD5430)
#include <wab/cirrus_vga_extern.h>
#endif

BOOL np2a_initialized;

/* Per core. Neither the settings dictionary nor the ROM directory can tell
   us which images passed the device and size checks at the last reset. */
static uint32_t s_loaded_roms;

void np2a_rom_record(enum np2a_rom_event event)
{
	switch (event) {
	case NP2A_EVENT_RESET: s_loaded_roms &= NP2A_LOADED_FONT; break;
	case NP2A_EVENT_BIOS: s_loaded_roms |= NP2A_LOADED_BIOS; break;
	case NP2A_EVENT_IDE: s_loaded_roms |= NP2A_LOADED_IDE; break;
	case NP2A_EVENT_SOUND: s_loaded_roms |= NP2A_LOADED_SOUND; break;
	case NP2A_EVENT_SCSI: s_loaded_roms |= NP2A_LOADED_SCSI; break;
	case NP2A_EVENT_GPIB: s_loaded_roms |= NP2A_LOADED_GPIB; break;
	case NP2A_EVENT_PCI: s_loaded_roms |= NP2A_LOADED_PCI; break;
	case NP2A_EVENT_FONT: s_loaded_roms |= NP2A_LOADED_FONT; break;
	case NP2A_EVENT_FONT_NONE: s_loaded_roms &= ~NP2A_LOADED_FONT; break;
	}
}

uint32_t np2a_loaded_roms(void)
{
	if (!np2a_initialized) return 0;
	if (s_loaded_roms & NP2A_LOADED_RESTORED) return NP2A_LOADED_RESTORED;
	return s_loaded_roms;
}
UINT32 np2a_msgbox_count;

static void clear_exit_requests(void);
static void eject_all_floppies(void);
static BOOL finish_floppy_changes(void);
static void cancel_cd_change(void);
static BOOL finish_cd_change(void);

static BOOL s_save_settings;
static UINT64 s_frames;
static UINT64 s_frames_since_reset;
static BOOL s_pending_read_only[NP2A_FDD_COUNT];
static char s_base_dir[MAX_PATH];
static char s_rom_dir[MAX_PATH];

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
 * The core reads np2cfg.samplingrate not only in sound_init(), which creates
 * the sound stream at that rate (at launch, and at a reset only when
 * soundrenewal is set), but also whenever it creates a sound chip: fmgen's
 * opna_reset() at every reset and the OPL3 boards at every reset and state
 * load. A chip created at another rate than the stream's plays off pitch by
 * the ratio of the two. So SampleHz edits np2a_sample_rate_setting, and only
 * np2a_reset() copies it to np2cfg.samplingrate, together with restarting the
 * stream: np2cfg.samplingrate equals the stream's rate at all other times,
 * guest-initiated resets and state loads included.
 */
UINT32 np2a_sample_rate_setting;

/* Applies the SampleHz setting; an unusable value becomes fallback. */
static void apply_sample_rate_setting(UINT32 fallback)
{
	if (!valid_rate(np2a_sample_rate_setting)) {
		np2a_sample_rate_setting = fallback;
	}
	np2cfg.samplingrate = np2a_sample_rate_setting;
}

/*
 * Sound board IDs of the Sound Blaster 16 boards: upstream's SOUNDID_SB16
 * ... SOUNDID_PC_9801_86_118_SB16 (pccore.h), which exist only with
 * SUPPORT_SOUND_SB16. Builds without it (NP2A_SB16=0) compile none of the
 * SB16 code; upstream treats these IDs as "no board" there.
 */
#define NP2A_SOUNDID_SB16_FIRST	0x41
#define NP2A_SOUNDID_SB16_LAST	0x46
#if defined(SUPPORT_SOUND_SB16)
_Static_assert((SOUNDID_SB16 == NP2A_SOUNDID_SB16_FIRST) &&
               (SOUNDID_PC_9801_86_WSS_SB16 == 0x42) && (SOUNDID_WSS_SB16 == 0x43) &&
               (SOUNDID_PC_9801_86_SB16 == 0x44) && (SOUNDID_PC_9801_118_SB16 == 0x45) &&
               (SOUNDID_PC_9801_86_118_SB16 == NP2A_SOUNDID_SB16_LAST),
               "upstream's Sound Blaster 16 sound IDs changed");
#else
/* Marks objects of builds without the Sound Blaster 16 emulation;
   Scripts/check-licenses checks that they contain none of its code. */
extern const char np2a_built_without_sb16;
const char np2a_built_without_sb16 = 1;
#endif

#if !defined(SUPPORT_FMGEN)
/* Checked against the actual symbols in both core objects. */
extern const char np2a_built_without_fmgen;
const char np2a_built_without_fmgen = 1;
#endif

static BOOL is_sb16_board(UINT8 sound_id)
{
	return ((sound_id >= NP2A_SOUNDID_SB16_FIRST) && (sound_id <= NP2A_SOUNDID_SB16_LAST)) ? TRUE : FALSE;
}

bool np2a_has_feature(np2a_feature feature)
{
	switch (feature) {
	case NP2A_FEATURE_RS:
#if defined(NP2A_RS)
		return true;
#else
		return false;
#endif
	case NP2A_FEATURE_FMGEN:
#if !defined(SUPPORT_FMGEN)
		return false;
#else
		return true;
#endif
	case NP2A_FEATURE_SB16:
#if defined(SUPPORT_SOUND_SB16)
		return true;
#else
		return false;
#endif
	case NP2A_FEATURE_MIDI:
#if defined(NP2A_MIDI)
		return true;
#else
		return false;
#endif
	default:
		return false;
	}
}

np2a_core_kind np2a_core_kind_get(void)
{
#if defined(CPUCORE_IA32)
	return NP2A_CORE_PC9821;
#else
	return NP2A_CORE_PC9801;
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
#if defined(SUPPORT_LARGE_MEMORY)
		np2cfg.EXTMEM = (UINT16)MIN(config->memory_mb, 0xffffu);
#else
		/* An 8-bit field: store the PC-9801 core's cap rather than let a
		   larger value wrap (256 would be 0 MB, 4000 would be 160). */
		np2cfg.EXTMEM = (UINT8)MIN(config->memory_mb, NP2A_I286_EXTMEM_MAX);
#endif
	}
	if (config->sample_rate != 0) {
		np2a_sample_rate_setting = config->sample_rate;
	}
}

/* diskdrv_hddbind() only binds the configured units (patch 0004). State
   files can still contain all eight units, so disconnect any extras after
   statsave_load_d(), which opens images independently of the configuration. */
static void disconnect_phantom_scsi_units(void)
{
#if defined(SUPPORT_SCSI)
	UINT i;

	for (i = NELEMENTS(np2cfg.scsihdd); i < SCSIHDD_MAX; i++) {
		const REG8 drv = (REG8)(SXSIDRV_SCSI + i);
		SXSIDEV sxsi = sxsi_getptr(drv);

		if ((sxsi != NULL) && ((sxsi->devtype != SXSIDEV_NC) || (sxsi->flag != 0))) {
			sxsi_devclose(drv);
			sxsi_setdevtype(drv, SXSIDEV_NC);
		}
	}
#endif
}

/*
 * DIP and memory switch edits. The guest changes both (the memory switches
 * live in guest memory, the DIP switches in pccore.dipsw), and
 * pccore_cfgupdate() copies the guest's values into np2cfg before a save,
 * a reset and termination, and inside pccore_exec() before a reset the guest
 * starts. An edit through np2a_setting_set() is kept here until np2a_reset()
 * applies it, and put back into np2cfg after every pccore_cfgupdate(), so it
 * is what np2a.ini gets until then. A reset the guest starts runs with the
 * guest's values; the edit stays pending for the next np2a_reset().
 */
static UINT8 s_pending_dipsw[NELEMENTS(np2cfg.dipsw)];
static UINT8 s_pending_memsw[NELEMENTS(np2cfg.memsw)];
static BOOL s_dipsw_pending;
static BOOL s_memsw_pending;

static void clear_pending_switches(void)
{
	s_dipsw_pending = FALSE;
	s_memsw_pending = FALSE;
}

static void restore_pending_switches(void)
{
	if (s_dipsw_pending) {
		memcpy(np2cfg.dipsw, s_pending_dipsw, sizeof(np2cfg.dipsw));
	}
	if (s_memsw_pending) {
		memcpy(np2cfg.memsw, s_pending_memsw, sizeof(np2cfg.memsw));
	}
}

/* pccore_cfgupdate() that keeps pending switch edits. */
static void update_config(void)
{
	pccore_cfgupdate();
	restore_pending_switches();
}

/* ---- lifecycle ---------------------------------------------------------- */

np2a_result np2a_initialize(const np2a_config *config)
{
	return np2a_initialize_with_soundfont(config, NULL);
}

np2a_result np2a_initialize_with_soundfont(const np2a_config *config, const char *soundfont)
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
#if defined(NP2A_MIDI)
	if ((soundfont != NULL) && (strlen(soundfont) >= sizeof(np2a_midicfg.sf2_file))) {
		return NP2A_ERROR_INVALID_ARGUMENT;
	}
#else
	(void)soundfont;
#endif
	len = strlen(config->base_dir);
	if (len + 32 >= sizeof(s_base_dir)) {
		return NP2A_ERROR_INVALID_ARGUMENT;
	}
	if ((stat(config->base_dir, &sb) != 0) || !S_ISDIR(sb.st_mode)) {
		return NP2A_ERROR_IO;
	}
	if ((config->rom_dir != NULL) && (config->rom_dir[0] != '\0')) {
		if (strlen(config->rom_dir) + 32 >= sizeof(s_rom_dir)) {
			return NP2A_ERROR_INVALID_ARGUMENT;
		}
		if ((stat(config->rom_dir, &sb) != 0) || !S_ISDIR(sb.st_mode)) {
			return NP2A_ERROR_IO;
		}
		milstr_ncpy(s_rom_dir, config->rom_dir, sizeof(s_rom_dir));
	} else {
		milstr_ncpy(s_rom_dir, config->base_dir, sizeof(s_rom_dir));
	}
	milstr_ncpy(s_base_dir, config->base_dir, sizeof(s_base_dir));
	file_setseparator(s_base_dir, sizeof(s_base_dir));
	file_setseparator(s_rom_dir, sizeof(s_rom_dir));

	np2a_clock_init(config->deterministic ? TRUE : FALSE);
	dosio_init();
	/* The core looks files up by name relative to the "current directory"
	   (file_getcd): that is the ROM directory. np2a.ini is in the base
	   directory (np2a_base_path). */
	file_setcd(s_rom_dir);
	initgetfile(modulefile, sizeof(modulefile));

	np2a_ini_setdefault();
	np2a_sample_rate_setting = np2cfg.samplingrate;
	memset(&np2oscfg, 0, sizeof(np2oscfg));
	memset(&np2a_midicfg, 0, sizeof(np2a_midicfg));
	clear_pending_switches();
	clear_exit_requests();
	if (config->load_settings) {
		initload();
		/* A hand-edited np2a.ini may hold values out of range. */
		np2a_ini_sanitize();
	}
	apply_config(config);
#if defined(NP2A_MIDI)
	/* commng_initialize opens this bank. Do not first load the other
	   machine's stale path or allocate two copies of the same bank. */
	if (soundfont != NULL) {
		milstr_ncpy(np2a_midicfg.sf2_file, soundfont, sizeof(np2a_midicfg.sf2_file));
	}
#endif
	/* An np2a.ini edited by hand can hold any SampleHz; the core would run
	   without sound at a rate sound_create() rejects. */
	apply_sample_rate_setting(44100);
	s_save_settings = config->save_settings ? TRUE : FALSE;

	clear_messages();
	np2a_input_init();
	np2a_joystick_set(false, 0);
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
#if defined(NP2A_RS)
	rs_start(config->deterministic);
#endif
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
	np2a_sound_bind_host_streams();

	s_frames = 0;
	s_frames_since_reset = 0;
	np2a_initialized = TRUE;
	return NP2A_OK;
}

void np2a_set_save_on_terminate(bool save)
{
	if (np2a_initialized) {
		s_save_settings = save ? TRUE : FALSE;
	}
}

void np2a_terminate(void)
{
	if (!np2a_initialized) {
		return;
	}
	update_config();
	if (s_save_settings) {
		initsave();
	}
#if defined(SUPPORT_CL_GD5430)
	pc98_cirrus_vga_shutdown();
#endif
#if defined(SUPPORT_WAB)
	np2wab_shutdown();
#endif
	/* pccore_term ejects the media but not diskdrv's delayed insertions.
	   Those static timers would run again in the next machine. */
	eject_all_floppies();
	cancel_cd_change();
	pccore_term();
#if defined(NP2A_RS)
	rs_stop();
	rs_clip_reset(&rs_clip, false);
	rs_nt_stop();
#endif
	/* After pccore_term(): its sound_term() freed the synthesizers, and the
	   boards' destructors have released their MIDI handles. */
	np2a_midi_terminate();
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

np2a_result np2a_rs_select(np2a_rs_backend mode)
{
#if defined(NP2A_RS)
	_Static_assert((int)NP2A_RS_AUTOMATIC == RS_AUTO && (int)NP2A_RS_PORTABLE == RS_PORTABLE &&
	    (int)NP2A_RS_VM_TSO == RS_VM_TSO && (int)NP2A_RS_VM_ARM == RS_VM_ARM &&
	    (int)NP2A_RS_TURBO == RS_TURBO, "RS backend ABI");
	if (!np2a_initialized) {
		return NP2A_ERROR_STATE;
	}
	if ((unsigned)mode > RS_TURBO) {
		return NP2A_ERROR_INVALID_ARGUMENT;
	}
	rs_select((unsigned)mode);
	return NP2A_OK;
#else
	(void)mode;
	return NP2A_ERROR_STATE;
#endif
}

np2a_result np2a_rs_processors(uint32_t count)
{
#if defined(NP2A_RS)
	if (!np2a_initialized) return NP2A_ERROR_STATE;
	if (!rs_valid_count(count)) return NP2A_ERROR_INVALID_ARGUMENT;
	rs_mp_requested = count;
	return NP2A_OK;
#else
	(void)count;
	return NP2A_ERROR_STATE;
#endif
}

bool np2a_rs_share_folder(const char *folder)
{
#if defined(NP2A_RS)
	return np2a_initialized && rs_nt_authorize(folder);
#else
	(void)folder;
	return false;
#endif
}

bool np2a_rs_text_send(uint32_t session, const uint8_t *text, uint32_t bytes)
{
#if defined(NP2A_RS)
	return np2a_initialized && rs_clip_send(&rs_clip, session, text, bytes);
#else
	(void)session;
	(void)text;
	(void)bytes;
	return false;
#endif
}

bool np2a_rs_text_receive(uint32_t session, uint32_t generation, uint8_t *text, uint32_t bytes)
{
#if defined(NP2A_RS)
	return np2a_initialized && rs_clip_receive(&rs_clip, session, generation, text, bytes);
#else
	(void)session;
	(void)generation;
	(void)text;
	(void)bytes;
	return false;
#endif
}

np2a_result np2a_rs_get_status(np2a_rs_status *out)
{
	if (!out) {
		return NP2A_ERROR_INVALID_ARGUMENT;
	}
	*out = (np2a_rs_status){0};
#if defined(NP2A_RS)
	if (np2a_initialized) {
		const RSRuntime *s = &rs_runtime;
		*out = (np2a_rs_status){
			.requested = (np2a_rs_backend)s->mode, .jit = s->jit, .vm = s->vm, .tso = s->tso,
			.decoded = s->decoded, .scalar = s->scalar, .assists = s->assists, .boundary = s->boundary,
			.compiled = s->compiled, .runs = s->runs, .iterations = s->iterations,
			.memory_runs = s->memory_runs, .rejected = s->rejected, .virtual_runs = s->virtual_runs,
			.virtual_errors = s->virtual_errors, .virtual_memory_runs = s->virtual_memory_runs,
			.apic_present = rs_apic_active, .requested_cpus = rs_mp_requested, .processors = rs_mp_count, .online_mask = rs_mp_online(),
			.starts = rs_mp_starts, .slices = rs_mp_slices, .ipis = rs_mp_ipis,
			.batches = s->batches, .parallel = s->parallel, .jobs = s->jobs,
			.conflicts = s->conflicts, .user_batches = s->user_batches,
			.user_parallel = s->user_parallel, .peak = s->peak,
			.boost = rs_boost.active ? rs_boost_ratio(rs_boost.next_cost) : 0,
			.boost_saved = rs_boost.saved, .boost_limited = rs_boost.limited,
			.text_session = rs_clip.enabled ? rs_clip.session : 0,
			.text_limit = rs_clip.limit, .text_pending = rs_clip.offered,
			.text_received = rs_clip.received, .text_bytes = rs_clip.incoming_size
		};
		return NP2A_OK;
	}
#endif
	return NP2A_ERROR_STATE;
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
	update_config();
	/*
	 * Redo what upstream does only in pccore_init(), so that a reset applies
	 * the settings and ROM-folder files as a relaunch does:
	 * - the sound stream and generators: soundrenewal makes pccore_reset()
	 *   run sound_term() and sound_init(), at the SampleHz setting, with the
	 *   volumes and seek sound settings, and reloading the rhythm samples
	 *   (2608_*.wav);
	 * - the font: the ROM folder's font.rom or other font files (gaiji
	 *   included, as at a launch);
	 * - the LCD palette (LCD_MODE, BG_COLOR, FG_COLOR) and the skip-line
	 *   brightness table (skplight).
	 * bios.rom, sound.rom, ide.rom and key.txt are read by pccore_reset()
	 * itself.
	 */
	apply_sample_rate_setting(np2cfg.samplingrate);
	soundrenewal = 1;
	font_initialize();
	font_load(np2cfg.fontfile, TRUE, np2cfg.fontface);
	pal_makelcdpal();
	pal_makeskiptable();
	finish_floppy_changes();
	finish_cd_change();
	pccore_reset();
	np2a_sound_bind_host_streams();
	/* The reset applied any pending DIP and memory switch edit. */
	clear_pending_switches();
	/* ... and does what a pending exit() waited for. */
	np2a_exit_pending = FALSE;
	np2a_sysmng_reset();
	/* Frames queued before the reset may be at the old rate. */
	np2a_sound_discard();
	s_frames_since_reset = 0;
}

/*
 * exit() of upstream C code (compiler.h maps it here). Upstream ends the
 * process on errors it cannot handle; NP2A records the request and returns,
 * so the code after the call runs on (in cbus/ideio.c's panic(), the command
 * is dropped), and the machine is reset once the frame is over, as the CPU
 * core does on a panic (IA32_REBOOT_ON_PANIC). Until then np2a_port_msgbox()
 * drops messages, so a guest that repeats the command in a loop posts one.
 * The message the upstream code posted just before (ide_panic) is what the
 * app shows, and "Machine reset" follows as info; without one, "Machine
 * reset" is an error.
 */
BOOL np2a_exit_pending;
static BOOL s_exit_after_msgbox;
static int s_exit_status;
static char s_exit_where[128];
static UINT32 s_exit_count;
static UINT32 s_msgbox_mark;

void np2a_port_exit(int status, const char *file, int line)
{
	if (np2a_exit_pending) {
		/* The guest repeated it before the end of the frame. */
		s_exit_count++;
		return;
	}
	snprintf(s_exit_where, sizeof(s_exit_where), "%s:%d", (file != NULL) ? file : "?", line);
	s_exit_status = status;
	s_exit_after_msgbox = (np2a_msgbox_count != s_msgbox_mark) ? TRUE : FALSE;
	np2a_exit_pending = TRUE;
	s_exit_count++;
}

/* Forgets the exit() calls (a new core: tests start several in a process). */
static void clear_exit_requests(void)
{
	np2a_exit_pending = FALSE;
	s_exit_after_msgbox = FALSE;
	s_exit_status = 0;
	s_exit_where[0] = '\0';
	s_exit_count = 0;
	s_msgbox_mark = np2a_msgbox_count;
}

/* Resets the machine for an exit() of the frame or debug call just run. */
static void handle_exit_request(void)
{
	char text[192];

	if (!np2a_exit_pending) {
		return;
	}
	np2a_exit_pending = FALSE;
	finish_cd_change();
	pccore_reset();
	np2a_sound_bind_host_streams();
	np2a_sysmng_reset();
	s_frames_since_reset = 0;
	snprintf(text, sizeof(text), "exit(%d) at %s", s_exit_status, s_exit_where);
	np2a_post_message(s_exit_after_msgbox ? NP2A_MESSAGE_INFO : NP2A_MESSAGE_ERROR, "Machine reset", text);
}

void np2a_run_frame(void)
{
	UINT32 clocks;

	if (!np2a_initialized) {
		return;
	}
	/* An exit() requested between frames (np2a_debug_io_out8). */
	handle_exit_request();
	s_msgbox_mark = np2a_msgbox_count;
#if defined(NP2A_RS)
	bool timed = rs_nd2.display_event != NULL;
	if (timed) rs_nd2.display_event(&rs_nd2, ND2_CORE_ENTER, 0);
	uint64_t start = 0;
	/* During silent fast forward spend host headroom advancing the
	   whole machine. Reconsider CPU-only headroom at normal speed. */
	bool boost = rs_runtime.mode == RS_TURBO && !(np2a_sound_output_epoch() & 1u);
	if (rs_runtime.mode == RS_TURBO && !boost && rs_boost.active) rs_boost_suspend();
	if (boost) {
		start = np2a_clock_emulated_ns();
		rs_turbo_begin();
	}
	nd2_frame_begin(&rs_nd2);
#endif
	np2a_input_apply();
	np2a_clock_frame_begin();
	/* The MIDI ports follow the SoundFont setting and the boards' state
	   (a few tests when nothing changed). */
	np2a_midi_frame();
#if defined(SUPPORT_IDEIO)
	BOOL changing_disc = cdchange_flag;
#endif
	pccore_exec(TRUE);
#if defined(NP2A_RS)
	/* Leave at most one busy, driver-polled page swap in flight. */
	nd2_frame_end(&rs_nd2);
	rs_frame_end();
#endif
#if defined(SUPPORT_IDEIO)
	if (changing_disc && !cdchange_flag && !sxsi_getfilename(cdchange_drv)) {
		np2a_post_message(NP2A_MESSAGE_ERROR, "CD image file open error", "CD-ROM");
	}
#endif
	clocks = np2a_clock_frame_end();
	np2a_sound_drain(clocks);
	np2a_sysmng_frame();
#if defined(NP2A_RS)
	if (boost) rs_turbo_end(np2a_clock_emulated_ns() - start);
#endif
	s_frames++;
	s_frames_since_reset++;
	handle_exit_request();
#if defined(NP2A_RS)
	/* End the calling thread's scope even if a reset removed the board. */
	if (timed) rs_file_times = NULL;
	if (rs_nd2.display_event) rs_nd2.display_event(&rs_nd2, ND2_CORE_LEAVE, 0);
#endif
}

void np2a_run_frame_with_flips(np2a_flip_callback callback, void *context)
{
#if defined(NP2A_RS)
	rs_nd2.present = callback;
	rs_nd2.present_context = context;
#else
	(void)callback;
	(void)context;
#endif
	np2a_run_frame();
#if defined(NP2A_RS)
	rs_nd2.present = NULL;
	rs_nd2.present_context = NULL;
#endif
}

uint64_t np2a_frame_count(void)
{
	return s_frames;
}

uint64_t np2a_emulated_time_ns(void)
{
	return np2a_clock_emulated_ns();
}

void np2a_base_path(const char *name, char *path, size_t size)
{
	milstr_ncpy(path, s_base_dir, (int)size);
	file_catname(path, name, (int)size);
}

const char *np2a_core_version(void)
{
	return NP2KAI_GIT_TAG " " NP2KAI_GIT_HASH;
}

/* ---- video -------------------------------------------------------------- */

#if defined(NP2A_RS)
#include <rs_voodoo2.h>
#endif

bool np2a_get_rgb565(np2a_rgb565 *frame)
{
	if (!frame) return false;
	memset(frame, 0, sizeof(*frame));
#if defined(NP2A_RS)
	return np2a_initialized && rs_v2_planes(frame);
#else
	return false;
#endif
}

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
	if (dst == NULL) {
		return 0;
	}
	/* A zero-frame pull publishes the read position past discarded data
	   while an output is accumulating its initial buffer. */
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

uint64_t np2a_audio_fast_forward(bool enabled)
{
	return np2a_sound_fast_forward(enabled);
}

uint32_t np2a_audio_output_epoch(void)
{
	return np2a_sound_output_epoch();
}

/* ---- drives ------------------------------------------------------------- */

static BOOL floppy_pending(REG8 drive)
{
	return !fdd_diskready(drive) && np2cfg.fddfile[drive][0] != '\0';
}

static void eject_floppy(REG8 drive)
{
	if (fdc.equip & (1 << drive)) {
		diskdrv_setfdd(drive, NULL, 0);
	} else {
		fdd_eject(drive);
		np2cfg.fddfile[drive][0] = '\0';
	}
	s_pending_read_only[drive] = FALSE;
}

static void eject_all_floppies(void)
{
	REG8 drive;
	for (drive = 0; drive < NP2A_FDD_COUNT; drive++) {
		if (fdd_diskready(drive) || floppy_pending(drive)) {
			eject_floppy(drive);
		}
	}
}

/* diskdrv's disk-change timer is not part of a state file. Complete a
   pending change before saving or rebooting, retaining write protection. */
static BOOL finish_floppy_changes(void)
{
	REG8 drive;
	BOOL ok = TRUE;
	for (drive = 0; drive < NP2A_FDD_COUNT; drive++) {
		if (floppy_pending(drive)) {
			OEMCHAR path[MAX_PATH];
			BOOL ro = s_pending_read_only[drive];
			file_cpyname(path, np2cfg.fddfile[drive], NELEMENTS(path));
			eject_floppy(drive);
			diskdrv_readyfdd(drive, path, ro);
			if (!fdd_diskready(drive)) {
				/* Eject cancelled the timer, so diskdrv's delayed error
				   callback will no longer report this failed change. */
				char name[] = "FDD1";
				name[3] += drive;
				np2a_post_message(NP2A_MESSAGE_ERROR, "FD image file open error", name);
				ok = FALSE;
			}
		}
	}
	return ok;
}

np2a_result np2a_fdd_insert(int drive, const char *path, bool read_only)
{
	short attr;
	if ((drive < 0) || (drive >= NP2A_FDD_COUNT) || (path == NULL) || (path[0] == '\0')) {
		return NP2A_ERROR_INVALID_ARGUMENT;
	}
	if (!np2a_initialized) {
		return NP2A_ERROR_STATE;
	}
	if (!(fdc.equip & (1 << drive)) || (strlen(path) >= MAX_PATH)) {
		return NP2A_ERROR_INVALID_ARGUMENT;
	}
	attr = file_attr(path);
	if ((attr == -1) || (attr & FILEATTR_DIRECTORY)) {
		return NP2A_ERROR_IO;
	}
	if (s_frames_since_reset == 0) {
		if (fdd_diskready((REG8)drive) || floppy_pending((REG8)drive)) {
			eject_floppy((REG8)drive);
		}
		diskdrv_readyfdd((REG8)drive, path, read_only ? 1 : 0);
		if (!fdd_diskready((REG8)drive)) {
			return NP2A_ERROR_IO;
		}
	} else {
		s_pending_read_only[drive] = read_only || (attr & FILEATTR_READONLY);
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
	eject_floppy((REG8)drive);
	return NP2A_OK;
}

/* SASI/IDE units 0-3 and SCSI 0-3. Without the IDE controller (the i286
   core) only SASI/IDE units 0 and 1 exist: np2cfg.sasihdd has two entries,
   and diskdrv_setsxsi() would record nothing for units 2 and 3. */
static BOOL valid_hdd_slot(np2a_hdd_slot slot)
{
#if defined(SUPPORT_IDEIO)
	const UINT last = 0x03;
#else
	const UINT last = 0x01;
#endif
	return (((UINT)slot <= last) || (((UINT)slot >= 0x20) && ((UINT)slot <= 0x23))) ? TRUE : FALSE;
}

np2a_result np2a_hdd_set(np2a_hdd_slot slot, const char *path)
{
	if (!valid_hdd_slot(slot)) {
		return NP2A_ERROR_INVALID_ARGUMENT;
	}
	if (!np2a_initialized) {
		return NP2A_ERROR_STATE;
	}
	if (!(slot & 0x20) && (sxsi_getdevtype((REG8)slot) == SXSIDEV_CDROM)) {
		/* diskdrv_setsxsi() ignores CD-ROM units. */
		return NP2A_ERROR_INVALID_ARGUMENT;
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

np2a_result np2a_fdd_get(int drive, char *path, size_t path_size, np2a_fdd_state *state)
{
	const char *name = "";
	np2a_fdd_state st;

	if ((drive < 0) || (drive >= NP2A_FDD_COUNT)) {
		return NP2A_ERROR_INVALID_ARGUMENT;
	}
	if (!np2a_initialized) {
		return NP2A_ERROR_STATE;
	}
	memset(&st, 0, sizeof(st));
	if (fdd_diskready((REG8)drive)) {
		st.ready = true;
		st.read_only = fdd_diskprotect((REG8)drive) ? true : false;
		name = fdd_diskname((REG8)drive);
	} else if (np2cfg.fddfile[drive][0] != '\0') {
		/* diskdrv_setfdd() records the path here and opens the image when
		   its disk-change delay has run out. */
		st.pending = true;
		st.read_only = s_pending_read_only[drive] ? true : false;
		name = np2cfg.fddfile[drive];
	}
	if ((path != NULL) && (path_size > 0)) {
		milstr_ncpy(path, name ? name : "", (int)path_size);
	}
	if (state != NULL) {
		*state = st;
	}
	return NP2A_OK;
}

np2a_result np2a_hdd_get(np2a_hdd_slot slot, char *path, size_t path_size)
{
	const OEMCHAR *name;

	if (!valid_hdd_slot(slot) || (path == NULL) || (path_size == 0)) {
		return NP2A_ERROR_INVALID_ARGUMENT;
	}
	if (!np2a_initialized) {
		return NP2A_ERROR_STATE;
	}
	name = diskdrv_getsxsi((REG8)slot);
	milstr_ncpy(path, name ? name : "", (int)path_size);
	return NP2A_OK;
}

static void cancel_cd_change(void)
{
#if defined(SUPPORT_IDEIO)
	if (cdchange_flag) {
		nevent_reset(NEVENT_CDWAIT);
		nevent_waitreset(NEVENT_CDWAIT);
		cdchange_flag = 0;
		cdchange_fname[0] = '\0';
	}
#endif
}

static BOOL finish_cd_change(void)
{
#if defined(SUPPORT_IDEIO)
	if (cdchange_flag) {
		/* Match pccore_exec's guest reset, then retire the timer so a
		   save cannot include the old CDWAIT event. */
		nevent_forceexecute(NEVENT_CDWAIT);
		nevent_reset(NEVENT_CDWAIT);
		nevent_waitreset(NEVENT_CDWAIT);
		if (!sxsi_getfilename(cdchange_drv)) {
			np2a_post_message(NP2A_MESSAGE_ERROR, "CD image file open error", "CD-ROM");
			return FALSE;
		}
	}
#endif
	return TRUE;
}

static const OEMCHAR *disc_path(REG8 drive)
{
#if defined(SUPPORT_IDEIO)
	if (cdchange_flag && drive == cdchange_drv) {
		return cdchange_fname;
	}
#endif
	return sxsi_getfilename(drive);
}

int np2a_cd_drive(void)
{
	int i;

	if (!np2a_initialized) {
		return -1;
	}
	for (i = 0; i < 4; i++) {
		if (sxsi_getdevtype((REG8)i) == SXSIDEV_CDROM) {
			return i;
		}
	}
	return -1;
}

np2a_result np2a_cd_insert(const char *path)
{
	int drive;

	if (!np2a_initialized) {
		return NP2A_ERROR_STATE;
	}
	drive = np2a_cd_drive();
	if (drive < 0) {
		return NP2A_ERROR_STATE;
	}
	if ((path == NULL) || (path[0] == '\0')) {
		cancel_cd_change();
		return sxsi_devopen((REG8)drive, NULL) == SUCCESS ? NP2A_OK : NP2A_ERROR_IO;
	}
	if (strlen(path) >= MAX_PATH) {
		return NP2A_ERROR_INVALID_ARGUMENT;
	}
	short attr = file_attr(path);
	if ((attr == -1) || (attr & FILEATTR_DIRECTORY)) {
		return NP2A_ERROR_IO;
	}
#if defined(SUPPORT_IDEIO)
	if (disc_path((REG8)drive)) {
		/* sxsi_devopen ejects the current image before trying the new
		   one. Check the new image first, including any companion files. */
		_SXSIDEV probe = {0};
		if (sxsicd_open(&probe, path) != SUCCESS) {
			return NP2A_ERROR_IO;
		}
		probe.close(&probe);
		probe.destroy(&probe);
	}
	cancel_cd_change();
	/* NP2kai reports FAILURE even for a successfully queued change. */
	if ((sxsi_devopen((REG8)drive, path) == SUCCESS) || (cdchange_flag && cdchange_drv == drive)) {
		return NP2A_OK;
	}
#endif
	return NP2A_ERROR_IO;
}

np2a_result np2a_cd_get(char *path, size_t path_size)
{
	int drive;

	if ((path == NULL) || (path_size == 0)) {
		return NP2A_ERROR_INVALID_ARGUMENT;
	}
	path[0] = '\0';
	if (!np2a_initialized) {
		return NP2A_ERROR_STATE;
	}
	drive = np2a_cd_drive();
	if (drive < 0) {
		return NP2A_ERROR_STATE;
	}
	const OEMCHAR *name = disc_path((REG8)drive);
	milstr_ncpy(path, name ? name : "", (int)path_size);
	return NP2A_OK;
}

uint32_t np2a_drive_status(void)
{
	if (!np2a_initialized) {
		return 0;
	}
	return np2a_sysmng_drive_status();
}

/* ---- MIDI output ---------------------------------------------------------- */

np2a_result np2a_midi_status_get(np2a_midi_status *out)
{
	if (out == NULL) {
		return NP2A_ERROR_INVALID_ARGUMENT;
	}
	memset(out, 0, sizeof(*out));
	if (!np2a_initialized) {
		return NP2A_ERROR_STATE;
	}
	np2a_midi_status_fill(out);
	return NP2A_OK;
}

np2a_result np2a_midi_load_soundfont_fd(int fd)
{
	if (fd < 0) {
		return NP2A_ERROR_INVALID_ARGUMENT;
	}
	if (!np2a_initialized) {
		return NP2A_ERROR_STATE;
	}
	return np2a_midi_soundfont_fd(fd) ? NP2A_OK : NP2A_ERROR_STATE;
}

np2a_soundfont *np2a_soundfont_open(const char *path, np2a_soundfont_info *info)
{
	return np2a_midi_soundfont_open(path, info);
}

void np2a_soundfont_close(np2a_soundfont *soundfont)
{
	np2a_midi_soundfont_close(soundfont);
}

np2a_result np2a_midi_install_soundfont(np2a_soundfont *soundfont, np2a_soundfont_info *info)
{
	if (!np2a_initialized) {
		/* The handle is ours in every case. */
		if (info != NULL) {
			memset(info, 0, sizeof(*info));
		}
		np2a_midi_soundfont_close(soundfont);
		return NP2A_ERROR_STATE;
	}
	return np2a_midi_install(soundfont, info);
}

/* What NP2kai for Windows' MIDI Panic sends (windows/np2.cpp): every MIDI
   port gets COMMSG_MIDIRESET. */
np2a_result np2a_midi_panic(void)
{
	if (!np2a_initialized) {
		return NP2A_ERROR_STATE;
	}
	rs232c_midipanic();
	mpu98ii_midipanic();
	smpu98_midipanic();
	pc9861k_midipanic();
	return NP2A_OK;
}

/* ---- new disk images ---------------------------------------------------- */

static off_t file_size_of(const char *path)
{
	struct stat sb;
	if (stat(path, &sb) != 0) {
		return -1;
	}
	return sb.st_size;
}

np2a_result np2a_create_floppy(const char *path, np2a_floppy_format format, const char *label)
{
	off_t size;

	if ((path == NULL) || (path[0] == '\0') || (strlen(path) >= MAX_PATH)) {
		return NP2A_ERROR_INVALID_ARGUMENT;
	}
	switch (format) {
	case NP2A_FLOPPY_D88_2HD:
		newdisk_fdd(path, 0x20, label ? label : "");
		break;
	case NP2A_FLOPPY_D88_2DD:
		newdisk_fdd(path, 0x10, label ? label : "");
		break;
	case NP2A_FLOPPY_D88_2D:
		newdisk_fdd(path, 0x00, label ? label : "");
		break;
	case NP2A_FLOPPY_RAW_2HD_125:
		newdisk_123mb_fdd(path);
		break;
	case NP2A_FLOPPY_RAW_2HD_144:
		newdisk_144mb_fdd(path);
		break;
	default:
		return NP2A_ERROR_INVALID_ARGUMENT;
	}
	/* upstream's functions do not report errors: check the result */
	size = file_size_of(path);
	if (format == NP2A_FLOPPY_RAW_2HD_125) {
		return (size == 77 * 2 * 8 * 1024) ? NP2A_OK : NP2A_ERROR_IO;
	}
	if (format == NP2A_FLOPPY_RAW_2HD_144) {
		return (size == 80 * 2 * 18 * 512) ? NP2A_OK : NP2A_ERROR_IO;
	}
	return (size == sizeof(_D88HEAD)) ? NP2A_OK : NP2A_ERROR_IO;
}

np2a_result np2a_create_hard_disk(const char *path, np2a_hdd_format format, uint32_t size_mb)
{
	int progress = 0;
	int cancel = 0;
	off_t size;

	if ((path == NULL) || (path[0] == '\0') || (strlen(path) >= MAX_PATH)) {
		return NP2A_ERROR_INVALID_ARGUMENT;
	}
	switch (format) {
	case NP2A_HDD_NHD:
	case NP2A_HDD_NHD_EMPTY:
		if ((size_mb < 1) || (size_mb > NHD_MAXSIZE2)) {
			return NP2A_ERROR_INVALID_ARGUMENT;
		}
		newdisk_nhd_ex(path, size_mb, format == NP2A_HDD_NHD_EMPTY, &progress, &cancel);
		break;
	case NP2A_HDD_HDI:
	case NP2A_HDD_HDI_EMPTY:
		/* The header holds the size in bytes as a 32-bit integer.
		   hddsize2CHS uses 15 cylinders of 8 x 17 sectors per MB here. */
		if ((size_mb < 1) || (size_mb > UINT32_MAX / (15 * 8 * 17 * 512))) {
			return NP2A_ERROR_INVALID_ARGUMENT;
		}
		newdisk_hdi_ex(path, size_mb, format == NP2A_HDD_HDI_EMPTY, &progress, &cancel);
		break;
	case NP2A_HDD_THD:
		if ((size_mb < 5) || (size_mb > 256)) {
			return NP2A_ERROR_INVALID_ARGUMENT;
		}
		newdisk_thd(path, size_mb);
		break;
	case NP2A_HDD_VHD:
		if ((size_mb < 2) || (size_mb > 512)) {
			return NP2A_ERROR_INVALID_ARGUMENT;
		}
		newdisk_vhd(path, size_mb);
		break;
	default:
		return NP2A_ERROR_INVALID_ARGUMENT;
	}
	size = file_size_of(path);
	return (size >= (off_t)size_mb * 1000000) ? NP2A_OK : NP2A_ERROR_IO;
}

/* ---- state -------------------------------------------------------------- */

/* Resets the machine after a state load that this build cannot run from. */
static void reset_after_unusable_state(const char *text)
{
	pccore_reset();
	np2a_sound_bind_host_streams();
	np2a_sysmng_reset();
	s_frames_since_reset = 0;
	np2a_post_message(NP2A_MESSAGE_ERROR, "State load", text);
}

/*
 * Restarts the sound stream at the machine's current clock after a state
 * load. statsave_load_d() restarts it before it reads the state, at the clock
 * of the machine the state replaces, and the chip register writes of its
 * bind calls then mix samples against that clock: a stretch of silence after
 * every load. sound_reset() drops those samples and restarts the stream's
 * clock. It also empties the core's table of stream callbacks, so every
 * source is then registered again with the calls statsave_load_d() and
 * pccore_reset() make after their sound_reset(), in their order (the CD-DA
 * stream is the one cbuscore_bind() registers through ideio_bind()), and the
 * port's own streams last. The bind calls write the sound chips' registers
 * to their generators a second time, from the same state at the same clock.
 */
static void restart_sound_stream(void)
{
	sound_reset();
	fddmtrsnd_bind();
	wabrlysnd_bind();
#if defined(SUPPORT_IDEIO)
	ideio_bindCDDA();
#endif
	fmboard_bind();
	np2a_sound_bind_host_streams();
}

np2a_result np2a_state_save(const char *path)
{
	int ret;
	if ((path == NULL) || (path[0] == '\0') || (strlen(path) >= MAX_PATH)) {
		return NP2A_ERROR_INVALID_ARGUMENT;
	}
	if (!np2a_initialized) {
		return NP2A_ERROR_STATE;
	}
#if defined(NP2A_RS)
	if (rs_nt_busy()) return NP2A_ERROR_SHARED_FOLDER_BUSY;
#endif
	if (!finish_floppy_changes() || !finish_cd_change()) {
		return NP2A_ERROR_IO;
	}
	/* statsave_save() only records the request (other ports carry it out
	   between frames); this is between frames, so carry it out now. */
	statsave_save(path);
	ret = statsave_save_d();
	g_u8ControlState = 0;
	/* A save leaves the running machine as it is, its sound included (the
	   stream, its callbacks and the chips), as upstream's frontends do. */
	return (ret == STATFLAG_SUCCESS) ? NP2A_OK : NP2A_ERROR_IO;
}

/*
 * The CS4231's playback rates as cs4231c.c derives them for step12 (its
 * tables are static there): crystal / 64 (24.576 MHz, 16.9344 MHz) over
 * divider / 64, selected by the play format register (I8) bits 0 and 1-3.
 */
extern CS4231CFG cs4231cfg;
static const UINT32 s_cs4231_xtal64[2] = {24576000 / 64, 16934400 / 64};
static const UINT8 s_cs4231_div64[8] = {
	3072 / 64, 1536 / 64, 896 / 64, 768 / 64, 448 / 64, 384 / 64, 512 / 64, 2560 / 64
};

/*
 * A state file holds a few values that upstream derived from the sample rate
 * of the core that saved it and does not derive again when it loads the
 * state, so a state saved at another rate plays them off pitch by the ratio
 * of the two rates. This derives them again for the stream's rate, as the
 * register writes that set them would have:
 * - fmgen's OPNA chips (their state records hold the rate; np2a_fmgen.cpp);
 * - the CS4231's resampling step (cs4231.step12; its play format register
 *   write sets it, cs4231c.c), when the guest had set a format;
 * - the beeper's tone step (g_beep.hz, beep_hzset()), from PIT counter 1.
 * Upstream derives the rest again itself: the 86 PCM's steps
 * (pcm86gen_update() in flagload_fm()), the OPNA ADPCM's (adpcm_update() in
 * opna_sfload()), ymfm-fix's OPN filter phase and OPL3 rate (YMF262FlagLoad()), the
 * TMS3631's tones (board14_allkeymake()), and the generators the state holds
 * only the registers of (opngen, psggen, rhythm, oplgen), which
 * fmboard_bind() rebuilds at the current rate. Pending sound events (the
 * beeper's and the CS4231 DMA's) keep the timing they were scheduled with
 * until they next run.
 */
static void follow_rate_after_state_load(void)
{
#if defined(SUPPORT_FMGEN)
	if (enable_fmgen) {
		UINT i;
		/* The clock is the one opna_reset() gives OPNA_Init(). */
		for (i = 0; i < OPNA_MAX; i++) {
			if (g_opna[i].fmgen != NULL) {
				np2a_fmgen_follow_rate(g_opna[i].fmgen, OPNA_CLOCK * 2, soundcfg.rate);
			}
		}
	}
#endif
	/* step12 is 0 after a reset until the guest sets a play format. */
	if ((cs4231.step12 != 0) && (cs4231cfg.rate != 0)) {
		UINT8 format = cs4231.reg.datafmt;
		UINT32 r = s_cs4231_xtal64[format & 1] / s_cs4231_div64[(format >> 1) & 7];
		cs4231.step12 = (r << 12) / cs4231cfg.rate;
	}
	/* Last: beep_hzset() runs sound_sync(), which mixes the audio due so
	   far with every generator. */
	beep_hzset(pit.ch[1].value);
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
#if !defined(SUPPORT_FMGEN)
	np2_ymfm_needs_fmgen = 0;
#endif
	ret = statsave_check(path, info, sizeof(info));
#if !defined(SUPPORT_FMGEN)
	if (np2_ymfm_needs_fmgen) {
		return NP2A_ERROR_FMGEN_REQUIRED;
	}
#endif
	if (ret & ~(STATFLAG_DISKCHG | STATFLAG_VERCHG | STATFLAG_WARNING)) {
		return NP2A_ERROR_FAILED;
	}
	/* flagload_fdd only opens non-empty slots. Cancel disk changes and
	   remove media absent from the state after checking the file. */
	eject_all_floppies();
	cancel_cd_change();
	/* statsave_load() only records the request; see np2a_state_save(). */
	statsave_load(path);
	ret = statsave_load_d();
	/* Memory may already have changed even when the restore fails. A
	   recovery reset, if needed, starts a new report. */
	s_loaded_roms |= NP2A_LOADED_RESTORED;
	/* The boards' latched switches are the state's now. */
	np2a_midi_sync();
	np2a_sound_bind_host_streams();
	g_u8ControlState = 0;
	/* The machine is the state's now: a pending exit() is moot. */
	np2a_exit_pending = FALSE;
	disconnect_phantom_scsi_units();
#if !defined(SUPPORT_FMGEN)
	if (np2_ymfm_needs_fmgen) {
		/*
		 * The file changed after statsave_check. Restart to avoid
		 * running a partially restored state.
		 */
		reset_after_unusable_state(
		    "The state was saved with fmgen, which this build does not include. The machine was reset.");
		return NP2A_ERROR_FAILED;
	}
#endif
	if (!np2a_has_feature(NP2A_FEATURE_SB16) && is_sb16_board((UINT8)pccore.sound)) {
		/*
		 * The machine in the state has a Sound Blaster 16 board, which this
		 * build cannot emulate: the board's records were skipped and the
		 * core runs it as "no board". Restart rather than run a machine
		 * whose sound hardware vanished under the guest.
		 */
		reset_after_unusable_state(
		    "The state was saved with a Sound Blaster 16 board, which this build does not include. The machine was reset.");
		return NP2A_ERROR_FAILED;
	}
	if (ret == STATFLAG_FAILURE) {
		return NP2A_ERROR_FAILED;
	}
	/* At the state's clock: see restart_sound_stream(). */
	restart_sound_stream();
	follow_rate_after_state_load();
	scrndraw_redraw();
	np2a_scrn_init();
	return NP2A_OK;
}

/* ---- debugging ---------------------------------------------------------- */

np2a_result np2a_debug_read_memory(uint32_t address, void *dst, size_t size)
{
	if ((dst == NULL) && (size != 0)) {
		return NP2A_ERROR_INVALID_ARGUMENT;
	}
	if ((size > 0x10000000u) || ((uint64_t)address + size > 0x100000000ull)) {
		return NP2A_ERROR_INVALID_ARGUMENT;
	}
	if (!np2a_initialized) {
		return NP2A_ERROR_STATE;
	}
	if (size > 0) {
		memp_reads(address, dst, (UINT)size);
	}
	return NP2A_OK;
}

typedef struct {
	char *buf;
	size_t size;
	size_t len;
	BOOL overflow;
} HOSTDRV_LISTING;

/* Appends one entry of a Hostdrv listing as "NAME.EXT" (8.3, blanks dropped),
   "\\" after a directory. */
static BOOL hostdrv_list_entry(void *item, void *arg)
{
	const _HDRVLST *entry = (const _HDRVLST *)item;
	HOSTDRV_LISTING *out = (HOSTDRV_LISTING *)arg;
	char name[16];
	size_t n = 0;
	int i;

	for (i = 0; i < 8 && entry->file.fcbname[i] != ' '; i++) {
		name[n++] = entry->file.fcbname[i];
	}
	if (entry->file.fcbname[8] != ' ') {
		name[n++] = '.';
		for (i = 8; i < 11 && entry->file.fcbname[i] != ' '; i++) {
			name[n++] = entry->file.fcbname[i];
		}
	}
	if (entry->file.attr & 0x10) {
		name[n++] = '\\';
	}
	name[n++] = '\n';
	if (out->len + n + 1 > out->size) {
		out->overflow = TRUE;
		return TRUE;
	}
	memcpy(out->buf + out->len, name, n);
	out->len += n;
	out->buf[out->len] = '\0';
	return FALSE;
}

np2a_result np2a_debug_hostdrv_list(const char *dos_dir, char *buf, size_t buf_size)
{
	HDRVPATH hdp;
	LISTARRAY list;
	HOSTDRV_LISTING out;

	if ((dos_dir == NULL) || (buf == NULL) || (buf_size == 0)) {
		return NP2A_ERROR_INVALID_ARGUMENT;
	}
	if (!np2a_initialized) {
		return NP2A_ERROR_STATE;
	}
	buf[0] = '\0';
	if ((np2cfg.hdrvroot[0] == '\0') || (hostdrvs_getrealpath(&hdp, dos_dir) != ERR_NOERROR)
	    || !(hdp.file.attr & 0x10) || (file_attr(hdp.szPath) == -1)) {
		return NP2A_ERROR_IO;
	}
	/* Every name, with hidden, system and directory entries. */
	list = hostdrvs_getpathlist(&hdp, "???????????", 0x16);
	if (list == NULL) {
		return NP2A_OK;
	}
	out.buf = buf;
	out.size = buf_size;
	out.len = 0;
	out.overflow = FALSE;
	listarray_enum(list, hostdrv_list_entry, &out);
	listarray_destroy(list);
	if (out.overflow) {
		buf[0] = '\0';
		return NP2A_ERROR_INVALID_ARGUMENT;
	}
	return NP2A_OK;
}

np2a_result np2a_debug_sound_resources_get(np2a_debug_sound_resources *out)
{
	int i;

	if (out == NULL) {
		return NP2A_ERROR_INVALID_ARGUMENT;
	}
	if (!np2a_initialized) {
		return NP2A_ERROR_STATE;
	}
	for (i = 0; i < 2; i++) {
		out->opna_base[i] = g_opna[i].s.base;
		out->opna_irq[i] = g_opna[i].s.irq;
	}
	out->cs4231_fm_port = cs4231.port[4];
	out->cs4231_irq = cs4231.dmairq;
	out->cs4231_dma = cs4231.dmach;
	return NP2A_OK;
}

np2a_result np2a_debug_io_out8(uint16_t port, uint8_t value)
{
	if (!np2a_initialized) {
		return NP2A_ERROR_STATE;
	}
	s_msgbox_mark = np2a_msgbox_count;
	iocore_out8(port, value);
	return NP2A_OK;
}

np2a_result np2a_debug_midi_get(np2a_debug_midi *out)
{
	if (out == NULL) {
		return NP2A_ERROR_INVALID_ARGUMENT;
	}
	memset(out, 0, sizeof(*out));
	if (!np2a_initialized) {
		return NP2A_ERROR_STATE;
	}
	np2a_midi_debug_fill(out);
	return NP2A_OK;
}

np2a_result np2a_debug_midi_state_get(np2a_debug_midi_state *out)
{
	if (out == NULL) {
		return NP2A_ERROR_INVALID_ARGUMENT;
	}
	memset(out, 0, sizeof(*out));
	if (!np2a_initialized) {
		return NP2A_ERROR_STATE;
	}
	np2a_midi_debug_state_fill(out);
	return NP2A_OK;
}

np2a_result np2a_debug_exit_get(np2a_debug_exit *out)
{
	if (out == NULL) {
		return NP2A_ERROR_INVALID_ARGUMENT;
	}
	memset(out, 0, sizeof(*out));
	out->count = s_exit_count;
	out->status = s_exit_status;
	out->pending = np2a_exit_pending ? true : false;
	milstr_ncpy(out->where, s_exit_where, sizeof(out->where));
	return NP2A_OK;
}

static BOOL append_image(char *buf, size_t size, size_t *used, const char *unit, UINT number,
			 const char *kind, const OEMCHAR *path)
{
	int n;

	if ((path == NULL) || (path[0] == '\0')) {
		return TRUE;
	}
	n = snprintf(buf + *used, size - *used, "%s%u\t%s\t%s\n", unit, number, kind, path);
	if ((n < 0) || ((size_t)n >= size - *used)) {
		buf[*used] = '\0';
		return FALSE;
	}
	*used += (size_t)n;
	return TRUE;
}

np2a_result np2a_images_in_use(char *buf, size_t size)
{
	size_t used = 0;
	UINT i;
	UINT ftype;
	int ro;
	REG8 drv;
	UINT8 type;

	if ((buf == NULL) || (size == 0)) {
		return NP2A_ERROR_INVALID_ARGUMENT;
	}
	buf[0] = '\0';
	if (!np2a_initialized) {
		return NP2A_ERROR_STATE;
	}
	/* As statsave.c's flagsave_fdd() and flagsave_sxsi() record them. */
	for (i = 0; i < 4; i++) {
		const OEMCHAR *path = floppy_pending((REG8)i) ? np2cfg.fddfile[i] : fdd_getfileex((REG8)i, &ftype, &ro);
		if (!append_image(buf, size, &used, "fdd", i, "fdd", path)) {
			return NP2A_ERROR_INVALID_ARGUMENT;
		}
	}
	for (i = 0; i < 4 + 8; i++) {
		drv = (i < 4) ? (REG8)i : (REG8)(0x20 + i - 4);
		type = sxsi_getdevtype(drv);
		if (type == SXSIDEV_NC) {
			continue;
		}
		if (!append_image(buf, size, &used, (i < 4) ? "ide" : "scsi", (i < 4) ? i : i - 4,
				  (type == SXSIDEV_CDROM) ? "cd" : "hdd",
				  (type == SXSIDEV_CDROM) ? disc_path(drv) : sxsi_getfilename(drv))) {
			return NP2A_ERROR_INVALID_ARGUMENT;
		}
	}
	return NP2A_OK;
}

np2a_result np2a_images_flush(void)
{
	if (!np2a_initialized) {
		return NP2A_ERROR_STATE;
	}
	/* Closes the open hard disk and CD-ROM image files, so that what the
	   machine wrote is in the files; they are opened again on the next
	   access (upstream does this before it checks a state's disks). */
	sxsi_allflash();
	return NP2A_OK;
}

bool np2a_debug_unit_connected(unsigned unit)
{
	SXSIDEV sxsi;

	if (!np2a_initialized || (unit > 0xff)) {
		return false;
	}
	sxsi = sxsi_getptr((REG8)unit);
	if ((sxsi == NULL) || ((REG8)unit != sxsi->drv)) {
		return false;
	}
	return ((sxsi->devtype != SXSIDEV_NC) || (sxsi->flag != 0)) ? true : false;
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
	restore_pending_switches();
	return (np2a_ini_get(key, buf, buf_size) == SUCCESS) ? NP2A_OK : NP2A_ERROR_INVALID_ARGUMENT;
}

/*
 * Makes a changed setting take effect, as NP2kai for Windows does after its
 * dialogs and menus change it (windows/dialog/d_sound.cpp, d_screen.cpp,
 * windows/np2.cpp). old_xshift: XSHIFT before the change.
 */
static void run_setting_hook(UINT hook, UINT8 old_xshift)
{
	switch (hook) {
	case NP2A_HOOK_DIPSW:
		memcpy(s_pending_dipsw, np2cfg.dipsw, sizeof(s_pending_dipsw));
		s_dipsw_pending = TRUE;
		return;
	case NP2A_HOOK_MEMSW:
		memcpy(s_pending_memsw, np2cfg.memsw, sizeof(s_pending_memsw));
		s_memsw_pending = TRUE;
		return;
	default:
		break;
	}
	if (!np2a_initialized) {
		return;
	}
	switch (hook) {
	case NP2A_HOOK_VOLUME:
		fmboard_updatevolume();
		break;
	case NP2A_HOOK_BEEP:
		beep_setvol(np2cfg.BEEP_VOL);
		break;
	case NP2A_HOOK_SND14:
		tms3631_setvol(np2cfg.vol14);
		break;
	case NP2A_HOOK_LCD:
		pal_makelcdpal();
		scrndraw_redraw();
		break;
	case NP2A_HOOK_SKIPLINE:
		pal_makeskiptable();
		scrndraw_redraw();
		break;
	case NP2A_HOOK_GRAPHICS:
		gdcs.grphdisp |= GDCSCRN_ALLDRAW2;
		break;
	case NP2A_HOOK_OVERRANGE:
		dispsync_updateoverrange();
		break;
	case NP2A_HOOK_JOYKEY:
		keystat_resetjoykey();
		break;
	case NP2A_HOOK_MIDIVOL:
		np2a_midi_volume_changed();
		break;
	case NP2A_HOOK_MIDIMOD:
		np2a_midi_module_changed();
		break;
	case NP2A_HOOK_SOUNDFONT:
		np2a_midi_soundfont_changed();
		break;
	case NP2A_HOOK_XSHIFT: {
		const UINT8 changed = (UINT8)(old_xshift ^ np2cfg.XSHIFT);
		/* release the key whose lock went away or came (np2.cpp IDM_XSHIFT) */
		if (changed & 1) {
			keystat_forcerelease(0x70);
		}
		if (changed & 2) {
			keystat_forcerelease(0x74);
		}
		if (changed & 4) {
			keystat_forcerelease(0x73);
		}
		break;
	}
	default:
		break;
	}
}

np2a_result np2a_setting_set(const char *key, const char *value)
{
	NP2AINIINFO info;
	char before[4096];
	char after[4096];
	UINT8 old_xshift;

	if ((key == NULL) || (value == NULL)) {
		return NP2A_ERROR_INVALID_ARGUMENT;
	}
	if (np2a_ini_info(key, &info) != SUCCESS) {
		return NP2A_ERROR_INVALID_ARGUMENT;
	}
	restore_pending_switches();
	old_xshift = np2cfg.XSHIFT;
	np2a_ini_get(key, before, sizeof(before));
	/* SampleHz takes only the rates np2a_config.sample_rate takes (its
	   choices in np2a_ini.c are valid_rate's). */
	if (np2a_ini_set(key, value) != SUCCESS) {
		return NP2A_ERROR_INVALID_ARGUMENT;
	}
	np2a_ini_get(key, after, sizeof(after));
	if ((strcmp(before, after) != 0) || (info.hook == NP2A_HOOK_DIPSW) || (info.hook == NP2A_HOOK_MEMSW)) {
		run_setting_hook(info.hook, old_xshift);
	}
	return NP2A_OK;
}

np2a_result np2a_settings_save(void)
{
	char path[MAX_PATH];
	if (!np2a_initialized) {
		return NP2A_ERROR_STATE;
	}
	update_config();
	initsave();
	initgetfile(path, sizeof(path));
	return (file_attr(path) != -1) ? NP2A_OK : NP2A_ERROR_IO;
}

np2a_result np2a_setting_info_get(const char *key, np2a_setting_info *info)
{
	NP2AINIINFO ini;
	if ((key == NULL) || (info == NULL)) {
		return NP2A_ERROR_INVALID_ARGUMENT;
	}
	if (np2a_ini_info(key, &ini) != SUCCESS) {
		return NP2A_ERROR_INVALID_ARGUMENT;
	}
	*info = ini.info;
	return NP2A_OK;
}

np2a_result np2a_setting_default(const char *key, char *buf, size_t buf_size)
{
	if ((key == NULL) || (buf == NULL) || (buf_size == 0)) {
		return NP2A_ERROR_INVALID_ARGUMENT;
	}
	return (np2a_ini_default(key, buf, buf_size) == SUCCESS) ? NP2A_OK : NP2A_ERROR_INVALID_ARGUMENT;
}

size_t np2a_setting_choices(const char *key, uint64_t *values, size_t capacity)
{
	return np2a_ini_choices(key, values, capacity);
}

/* ---- calendar ----------------------------------------------------------- */

static int days_in_month(int year, int month)
{
	static const UINT8 days[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
	if ((month == 2) && (((year % 4 == 0) && (year % 100 != 0)) || (year % 400 == 0))) {
		return 29;
	}
	return days[month - 1];
}

static UINT8 to_bcd(unsigned value)
{
	return (UINT8)(((value / 10) << 4) | (value % 10));
}

static unsigned from_bcd(UINT8 bcd)
{
	return ((bcd >> 4) * 10) + (bcd & 0x0f);
}

np2a_result np2a_calendar_set(const np2a_datetime *datetime)
{
	UINT8 bcd[6];
	int y, m, d, week;

	if (datetime == NULL) {
		return NP2A_ERROR_INVALID_ARGUMENT;
	}
	if (!np2a_initialized) {
		return NP2A_ERROR_STATE;
	}
	y = datetime->year;
	m = datetime->month;
	d = datetime->day;
	/* The calendar chip keeps two year digits: 1980-2079 (calendar.c). */
	if ((y < 1980) || (y > 2079) || (m < 1) || (m > 12) || (d < 1) || (d > days_in_month(y, m)) ||
	    (datetime->hour > 23) || (datetime->minute > 59) || (datetime->second > 59)) {
		return NP2A_ERROR_INVALID_ARGUMENT;
	}
	/* day of the week, 0 = Sunday (Sakamoto's method) */
	{
		static const int t[12] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
		int yy = (m < 3) ? y - 1 : y;
		week = (yy + yy / 4 - yy / 100 + yy / 400 + t[m - 1] + d) % 7;
	}
	bcd[0] = to_bcd((unsigned)(y % 100));
	bcd[1] = (UINT8)((m << 4) | week);
	bcd[2] = to_bcd((unsigned)d);
	bcd[3] = to_bcd(datetime->hour);
	bcd[4] = to_bcd(datetime->minute);
	bcd[5] = to_bcd(datetime->second);
	calendar_set(bcd);
	return NP2A_OK;
}

np2a_result np2a_calendar_get(np2a_datetime *datetime)
{
	UINT8 bcd[6];
	unsigned year;

	if (datetime == NULL) {
		return NP2A_ERROR_INVALID_ARGUMENT;
	}
	if (!np2a_initialized) {
		return NP2A_ERROR_STATE;
	}
	calendar_getvir(bcd);
	year = 1900 + from_bcd(bcd[0]);
	if (year < 1980) {
		year += 100;
	}
	datetime->year = (uint16_t)year;
	datetime->month = (uint8_t)(bcd[1] >> 4);
	datetime->day = (uint8_t)from_bcd(bcd[2]);
	datetime->hour = (uint8_t)from_bcd(bcd[3]);
	datetime->minute = (uint8_t)from_bcd(bcd[4]);
	datetime->second = (uint8_t)from_bcd(bcd[5]);
	return NP2A_OK;
}
