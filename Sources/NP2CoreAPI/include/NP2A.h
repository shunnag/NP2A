/*
 * NP2A.h: C facade of the NP2A emulator core.
 *
 * This header, with the function table generated from it (NP2ACoreAPI.h),
 * is the only interface between the core (upstream NP2kai plus the NP2A
 * port layer) and everything above it (Swift, frontends, tools). It is plain
 * C so that Swift can import it directly.
 *
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 *
 * ---------------------------------------------------------------------------
 * Lifecycle
 *
 *   The core is a process-wide singleton (upstream NP2kai keeps its state in
 *   globals). At most one emulator exists at a time:
 *
 *     np2a_config cfg;
 *     np2a_config_init(&cfg);
 *     cfg.base_dir = "/path/to/dir";
 *     np2a_initialize(&cfg);      // loads settings, builds the machine, resets it
 *     for (;;) np2a_run_frame();  // one emulated video frame per call
 *     np2a_terminate();
 *
 *   After np2a_terminate() the core can be initialised again.
 *
 * Two builds of the core
 *
 *   The package links two builds of the core into one binary, each with its
 *   own state: the PC-9821 core (NP2Core, IA-32 CPU) and the PC-9801 core
 *   (NP2Core98, i286 CPU). Their functions are hidden. Outside the cores
 *   they are called through the build's function table (NP2ACoreAPI.h; for
 *   example np2a_core_ia32()->run_frame() is np2a_run_frame() of the PC-9821
 *   core), and the prototypes below are unavailable there (NP2A_API), so a
 *   direct call is a compile error. Each build is a singleton as described
 *   above; NP2Kit initialises one of them at a time.
 *
 * Threading contract
 *
 *   - "Emulation thread": the thread that called np2a_initialize(). Every
 *     function not marked otherwise must be called from that thread only, and
 *     never concurrently with another facade call. This includes
 *     np2a_run_frame(), np2a_get_framebuffer(), drive, state and settings
 *     functions.
 *   - [any thread]: input functions (np2a_key_*, np2a_mouse_*) and
 *     np2a_audio_available(). Input events are queued and applied at the start
 *     of the next np2a_run_frame(). Also np2a_soundfont_open() and
 *     np2a_soundfont_close(), which touch no machine state (any thread, also
 *     before np2a_initialize()).
 *   - [audio thread]: np2a_audio_pull() may be called from one real-time audio
 *     thread concurrently with the emulation thread. It does not lock, block
 *     or allocate. Only one thread may pull at a time, and never while
 *     np2a_initialize() or np2a_terminate() runs (they reset the queue): start
 *     the audio output after initialising and stop it before terminating.
 *   - The message callback is invoked synchronously on the emulation thread,
 *     from inside the facade call that produced the message.
 *
 * Files
 *
 *   The settings file (np2a.ini) lives in the base directory. The files the
 *   core looks up by name (BIOS/font/sound ROM files: bios.rom, font.rom,
 *   sound.rom, 2608_*.wav, ...; all optional) live in the ROM directory.
 *   The built-in 16-dot font needs no files there. The core searches
 *   the base directory unless
 *   np2a_config.rom_dir names another one. Disk images and state files are
 *   opened by the paths the caller passes.
 *
 * Changes in API version 2
 *
 *   np2a_config gained rom_dir (appended). New: np2a_emulated_time_ns,
 *   np2a_joystick_set, np2a_fdd_get, np2a_hdd_get, the CD-ROM functions,
 *   np2a_create_floppy, np2a_create_hard_disk, np2a_debug_read_memory.
 *
 * Compatible additions to API version 2
 *
 *   np2a_has_feature, np2a_debug_unit_connected.
 *
 * Changes in API version 3
 *
 *   np2a_setting_set() validates: a value out of the setting's range or
 *   choices, a list with the wrong number of elements and a string longer
 *   than the setting holds are rejected (NP2A_ERROR_INVALID_ARGUMENT, old
 *   value kept) instead of being wrapped or truncated. Values in np2a.ini that
 *   are out of range are corrected when the file is read. Edits of DIPswtch
 *   and MEMswtch stay pending until the next np2a_reset(), across
 *   np2a_settings_save(). Settings that take effect at once run the update
 *   the core needs (volumes, LCD palette, ...). New keys: USE_BIOS, BIOSIOEM,
 *   MODELNUM, cpu_fxcx, USEPEGCP, USECDECC, CDDTSKIP, GDCWOVRG, KEY_MODE,
 *   XSHIFT, VSIRQEND. VSIRQEND selects IRQ2 at the end (true) or start
 *   (default) of vertical sync, starting with the next pulse.
 *   New: np2a_setting_info_get, np2a_setting_default,
 *   np2a_setting_choices, the CPU type presets (np2a_cpu_preset_*) and the
 *   calendar functions (np2a_calendar_get, np2a_calendar_set).
 *
 * Compatible additions to API version 3
 *
 *   np2a_set_save_on_terminate. pc9861_j is flagged hidden (no reader).
 *   np2a_cpu_preset_cpuid, np2a_cpu_preset_match, np2a_keyboard_locks,
 *   np2a_debug_hostdrv_list, np2a_debug_sound_resources_get,
 *   np2a_images_in_use, np2a_images_flush, np2a_debug_io_out8,
 *   np2a_debug_exit_get, NP2A_FEATURE_MIDI, NP2A_DRIVE_MIDI_ACTIVITY,
 *   np2a_soundfont_state, np2a_midi_problem, np2a_midi_status,
 *   np2a_midi_status_get, np2a_midi_load_soundfont_fd, np2a_midi_panic, np2a_debug_midi (with np2a_debug_midi_unit and
 *   np2a_debug_midi_part), np2a_debug_midi_get; settings volume_V,
 *   sf2_file, mpu98mod, smpuAmod, smpuBmod (not in NP2A_MIDI=0 builds).
 *   exit() in
 *   the core no longer ends the process: the machine is reset and "Machine
 *   reset" posted (np2a_debug_exit_get).
 *
 * Changes in API version 4
 *
 *   The functions are reached through the function table of a build of the
 *   core (NP2ACoreAPI.h: np2a_core_ia32(), np2a_core_i286()); outside the
 *   cores they cannot be called directly. New: np2a_core_kind_get and the
 *   setting flag NP2A_SETTING_UNUSED_BY_CORE. The PC-9801 core keeps its
 *   settings in section [NP2A.PC9801] of np2a.ini, and has no IDE units 2
 *   and 3, no CD-ROM drive and no CPU type presets.
 *
 * Compatible additions to API version 4
 *
 *   np2a_soundfont_info, np2a_soundfont, np2a_soundfont_open,
 *   np2a_soundfont_close, np2a_midi_install_soundfont,
 *   np2a_debug_midi_state (with np2a_debug_midi_state_unit),
 *   np2a_debug_midi_state_get, np2a_initialize_with_soundfont,
 *   np2a_neirokit_version, np2a_loaded_roms.
 *   State files hold a section per MIDI port
 *   with a SoundFont (CMMPU98, CMSMPUA, CMSMPUB): programs, controllers
 *   and the keys sounding. Builds without it load such files and ignore the
 *   sections; files without them load as before.
 *
 * NP2A-RS experimental interfaces
 *
 *   Version 5 adds the host backend selector and status. Version 6
 *   includes SMP execution telemetry. Version 7 adds the optional
 *   adaptive mode and extends status. Recompile clients together with
 *   both cores. PC-9801 and non-RS builds expose no NP2A_FEATURE_RS.
 * ---------------------------------------------------------------------------
 */

#ifndef NP2A_H
#define NP2A_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Marks functions that never block, lock or allocate, so that clang's
   function effect analysis can check real-time callers (audio render
   callbacks declared with CA_REALTIME_API). */
#if defined(__has_attribute)
#if __has_attribute(nonblocking)
#define NP2A_NONBLOCKING __attribute__((nonblocking))
#endif
#endif
#ifndef NP2A_NONBLOCKING
#define NP2A_NONBLOCKING
#endif

/* Marks the facade functions. They are compiled into each build of the core
   with hidden visibility and are called through the build's function table
   (NP2ACoreAPI.h, generated from the prototypes marked here by
   Scripts/gen-core-api). Only the cores' own sources, compiled with
   NP2A_IN_CORE (Package.swift), can call them directly; elsewhere, Swift
   included, a direct call is a compile error rather than a link error. */
#ifdef NP2A_IN_CORE
#define NP2A_API
#else
#define NP2A_API __attribute__((unavailable("call it through the function table of a core (NP2ACoreAPI.h)")))
#endif

/** Version of this interface. Bumped on incompatible changes. */
#define NP2A_API_VERSION 10

/** Result codes. Zero is success; all errors are negative. */
typedef enum np2a_result {
	NP2A_OK = 0,
	NP2A_ERROR_INVALID_ARGUMENT = -1,	/**< bad argument (range, NULL) */
	NP2A_ERROR_STATE = -2,			/**< not initialised / already initialised */
	NP2A_ERROR_IO = -3,			/**< a file could not be read or written */
	NP2A_ERROR_FAILED = -4,			/**< the core reported a failure */
	NP2A_ERROR_FMGEN_REQUIRED = -5,		/**< the saved state requires fmgen */
	NP2A_ERROR_SHARED_FOLDER_BUSY = -6	/**< Windows has an open host file */
} np2a_result;

/* ---- configuration ------------------------------------------------------ */

/** Machine model (upstream np2cfg.model). */
typedef enum np2a_model {
	NP2A_MODEL_KEEP = 0,	/**< keep the value from np2a.ini (default "VX") */
	NP2A_MODEL_VX = 1,	/**< PC-9801VX class (PC-9821 features enabled) */
	NP2A_MODEL_VM = 2,	/**< PC-9801VM class */
	NP2A_MODEL_EPSON = 3	/**< EPSON PC-286/386 compatible */
} np2a_model;

/**
 * Settings for np2a_initialize(). Fill with np2a_config_init() first; fields
 * left at zero keep the value from np2a.ini (or the core default).
 */
typedef struct np2a_config {
	/** Base directory for np2a.ini, ROM, font and state files. Required.
	    Must exist. UTF-8. */
	const char *base_dir;
	/** Machine model. */
	np2a_model model;
	/** CPU clock multiplier (base clock 2.4576 MHz x multiplier); 0 = keep. */
	uint32_t cpu_multiplier;
	/** Extended memory size in MB. The PC-9821 core uses at most 4000
	    (MEMORY_MAXSIZE with SUPPORT_LARGE_MEMORY); the PC-9801 core at most
	    13, and stores a larger value as 13. UINT32_MAX = keep. */
	uint32_t memory_mb;
	/** Audio sample rate: 11025, 22050, 44100, 48000, 88200 or 96000;
	    0 = keep (np2a.ini's SampleHz; 44100 if missing or not one of
	    these). Sets the SampleHz setting too. */
	uint32_t sample_rate;
	/** Read settings from np2a.ini in base_dir (default true). */
	bool load_settings;
	/** Write settings to np2a.ini on np2a_terminate() (default false). */
	bool save_settings;
	/**
	 * Deterministic mode, for tests: the host inputs of the core (the
	 * millisecond tick, the calendar clock) are derived from emulated time
	 * instead of the host clock, starting at 2000-01-01 00:00:00. With the
	 * same base directory contents and the same inputs, two runs produce the
	 * same frames and audio.
	 */
	bool deterministic;
	/** Directory searched for ROM and font files. NULL or "" = base_dir.
	    Must exist if given. UTF-8. */
	const char *rom_dir;
} np2a_config;

/** Fills *config with defaults (all "keep", load_settings = true). */
NP2A_API void np2a_config_init(np2a_config *config);

/* ---- lifecycle ---------------------------------------------------------- */

/**
 * Creates the emulated machine and resets it. Fails with NP2A_ERROR_STATE if
 * already initialised. The calling thread becomes the emulation thread.
 */
NP2A_API np2a_result np2a_initialize(const np2a_config *config);

/** Shuts the machine down. Safe to call when not initialised. */
NP2A_API void np2a_terminate(void);

/** True between a successful np2a_initialize() and np2a_terminate(). */
NP2A_API bool np2a_is_initialized(void);

/**
 * Whether np2a_terminate() writes np2a.ini, replacing save_settings of the
 * configuration np2a_initialize() was given. No effect when
 * not initialised.
 */
NP2A_API void np2a_set_save_on_terminate(bool save);

/** Optional parts of the core that a build can leave out. */
typedef enum np2a_feature {
	/** The optional fmgen sound generator. NP2A_FMGEN=1 adds the
	    USEFMGEN setting. Both builds default to ymfm-fix. */
	NP2A_FEATURE_FMGEN = 1,
	/** The Sound Blaster 16 emulation (CT1741 DSP, CT1745 mixer). Builds
	    with NP2A_SB16=0 leave it out: the SB16 sound boards (SNDboard
	    0x41-0x46) and their settings (optsb16*) are then unavailable, a
	    machine set to such a board has no sound board, and loading a state
	    saved with one fails (NP2A_ERROR_FAILED) and resets the machine. */
	NP2A_FEATURE_SB16 = 2,
	/** MIDI output through NeiroKit's SoundFont synthesizer. Builds with
	    NP2A_MIDI=0 leave it out: every MIDI port then has no device, as a
	    MIDI board with no SoundFont chosen. */
	NP2A_FEATURE_MIDI = 3,
	/** RS execution is a PC-9821 build choice, independent of CPUID. */
	NP2A_FEATURE_RS = 4
} np2a_feature;

/** Whether this build includes a feature. Callable at any time. */
NP2A_API bool np2a_has_feature(np2a_feature feature);

/** The machine a build of the core emulates. */
typedef enum np2a_core_kind {
	/** PC-9821: the IA-32 CPU, upstream's np21kai configuration (NP2Core). */
	NP2A_CORE_PC9821 = 1,
	/** PC-9801: the i286 CPU, upstream's np2kai configuration (NP2Core98). */
	NP2A_CORE_PC9801 = 2
} np2a_core_kind;

/** Which machine this build of the core emulates. Callable at any time. */
NP2A_API np2a_core_kind np2a_core_kind_get(void);

/**
 * Hardware reset. Settings changed through np2a_setting_set() that need a
 * reset (most machine settings) take effect here, as they would at a new
 * np2a_initialize(): the sample rate (SampleHz) with the whole sound stream
 * and the volumes, and the files of the ROM directory (bios.rom, the font
 * ROM, sound.rom, ide.rom, the rhythm samples, key.txt). The audio sample
 * rate can change here; audio queued before the reset is dropped (the next
 * np2a_audio_pull() skips it).
 *
 * Reset binds only the four configured SCSI paths (IDs 0-3). A state
 * load also disconnects any extra units in an older state file.
 */
NP2A_API void np2a_reset(void);

/**
 * Runs the machine for one emulated video frame (one vertical sync period,
 * about 1/56.4 s in the default 24.8 kHz mode), renders the frame into the
 * framebuffer, and moves the audio produced during that frame into the audio
 * queue. Pacing (calling it at the right rate) is the caller's job; the
 * audio queue level (np2a_audio_available) is a good clock.
 */
NP2A_API void np2a_run_frame(void);

/** Number of frames run since np2a_initialize(). */
NP2A_API uint64_t np2a_frame_count(void);

/**
 * Emulated time in nanoseconds since np2a_initialize(): the sum of the
 * durations of the frames run so far. One frame lasts one vertical sync
 * period of the current guest video mode (about 17.7 ms at 24.8 kHz, about
 * 16.1 ms at 31.5 kHz), so a frontend paces np2a_run_frame() by comparing
 * this clock with a host clock. Not reset by np2a_reset().
 */
NP2A_API uint64_t np2a_emulated_time_ns(void);

/** Upstream NP2kai version string (e.g. "0.86.0.22 5939e0c"). Any thread. */
NP2A_API const char *np2a_core_version(void);

/* ---- video -------------------------------------------------------------- */

/** Pixel formats of the framebuffer. */
typedef enum np2a_pixel_format {
	/** 32 bits per pixel, bytes B, G, R, X in memory (little-endian
	    0xXXRRGGBB). The X byte is undefined. Matches
	    kCVPixelFormatType_32BGRA / MTLPixelFormatBGRA8Unorm with alpha
	    ignored. */
	NP2A_PIXEL_FORMAT_BGRX8888 = 1
} np2a_pixel_format;

/** The current frame. */
typedef struct np2a_framebuffer {
	/** First pixel of the top row. Valid until the next np2a_run_frame(),
	    np2a_reset(), state load or np2a_terminate(). */
	const uint8_t *pixels;
	int32_t width;			/**< pixels (640 for most modes) */
	int32_t height;			/**< pixels (400 or 480 for most modes) */
	int32_t bytes_per_row;
	np2a_pixel_format format;
	/** True if the core redrew the screen since the last call. */
	bool dirty;
	/** True if width or height changed since the last call. */
	bool size_changed;
} np2a_framebuffer;

/** Fills *fb with the current frame and clears the dirty/size flags. */
NP2A_API np2a_result np2a_get_framebuffer(np2a_framebuffer *fb);

/* ---- audio -------------------------------------------------------------- */

/** Sample rate of the audio produced by the core (0 if not initialised).
    Changes only at np2a_initialize() and np2a_reset(). A state load keeps
    it: what the state holds that was derived from the rate it was saved at
    is derived again for this rate (fmgen's OPNA chips, the CS4231's
    resampling step and the beeper's tone by the facade; the 86 PCM, the
    OPNA ADPCM, ymfm-fix OPN and OPL3, the TMS3631 and the register-rebuilt
    generators by the core itself), so a state saved at another rate plays
    at its pitch. Sound events pending in the state keep the timing they were
    scheduled with until they next run. */
NP2A_API uint32_t np2a_audio_sample_rate(void);

/**
 * [audio thread] Copies up to 'frames' stereo frames of interleaved signed
 * 16-bit samples (L, R, L, R, ...) from the audio queue into dst
 * (2 * frames int16_t). If the queue holds fewer frames, the rest of dst is
 * filled with silence. Returns the number of frames that came from the
 * emulator (the rest is padding). A zero-frame pull with a non-NULL dst
 * frees queue space discarded by a reset without consuming new audio.
 */
NP2A_API size_t np2a_audio_pull(int16_t *dst, size_t frames) NP2A_NONBLOCKING;

/** [any thread] Stereo frames currently waiting in the audio queue. */
NP2A_API size_t np2a_audio_available(void) NP2A_NONBLOCKING;

/** [any thread] Capacity of the audio queue in stereo frames. When the queue
    is full, newly produced audio is dropped. */
NP2A_API size_t np2a_audio_capacity(void);

/* ---- input -------------------------------------------------------------- */

/*
 * Keys use PC-98 key codes (the keyboard's make codes 0x00-0x7f, e.g.
 * 0x00 ESC, 0x1c RETURN, 0x34 SPACE, 0x62 F1, 0x70 SHIFT, 0x74 CTRL).
 */

/** [any thread] Key pressed. */
NP2A_API void np2a_key_down(uint8_t pc98_code);
/** [any thread] Key released. */
NP2A_API void np2a_key_up(uint8_t pc98_code);
/** [any thread] Releases every key (use when the host window loses focus). */
NP2A_API void np2a_key_release_all(void);

/** Keys latched down (np2a_keyboard_locks). */
enum {
	NP2A_LOCK_SHIFT = 1u << 0,
	NP2A_LOCK_CTRL = 1u << 1,
	NP2A_LOCK_GRPH = 1u << 2
};

/**
 * [any thread] The SHIFT, CTRL and GRPH keys that the XSHIFT setting makes
 * latch (one press locks, the next unlocks) and that are locked now, as of
 * the last frame.
 */
NP2A_API uint32_t np2a_keyboard_locks(void);

/** [any thread] Relative mouse motion in host pixels (accumulated). */
NP2A_API void np2a_mouse_move(int32_t dx, int32_t dy);
/** [any thread] Current state of the mouse buttons. */
NP2A_API void np2a_mouse_buttons(bool left, bool right);

/** Joystick state bits (np2a_joystick_set). A set bit means "pressed". */
enum {
	NP2A_JOY_UP = 1u << 0,
	NP2A_JOY_DOWN = 1u << 1,
	NP2A_JOY_LEFT = 1u << 2,
	NP2A_JOY_RIGHT = 1u << 3,
	NP2A_JOY_BUTTON1 = 1u << 4,	/**< trigger A */
	NP2A_JOY_BUTTON2 = 1u << 5,	/**< trigger B */
	NP2A_JOY_RAPID1 = 1u << 6,	/**< trigger A with the core's rapid fire */
	NP2A_JOY_RAPID2 = 1u << 7	/**< trigger B with the core's rapid fire */
};

/**
 * [any thread] State of the pad on the PC-98 joystick port (the sound
 * board's OPN/OPNA port A, also the PC-9801-118 game port). connected =
 * false makes the port read as "no joystick"; buttons is a mask of
 * NP2A_JOY_* bits. The core samples the state whenever the guest reads the
 * port. Reset to "not connected" by np2a_initialize().
 */
NP2A_API void np2a_joystick_set(bool connected, uint32_t buttons);

/* ---- drives ------------------------------------------------------------- */

/** Number of floppy drives addressed by the facade (0..3). */
#define NP2A_FDD_COUNT 4

/**
 * Inserts a floppy image (D88/D98, FDI, HDM, XDF, NFD, DCP, ...). Before the
 * first frame after initialise/reset the disk is ready at once (so the
 * machine can boot from it); later it goes through the usual eject/insert
 * delay so that the guest sees a disk change. The image is opened read-only
 * if read_only is true or the file is not writable. An uninstalled drive
 * returns NP2A_ERROR_INVALID_ARGUMENT. Saving or resetting completes any
 * pending insertions before recording or booting the machine.
 */
NP2A_API np2a_result np2a_fdd_insert(int drive, const char *path, bool read_only);

/** Ejects the floppy in the drive (no-op if empty). */
NP2A_API np2a_result np2a_fdd_eject(int drive);

/** State of a floppy drive (np2a_fdd_get). */
typedef struct np2a_fdd_state {
	/** A disk is in the drive and readable. */
	bool ready;
	/** A disk was inserted and becomes ready after the disk-change delay
	    (about 0.4 s of emulated time). */
	bool pending;
	/** The inserted disk is write-protected (read-only file or requested). */
	bool read_only;
} np2a_fdd_state;

/**
 * Describes the disk in a floppy drive: its path (UTF-8, truncated to
 * path_size, "" if the drive is empty; path may be NULL) and its state.
 */
NP2A_API np2a_result np2a_fdd_get(int drive, char *path, size_t path_size, np2a_fdd_state *state);

/**
 * Hard disk / CD slots. IDE unit n is np2a.ini's HDD(n+1)FILE and
 * IDE(n+1)TYPE (the NP2A app shows it as "IDE n+1"); SCSI ID n is SCSIHDDn.
 * The PC-9801 core has no IDE controller: its hard disks are units 0 and 1
 * (HDD1FILE, HDD2FILE), and NP2A_HDD_IDE2 and NP2A_HDD_IDE3 do not exist
 * there (NP2A_ERROR_INVALID_ARGUMENT).
 */
typedef enum np2a_hdd_slot {
	NP2A_HDD_IDE0 = 0x00,	/**< IDE primary master (SASI #0 on non-IDE machines) */
	NP2A_HDD_IDE1 = 0x01,	/**< IDE primary slave (the CD-ROM drive by default; SASI #1) */
	NP2A_HDD_IDE2 = 0x02,	/**< IDE secondary master */
	NP2A_HDD_IDE3 = 0x03,	/**< IDE secondary slave */
	NP2A_HDD_SCSI0 = 0x20,
	NP2A_HDD_SCSI1 = 0x21,
	NP2A_HDD_SCSI2 = 0x22,
	NP2A_HDD_SCSI3 = 0x23
} np2a_hdd_slot;

/**
 * Sets (or clears, with path NULL or "") the hard disk image of a slot
 * (HDI, NHD, THD, VHD, HDD, ...). Takes effect at the next np2a_reset().
 * NP2A_ERROR_INVALID_ARGUMENT for an IDE unit that is a CD-ROM drive (see
 * the IDEnTYPE settings; the type changes at a reset) and for a slot the
 * core does not have.
 */
NP2A_API np2a_result np2a_hdd_set(np2a_hdd_slot slot, const char *path);

/** Writes the configured image path of a slot ("" if none) into path. */
NP2A_API np2a_result np2a_hdd_get(np2a_hdd_slot slot, char *path, size_t path_size);

/**
 * The IDE unit (0..3) that is a CD-ROM drive, or -1 if none. Which units are
 * CD-ROM drives is decided by the settings IDE1TYPE..IDE4TYPE (0 none,
 * 1 hard disk, 2 CD-ROM; IDEnTYPE is unit n-1) at the last reset. The
 * default is unit 1, the primary slave (IDE2TYPE=2), as set by upstream
 * pccore_setdefault(), which np2a_initialize() applies before reading
 * np2a.ini. CD-ROM drives exist only on IDE machines (PC-9821 class,
 * setting pc_model "VX" with IDE enabled), never in the PC-9801 core.
 */
NP2A_API int np2a_cd_drive(void);

/**
 * Inserts a CD-ROM image (ISO, CUE, CCD, CDM, MDS, NRG) into the CD-ROM drive,
 * or ejects the disc with path NULL or "". Takes effect while the machine
 * runs: if a disc is already in the drive, the guest first sees it ejected
 * and the new one after a short delay. Fails with NP2A_ERROR_STATE if there
 * is no CD-ROM drive. An unreadable replacement fails with NP2A_ERROR_IO
 * before ejecting the current disc. Eject cancels a pending insertion.
 */
NP2A_API np2a_result np2a_cd_insert(const char *path);

/** Writes the chosen disc's path (including a pending change, "" if none).
    Fails with NP2A_ERROR_STATE if there is no CD-ROM drive. */
NP2A_API np2a_result np2a_cd_get(char *path, size_t path_size);

/** Drive status bits (np2a_drive_status). */
enum {
	NP2A_DRIVE_FDD0_INSERTED = 1u << 0,	/**< FDD n inserted: bit n (0..3) */
	NP2A_DRIVE_FDD0_ACCESS = 1u << 4,	/**< FDD n accessed recently: bit 4+n */
	NP2A_DRIVE_HDD_ACCESS = 1u << 8,	/**< a hard disk (SASI/IDE or SCSI, not a CD-ROM drive) accessed recently */
	NP2A_DRIVE_CD_ACCESS = 1u << 9,		/**< a CD-ROM drive accessed recently */
	NP2A_DRIVE_MIDI_ACTIVITY = 1u << 10,	/**< a MIDI port took a byte recently, or a synthesizer still sounds */
	NP2A_DRIVE_FDD0_INSTALLED = 1u << 12	/**< FDD n installed in the running machine: bit 12+n */
};

/**
 * Drive LED state. "Recently" means during the frame just run or one of the
 * four before it (about 90 ms at normal speed), so that a frontend polling
 * once per frame sees a visible blink.
 */
NP2A_API uint32_t np2a_drive_status(void);

/* ---- MIDI output ---------------------------------------------------------- */

/*
 * The MIDI boards (MPU-PC98II, S-MPU) play through NeiroKit's SoundFont
 * synthesizer, one synthesizer per MIDI port. A port is connected when its
 * board was enabled at the last reset or state load and a SoundFont is
 * chosen (setting sf2_file), whether or not the file could be opened. In
 * builds without MIDI output (NP2A_FEATURE_MIDI false) the functions below
 * exist and report nothing.
 */

/** What became of the SoundFont of the sf2_file setting. */
typedef enum np2a_soundfont_state {
	NP2A_SOUNDFONT_NONE = 0,	/**< sf2_file is empty */
	NP2A_SOUNDFONT_LOADED = 1,
	NP2A_SOUNDFONT_NOT_FOUND = 2,	/**< the file does not exist (ENOENT, ENOTDIR) */
	NP2A_SOUNDFONT_NO_ACCESS = 3,	/**< the file could not be opened for another reason */
	NP2A_SOUNDFONT_UNUSABLE = 4	/**< the file opened but is not a SoundFont the synthesizer takes */
} np2a_soundfont_state;

/**
 * Why the SoundFont is unusable, or why a synthesizer could not be created
 * or set to its module (from NeiroKit's error codes). Stable numbers, for
 * the frontend's own text.
 */
typedef enum np2a_midi_problem {
	NP2A_MIDI_PROBLEM_NONE = 0,
	NP2A_MIDI_PROBLEM_NOT_SOUNDFONT = 1,	/**< not a RIFF SoundFont */
	NP2A_MIDI_PROBLEM_UNSUPPORTED = 2,	/**< a version or format the synthesizer does not take (SF3, compressed samples) */
	NP2A_MIDI_PROBLEM_DAMAGED = 3,		/**< truncated or damaged, or nothing playable in it */
	NP2A_MIDI_PROBLEM_READ_FAILED = 4,	/**< the file opened but could not be read */
	NP2A_MIDI_PROBLEM_OUT_OF_MEMORY = 5,
	NP2A_MIDI_PROBLEM_SYNTHESIZER = 6,	/**< a synthesizer could not be created or set to its module */
	NP2A_MIDI_PROBLEM_INTERNAL = 7		/**< any other error NeiroKit reported */
} np2a_midi_problem;

/** Bit 0 MPU-PC98II, bit 1 S-MPU port A, bit 2 S-MPU port B, in every bit set below. */
typedef struct np2a_midi_status {
	np2a_soundfont_state soundfont;
	np2a_midi_problem problem;	/**< for UNUSABLE, or a synthesizer that failed; else NONE */
	uint32_t boards;	/**< the port's board was enabled at the last reset or state load */
	uint32_t ports;		/**< the port is connected: its board is enabled and a SoundFont is chosen */
	uint32_t synths;	/**< a synthesizer exists for the port */
	uint32_t dropped;	/**< the port's stream is not mixed: the core's table of streams was full */
	uint32_t active_voices;	/**< sum over the synthesizers */
	uint32_t preset_count;	/**< presets of the loaded SoundFont */
	uint64_t bytes;		/**< MIDI bytes connected ports took since np2a_initialize() */
	char name[64];		/**< the SoundFont's own title */
	char detail[256];	/**< English reason for a problem; for diagnostics, not for the UI */
} np2a_midi_status;

/** Fills out (emulation thread). NP2A_ERROR_STATE before initialisation. */
NP2A_API np2a_result np2a_midi_status_get(np2a_midi_status *out);

/**
 * Loads the SoundFont from an open file descriptor instead of opening the
 * sf2_file path (emulation thread): for a sandboxed frontend that opens the
 * file under its own access rights. The file is copied into memory from
 * byte 0. fd is neither moved nor closed, and the caller
 * may close it on return. sf2_file must be set: it still names the file in
 * np2a.ini and decides whether the ports are connected, and setting it again
 * opens its path. NP2A_ERROR_INVALID_ARGUMENT for fd < 0, NP2A_ERROR_STATE
 * before initialisation, with sf2_file empty, or in builds without MIDI
 * output; NP2A_OK otherwise, also when the file is not a usable SoundFont
 * (np2a_midi_status says why).
 */
NP2A_API np2a_result np2a_midi_load_soundfont_fd(int fd);

/**
 * MIDI panic, as NP2kai for Windows' menu (emulation thread). With a port's
 * module at Automatic (0) its synthesizer releases every voice and keeps its
 * setup; with an explicit module it is reset.
 */
NP2A_API np2a_result np2a_midi_panic(void);

/*
 * Changing the SoundFont of a running machine in two steps, so that the
 * expensive part, opening and checking the file, runs off the emulation
 * thread and no frame waits for it: np2a_soundfont_open() on any thread,
 * then np2a_midi_install_soundfont() on the emulation thread.
 */

/** What np2a_soundfont_open() found. */
typedef struct np2a_soundfont_info {
	np2a_soundfont_state state;	/**< LOADED, NOT_FOUND, NO_ACCESS or UNUSABLE */
	np2a_midi_problem problem;	/**< why UNUSABLE, or why np2a_midi_install_soundfont() failed */
	uint32_t preset_count;
	uint64_t file_size;	/**< bytes */
	char name[64];		/**< the SoundFont's own title */
	char detail[256];	/**< English reason for a problem; for diagnostics, not for the UI */
} np2a_soundfont_info;

/** An opened SoundFont that is not installed yet. */
typedef struct np2a_soundfont np2a_soundfont;

/**
 * Opens and checks a SoundFont without touching the machine [any thread;
 * also before np2a_initialize()]. path is absolute. The file is copied
 * into memory and can be changed or removed after this returns. Returns a
 * handle also when the file cannot be used, and info (may be NULL) says
 * what the file is; NULL only for a NULL path, when memory runs out, and in
 * builds without MIDI output (info->state NONE). The caller owns the handle
 * until it gives it to np2a_midi_install_soundfont(), or frees it with
 * np2a_soundfont_close().
 */
NP2A_API np2a_soundfont *np2a_soundfont_open(const char *path, np2a_soundfont_info *info);

/** Frees a handle that was not installed [any thread]. NULL is ignored. */
NP2A_API void np2a_soundfont_close(np2a_soundfont *soundfont);

/**
 * Makes soundfont the machine's SoundFont, and its path the value of
 * sf2_file, without opening the file again (emulation thread); NULL removes
 * the SoundFont (sf2_file empty: the ports disconnect). Takes ownership of
 * the handle in every case, also on failure. What the ports play goes on
 * with the new SoundFont: programs, controllers and sounding keys carry
 * over. On return the core holds nothing of the previous SoundFont: its
 * synthesizers and its bank are freed. NP2A_ERROR_FAILED, with the previous
 * SoundFont playing on unchanged, for a handle whose file cannot be used or
 * when a synthesizer cannot be created; NP2A_ERROR_STATE before
 * initialisation. info (may be NULL) receives the handle's info, with the
 * problem that made the install fail.
 */
NP2A_API np2a_result np2a_midi_install_soundfont(np2a_soundfont *soundfont, np2a_soundfont_info *info);

/* ---- new disk images ------------------------------------------------------ */

/** Blank floppy image formats (np2a_create_floppy). */
typedef enum np2a_floppy_format {
	NP2A_FLOPPY_D88_2HD = 0,	/**< D88, 2HD (1.25 MB class), unformatted */
	NP2A_FLOPPY_D88_2DD = 1,	/**< D88, 2DD (640 KB class), unformatted */
	NP2A_FLOPPY_D88_2D = 2,		/**< D88, 2D, unformatted */
	NP2A_FLOPPY_RAW_2HD_125 = 3,	/**< raw 1.25 MB (77 x 2 x 8 x 1024), zero-filled */
	NP2A_FLOPPY_RAW_2HD_144 = 4	/**< raw 1.44 MB (80 x 2 x 18 x 512), zero-filled */
} np2a_floppy_format;

/** Blank hard disk image formats (np2a_create_hard_disk). */
typedef enum np2a_hdd_format {
	NP2A_HDD_NHD = 0,	/**< T98-Next NHD; 1..2097151 MB; SASI/IDE and SCSI */
	NP2A_HDD_HDI = 1,	/**< Anex86 HDI; 1..4112 MB; SASI/IDE and SCSI */
	NP2A_HDD_THD = 2,	/**< T98 THD; 5..256 MB; SASI/IDE only */
	NP2A_HDD_VHD = 3,	/**< Virtual98 HDD (.hdd); 2..512 MB; SCSI only */
	NP2A_HDD_NHD_EMPTY = 4,	/**< NHD with a zeroed boot sector for guest initialisation */
	NP2A_HDD_HDI_EMPTY = 5	/**< HDI with a zeroed boot sector for guest initialisation */
} np2a_hdd_format;

/**
 * [any thread] Creates a blank floppy image at path (overwriting a file
 * there). label (UTF-8, may be NULL) names D88 images. Does not touch the
 * emulated machine, so it may run on any thread, also when the core is not
 * initialised.
 */
NP2A_API np2a_result np2a_create_floppy(const char *path, np2a_floppy_format format, const char *label);

/**
 * [any thread] Creates a blank hard disk image of size_mb megabytes at path
 * (overwriting a file there). The first sector contains upstream's boot
 * loader stub unless an _EMPTY variant was selected. NHD and HDI are
 * written in full. THD and HDD use sparse files. Fails with
 * NP2A_ERROR_INVALID_ARGUMENT for sizes outside the format's range.
 */
NP2A_API np2a_result np2a_create_hard_disk(const char *path, np2a_hdd_format format, uint32_t size_mb);

/* ---- state -------------------------------------------------------------- */

/**
 * Saves the machine state (NP2kai statsave format) to path. Audio the core
 * has produced but not yet queued (less than 256 frames) is discarded, so
 * that loading the state later replays exactly the same audio.
 */
NP2A_API np2a_result np2a_state_save(const char *path);

/**
 * Loads a machine state saved by np2a_state_save(). Disk images referenced
 * by the state must still exist at their paths. A build without fmgen
 * (the default) returns NP2A_ERROR_FMGEN_REQUIRED before changing the
 * machine or ejecting disks if the state contains fmgen chip data.
 */
NP2A_API np2a_result np2a_state_load(const char *path);

/**
 * The image files the machine uses, as a state saved now records them (and
 * as loading that state opens them again): one line per image,
 * "<unit>\t<kind>\t<path>\n", unit fdd0-fdd3, ide0-ide3 or scsi0-scsi7,
 * kind fdd, hdd or cd. Empty drives are left out. NP2A_ERROR_INVALID_ARGUMENT
 * when buf is too small. Call between frames.
 */
NP2A_API np2a_result np2a_images_in_use(char *buf, size_t buf_size);

/**
 * Closes the hard disk and CD-ROM image files the core has open, so that
 * everything the machine wrote to them is in the files (the core opens them
 * again when the machine next uses them). Floppy images are written at once,
 * except a D88 image's current track, which is written when the machine
 * moves to another track or the disk is ejected (np2a_terminate() ejects
 * every disk). Call between frames.
 */
NP2A_API np2a_result np2a_images_flush(void);

/* ---- messages ----------------------------------------------------------- */

/** Severity of a core message. */
typedef enum np2a_message_level {
	NP2A_MESSAGE_INFO = 0,
	NP2A_MESSAGE_WARNING = 1,
	NP2A_MESSAGE_ERROR = 2
} np2a_message_level;

/**
 * Receives a message from the core (e.g. "HD image file open error").
 * title and text are UTF-8 and valid only during the call.
 */
typedef void (*np2a_message_callback)(void *context, np2a_message_level level,
				      const char *title, const char *text);

/**
 * Installs (or removes, with NULL) the message callback. Without a callback,
 * messages are queued (up to 32, oldest dropped) for np2a_poll_message().
 */
NP2A_API void np2a_set_message_callback(np2a_message_callback callback, void *context);

/**
 * Takes the oldest queued message. Returns false if the queue is empty.
 * Strings are truncated to the buffer sizes and always NUL-terminated.
 */
NP2A_API bool np2a_poll_message(np2a_message_level *level, char *title, size_t title_size,
				char *text, size_t text_size);

/* ---- debugging ---------------------------------------------------------- */

/**
 * Copies size bytes of guest physical memory starting at address into dst,
 * as the CPU would read them (main memory, text VRAM at 0xA0000, BIOS ROM,
 * ...), without side effects on the machine. For tests and debugging tools.
 */
NP2A_API np2a_result np2a_debug_read_memory(uint32_t address, void *dst, size_t size);

/**
 * Whether a device is connected at a disk unit of the core: unit 0x00-0x03
 * for IDE (or SASI), 0x20-0x27 for SCSI IDs 0-7. True when the unit has a
 * device type other than "not connected" or holds an open image; an IDE
 * CD-ROM drive counts as connected without a disc. Only SCSI IDs 0-3 can be
 * configured; the facade keeps 0x24-0x27 disconnected (see np2a_reset).
 * False for other unit numbers or before initialisation. For tests.
 */
NP2A_API bool np2a_debug_unit_connected(unsigned unit);

/**
 * Lists a directory of the shared folder (hdrvroot) as the guest's Hostdrv
 * driver would see it: dos_dir is a DOS path from the folder's root ("" or
 * "\\" for the root, "\\SUB" for a subdirectory, in Shift_JIS), and buf
 * receives one entry per line, "NAME.EXT" in 8.3 form ("." and ".." for a
 * subdirectory), with a trailing "\\" for directories, in the order Hostdrv
 * returns them. Needs no guest driver and ignores use_hdrv and hdrv_acc. Fails
 * with NP2A_ERROR_IO when the path is not a directory of the folder or the
 * folder cannot be read (an empty directory lists nothing), and with
 * NP2A_ERROR_INVALID_ARGUMENT when buf is too small. Call on the core's
 * thread. For tests.
 */
NP2A_API np2a_result np2a_debug_hostdrv_list(const char *dos_dir, char *buf, size_t buf_size);

/**
 * The I/O ports, interrupts and DMA channel the sound boards took at the last
 * reset, as the core's own state holds them (for tests of what the app says
 * about them). OPNA 0 is the PC-9801-86's FM sound chip (its port is 0188h +
 * base) or a 118's without the 86; OPNA 1 is the 118's next to an 86 (sound
 * IDs 68h and 46h). An OPNA's irq is meaningful only while its timer
 * interrupt is on. The CS4231 fields are the PC-9801-118's (and Mate-X
 * PCM's): the FM port, the PCM interrupt and the DMA channel, 0xff for none.
 */
typedef struct np2a_debug_sound_resources {
	uint16_t opna_base[2];
	uint8_t opna_irq[2];
	uint16_t cs4231_fm_port;
	uint8_t cs4231_irq;
	uint8_t cs4231_dma;
} np2a_debug_sound_resources;

/** Fills out; NP2A_ERROR_STATE before initialisation. */
NP2A_API np2a_result np2a_debug_sound_resources_get(np2a_debug_sound_resources *out);

/**
 * Writes value to an I/O port as the guest's OUT instruction would, between
 * frames (for tests of what a guest can do).
 */
NP2A_API np2a_result np2a_debug_io_out8(uint16_t port, uint8_t value);

/**
 * The exit() calls of upstream code since np2a_initialize(). Upstream ends
 * the process on a few errors it cannot handle (an IDE command the
 * controller does not know); NP2A records the call instead, resets the
 * machine at the end of the frame and posts "Machine reset" with "exit(<status>)
 * at <file>:<line>" (info when the upstream code posted its own message
 * first, else error). where: the first call since the last such reset.
 * pending: the reset is still to come (the call came from
 * np2a_debug_io_out8; the next np2a_run_frame() resets first).
 */
typedef struct np2a_debug_exit {
	uint32_t count;
	int32_t status;
	bool pending;
	char where[128];
} np2a_debug_exit;

NP2A_API np2a_result np2a_debug_exit_get(np2a_debug_exit *out);

/** A part's selection in a MIDI synthesizer (NeiroKit's NeiroSelection). */
typedef struct np2a_debug_midi_part {
	uint8_t map, kind, msb, lsb, program, resolution, has_preset, reason;
	uint16_t bank, preset;
} np2a_debug_midi_part;

/** A MIDI port (0 MPU-PC98II, 1 S-MPU port A, 2 S-MPU port B). */
typedef struct np2a_debug_midi_unit {
	uint8_t board, connected, synth, registered, mixed;	/**< 0 or 1 */
	uint8_t profile;	/**< the NeiroKit profile last configured */
	uint16_t voices;	/**< voices sounding in the port's synthesizer */
	np2a_debug_midi_part part[16];
} np2a_debug_midi_unit;

/**
 * The MIDI device, for tests (emulation thread). registered: the port's
 * stream was put into the core's table since the stream last restarted;
 * mixed: its callback ran since then. stream_frames: frames drained since
 * that restart; after liveness_frames a registered port that has not mixed
 * counts as dropped. gain: the synthesizers' host gain last set.
 */
typedef struct np2a_debug_midi {
	np2a_debug_midi_unit unit[3];
	uint8_t smpu_mute_b, smpu_port_b_ready;	/**< smpu98.muteB, smpu98.portBready */
	uint32_t stream_frames;
	uint32_t liveness_frames;
	float gain;
} np2a_debug_midi;

NP2A_API np2a_result np2a_debug_midi_get(np2a_debug_midi *out);

/** What a MIDI port keeps for state files (np2a_debug_midi_state). */
typedef struct np2a_debug_midi_state_unit {
	/** The section of the last state loaded: 0 none (or a reset since), 1
	    restored with the SoundFont it was saved with, 2 restored with
	    another SoundFont, 3 waiting for a synthesizer, 4 not taken. */
	uint8_t restore;
	uint8_t pending;	/**< a loaded section waits for a synthesizer */
	uint8_t running;	/**< the running status the port follows (0 none) */
	uint8_t in_sysex;	/**< the port is inside a SysEx message */
	uint16_t held;		/**< keys sounding, as the port counts them */
	uint16_t sustain;	/**< bit n: the hold pedal of channel n is down */
	uint16_t restruck;	/**< notes the last restore struck again */
	uint32_t section_bytes;	/**< the size of the port's section in a state saved now; 0 none */
} np2a_debug_midi_state_unit;

/** The MIDI ports' state-file records, for tests (emulation thread).
    file_size: bytes of the loaded SoundFont. */
typedef struct np2a_debug_midi_state {
	np2a_debug_midi_state_unit unit[3];
	uint64_t file_size;
} np2a_debug_midi_state;

NP2A_API np2a_result np2a_debug_midi_state_get(np2a_debug_midi_state *out);

/* ---- settings ----------------------------------------------------------- */

/*
 * Generic access to the core's settings by np2a.ini key (section [NP2A] for
 * the PC-9821 core, [NP2A.PC9801] for the PC-9801 core; a core reads and
 * writes only its own section), values as text in the INI syntax: decimal numbers, hex numbers without
 * prefix for HEX types, "true"/"false" for booleans, space-separated lists
 * for arrays, plain text for strings. np2a_setting_count()/np2a_setting_key()
 * enumerate the keys; np2a_setting_info_get() says what each key holds and
 * when a change takes effect: at once, or at the next np2a_reset().
 */

/** Number of settings keys. Any thread. */
NP2A_API size_t np2a_setting_count(void);
/** Key at index (0..count-1), or NULL. Any thread. */
NP2A_API const char *np2a_setting_key(size_t index);
/** Writes the value of key into buf as text (truncated to buf_size). */
NP2A_API np2a_result np2a_setting_get(const char *key, char *buf, size_t buf_size);
/**
 * Parses value and stores it. Rejects (NP2A_ERROR_INVALID_ARGUMENT, keeping
 * the old value) a number that is not within the setting's minimum and
 * maximum or not one of its choices (np2a_setting_choices), a list without
 * exactly the setting's element count or with an element out of range, a
 * string longer than the setting holds, and a pc_model other than VM, VX or
 * EPSON (any case; stored in upper case). SampleHz takes only the rates
 * np2a_config.sample_rate takes. A change of an NP2A_APPLY_LIVE setting takes
 * effect at once (the facade runs the update the core needs, such as the
 * volume or LCD palette); others take effect at the next np2a_reset().
 * DIPswtch and MEMswtch, which the guest also changes, keep an edit until the
 * next np2a_reset() applies it: until then the guest's own changes to them
 * are not saved.
 */
NP2A_API np2a_result np2a_setting_set(const char *key, const char *value);
/** Writes all settings to np2a.ini in the base directory now. */
NP2A_API np2a_result np2a_settings_save(void);

/** What a setting holds. */
typedef enum np2a_setting_kind {
	NP2A_SETTING_STRING = 0,	/**< text */
	NP2A_SETTING_BOOL = 1,		/**< "true" / "false" */
	NP2A_SETTING_UINT = 2,		/**< decimal unsigned number */
	NP2A_SETTING_SINT = 3,		/**< decimal signed number */
	NP2A_SETTING_HEX = 4,		/**< hexadecimal number without prefix */
	NP2A_SETTING_BYTES = 5		/**< space-separated hexadecimal bytes */
} np2a_setting_kind;

/** When a change of a setting takes effect. */
typedef enum np2a_setting_apply {
	NP2A_APPLY_LIVE = 0,		/**< at once */
	NP2A_APPLY_RESET = 1		/**< at the next np2a_reset() */
} np2a_setting_apply;

/** Flags of np2a_setting_info.flags. */
enum {
	/** Dead or without effect in NP2A: kept in np2a.ini, not to be shown. */
	NP2A_SETTING_HIDDEN = 1,
	/** A file or folder path. */
	NP2A_SETTING_PATH = 2,
	/** The guest changes it too (DIP and memory switches, calendar offset). */
	NP2A_SETTING_GUEST_OWNED = 4,
	/** Only the other machine type's core reads it: this one keeps the value
	    in its section of np2a.ini, where it round-trips, but nothing in this
	    core uses it (the CPUID, FPU and IDE settings in the PC-9801 core;
	    GRCG_EGC and color16b in the PC-9821 core, which always has an EGC
	    and 16 colours). */
	NP2A_SETTING_UNUSED_BY_CORE = 8
};

typedef struct np2a_setting_info {
	np2a_setting_kind kind;
	/** Bytes of a number, elements of a BYTES list, longest STRING in bytes
	    (UTF-8, without the terminator). */
	uint32_t size;
	/** Smallest and largest value of a number or of each BYTES element. */
	int64_t minimum;
	uint64_t maximum;
	/** np2a_setting_apply */
	uint32_t apply;
	/** NP2A_SETTING_* flags */
	uint32_t flags;
} np2a_setting_info;

/** Describes a setting. Any thread, also before np2a_initialize(). */
NP2A_API np2a_result np2a_setting_info_get(const char *key, np2a_setting_info *info);

/**
 * Writes the default value of key into buf, as np2a_setting_get() would
 * write it on a core started without np2a.ini: the core's defaults
 * (pccore_setdefault). Any thread, also before np2a_initialize().
 */
NP2A_API np2a_result np2a_setting_default(const char *key, char *buf, size_t buf_size);

/**
 * For a number setting that takes only some values (clk_base, SampleHz, the
 * DMA channels of sound boards), copies up to capacity of them into values
 * and returns how many there are; 0 for a setting without choices (any
 * value from minimum to maximum) or an unknown key. Any thread, also
 * before np2a_initialize().
 */
NP2A_API size_t np2a_setting_choices(const char *key, uint64_t *values, size_t capacity);

/*
 * CPU type presets: the CPU types of NP2kai for Windows' Configure dialog
 * (windows/dialog/d_config.cpp), which set the CPUID settings (cpu_fami,
 * cpu_mode, cpu_step, cpu_feat, cpu_fecx, cpu_f_ex, cpu_fxcx, cpu_eflg,
 * cpu_brid) together. They take effect at the next np2a_reset(). The
 * PC-9801 core has no CPUID and no presets: the count is 0, current and
 * match are -1, and apply and cpuid fail with NP2A_ERROR_INVALID_ARGUMENT.
 */

/** Number of presets. Any thread. */
NP2A_API size_t np2a_cpu_preset_count(void);
/** Product name of a preset (not localised), or NULL. Any thread. */
NP2A_API const char *np2a_cpu_preset_name(size_t index);
/** Index of the preset that the CPUID settings match, or -1 (custom). */
NP2A_API int np2a_cpu_preset_current(void);
/** Sets the CPUID settings to a preset. */
NP2A_API np2a_result np2a_cpu_preset_apply(size_t index);

/** CPUID setting values: cpu_fami, cpu_mode, cpu_step, cpu_feat, cpu_fecx,
    cpu_f_ex, cpu_fxcx, cpu_eflg and cpu_brid. */
typedef struct np2a_cpuid {
	uint32_t family;
	uint32_t model;
	uint32_t stepping;
	uint32_t feature;
	uint32_t feature_ecx;
	uint32_t feature_ex;
	uint32_t feature_ex_ecx;
	uint32_t eflags_mask;
	uint32_t brandid;
	/** The preset leaves cpu_fxcx as it is (Neko Processor II). */
	bool keeps_feature_ex_ecx;
} np2a_cpuid;

/** The values np2a_cpu_preset_apply() would set for a preset. Any thread,
    also before np2a_initialize(). */
NP2A_API np2a_result np2a_cpu_preset_cpuid(size_t index, np2a_cpuid *cpuid);
/** Index of the preset that values match, by the rules of
    np2a_cpu_preset_current(), or -1 (custom). Reads only its argument: any
    thread, also before np2a_initialize(). */
NP2A_API int np2a_cpu_preset_match(const np2a_cpuid *cpuid);

/* ---- calendar ----------------------------------------------------------- */

/** A date and time of the guest's clock. */
typedef struct np2a_datetime {
	uint16_t year;		/**< 1980-2079 */
	uint8_t month;		/**< 1-12 */
	uint8_t day;		/**< 1-31 */
	uint8_t hour;		/**< 0-23 */
	uint8_t minute;		/**< 0-59 */
	uint8_t second;		/**< 0-59 */
} np2a_datetime;

/**
 * Reads the virtual calendar: the clock the guest sees while the calendar
 * setting is false. NP2A_ERROR_STATE before np2a_initialize().
 */
NP2A_API np2a_result np2a_calendar_get(np2a_datetime *datetime);

/**
 * Sets the virtual calendar, as NP2kai for Windows' Calendar dialog does.
 * While the calendar setting is false (virtual), the offset from the host's
 * clock is stored in CAL_VOFS, so the guest's clock keeps it across launches;
 * while it is true (real time) the guest sees the host's clock and CAL_VOFS
 * is left alone. NP2A_ERROR_INVALID_ARGUMENT for a date or time out of
 * range, NP2A_ERROR_STATE before np2a_initialize().
 */
NP2A_API np2a_result np2a_calendar_set(const np2a_datetime *datetime);

/**
 * As np2a_initialize(), overriding sf2_file before opening the first bank.
 * NULL keeps np2a.ini's value, "" clears it. A path must fit sf2_file.
 * Builds without MIDI output ignore the override.
 */
NP2A_API np2a_result np2a_initialize_with_soundfont(const np2a_config *config, const char *soundfont);

/** NeiroKit header version compiled into this core, or NULL in a build
    without MIDI output. Static storage, any thread. */
NP2A_API const char *np2a_neirokit_version(void);

/** RS on the PC-9821. Select a backend between frames on the CPU thread.
    Selection preserves registers, time, RAM and peripherals. The active
    paths can differ from the request on a host without JIT, HVF or TSO. */
typedef enum np2a_rs_backend {
	NP2A_RS_AUTOMATIC = 0,
	NP2A_RS_PORTABLE = 1,
	NP2A_RS_VM_TSO = 2,
	NP2A_RS_VM_ARM = 3,
	/** Adaptive CPU boost. Alters guest instruction timing for the RS model. */
	NP2A_RS_TURBO = 4
} np2a_rs_backend;

typedef struct np2a_rs_status {
	np2a_rs_backend requested;
	bool jit, vm, tso;
	bool apic_present;	/**< APIC board fitted at reset or restored from a state. */
	/** Cumulative since machine creation, including across switches. */
	uint64_t decoded, scalar, assists, boundary, compiled;
	uint64_t runs, iterations, memory_runs, rejected, virtual_runs, virtual_errors, virtual_memory_runs;
	/** Multiprocessor counters since reset. See rs_processors below. */
	uint32_t requested_cpus, processors, online_mask;
	uint64_t starts, slices, ipis;
	/** Host execution since machine creation. Parallel counts attempts
	    including retries. Batches and jobs count committed work only.
	    User counts include only fully paged ring 3 batches. Peak is
	    sampled overlap of worker intervals with NP2A_RS_STATS set. */
	uint64_t batches, parallel, jobs, conflicts, user_batches, user_parallel;
	uint32_t peak;
	/** Target ratio on eligible paths at the next frame (zero if inactive).
	    Cumulative extra work and limited frames since reset or selection. */
	uint32_t boost;
	uint64_t boost_saved, boost_limited;
	/** NPCLIP endpoint. No text is included. A zero session means the
	    device is off. A zero limit means the driver is not ready. */
	uint32_t text_session, text_limit, text_pending, text_received, text_bytes;
} np2a_rs_status;

/** Both return NP2A_ERROR_STATE for an inactive or non-RS core. */
NP2A_API np2a_result np2a_rs_select(np2a_rs_backend mode);
NP2A_API np2a_result np2a_rs_get_status(np2a_rs_status *out);

/** Request 1, 2, 4 or 8 processors at next reset. Multiple processors
 * require the RS-CPU (IA-32) preset and simulated BIOS. Check processors
 * after reset and online_mask after the guest has started the APs.
 * Processor zero, the bootstrap processor, is always online. */
NP2A_API np2a_result np2a_rs_processors(uint32_t count);

/** Explicit NPCLIP transfers on the emulation thread. UTF-16LE byte
    counts exclude NUL. Use the identifiers from the latest rs_status.
    Receiving consumes one complete update. Neither touches macOS. */
NP2A_API bool np2a_rs_text_send(uint32_t session, const uint8_t *text, uint32_t bytes);
NP2A_API bool np2a_rs_text_receive(uint32_t session, uint32_t generation, uint8_t *text, uint32_t bytes);

/** Like joystick_set, with one matching sample for the optional NPJOY
 *  adapter. Axes are left/top 0, right/bottom 65535, center 32768.
 *  face holds A, B, X, Y in bits 0...3 before sound-board remapping. */
NP2A_API void np2a_joystick_sample(bool connected, uint32_t buttons, uint16_t x, uint16_t y, uint8_t face);

/**
 * [any thread] Optional NP21/W seamless mouse. Coordinates span 0...65535
 * from the top left of the guest image. Set available to false on capture,
 * leaving the image, or losing focus. Off by default.
 */
NP2A_API void np2a_mouse_position(bool available, uint16_t x, uint16_t y);
/** [any thread] The guest has read an available position since entry. */
NP2A_API bool np2a_mouse_position_used(void);

/**
 * [core thread] Authorise the selected read-only NT share for this session.
 * NULL revokes access. An INI path or a saved state cannot grant access.
 */
NP2A_API bool np2a_rs_share_folder(const char *folder);

/**
 * [core thread] During silent fast forward, continue running the chips and
 * MIDI mixer, but keep their output out of the playback queue. Returns the
 * cumulative number of stereo frames skipped since initialization.
 */
NP2A_API uint64_t np2a_audio_fast_forward(bool enabled);
/** [audio thread] Changes at each transition, odd while silently advancing. */
NP2A_API uint32_t np2a_audio_output_epoch(void) NP2A_NONBLOCKING;

/** [any thread] Signed vertical detents for an attached seamless wheel driver.
 * No relative motion or key events are generated for legacy guests. */
NP2A_API void np2a_mouse_wheel(int32_t steps);

/** [core thread] Optional native scanout for a GPU presenter. On success
 * the primary plane contains either all rows (odd == NULL), or even rows
 * only. In the latter case the second plane contains odd rows. Both have
 * the same pitch, in pixels. Lifetime as for np2a_get_framebuffer.
 * Use np2a_get_framebuffer for other modes and for BGRX screenshots. */
typedef struct np2a_rgb565 {
	const uint16_t *primary;
	const uint16_t *odd;
	int32_t width, height, pitch;
	bool dirty, size_changed;
} np2a_rgb565;

NP2A_API bool np2a_get_rgb565(np2a_rgb565 *frame);

/** [core thread] A single run_frame, additionally delivering completed
 * RS-GPU page flips as they become visible, including multiple flips
 * within a PC-98 refresh interval. The callback receives tightly packed
 * BGRX pixels valid only during the call. Do not re-enter the core.
 * Delivery consumes the dirty flag for that picture only. Poll the usual
 * framebuffer after the call for later writes, mode changes and non-RS
 * displays. With RS-GPU timing enabled, render_id identifies a newly
 * rendered frame in that trace and scene_ends is the cumulative number
 * of completed scenes. Other flips carry two zeros. Neither pointer
 * is retained after the function returns. */
typedef void (*np2a_flip_callback)(void *context, const uint32_t *pixels,
                                   uint32_t width, uint32_t height, uint64_t render_id,
                                   uint64_t scene_ends);
NP2A_API void np2a_run_frame_with_flips(np2a_flip_callback callback, void *context);

/**
 * [core thread] External images actually read at the last reset. Independent
 * of pending settings and later changes to files. FONT means at least one
 * character bank was read from a font file, including an explicit selection.
 * A warm guest reset can retain that font. After loading a state, return only
 * NP2A_LOADED_RESTORED until reset. The state does not record the sources.
 */
enum {
	NP2A_LOADED_BIOS = 1 << 0,
	NP2A_LOADED_IDE = 1 << 1,
	NP2A_LOADED_SOUND = 1 << 2,
	NP2A_LOADED_SCSI = 1 << 3,
	NP2A_LOADED_GPIB = 1 << 4,
	NP2A_LOADED_PCI = 1 << 5,
	NP2A_LOADED_FONT = 1 << 6,
	NP2A_LOADED_RESTORED = 1 << 7
};
NP2A_API uint32_t np2a_loaded_roms(void);

#ifdef __cplusplus
}
#endif

#endif /* NP2A_H */
