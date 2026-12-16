/*
 * NP2A.h: C facade of the NP2A emulator core.
 *
 * This header is the only interface between the core (upstream NP2kai plus
 * the NP2A port layer) and everything above it (Swift, frontends, tools).
 * It is plain C so that Swift can import it directly.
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
 * Threading contract
 *
 *   - "Emulation thread": the thread that called np2a_initialize(). Every
 *     function not marked otherwise must be called from that thread only, and
 *     never concurrently with another facade call. This includes
 *     np2a_run_frame(), np2a_get_framebuffer(), drive, state and settings
 *     functions.
 *   - [any thread]: input functions (np2a_key_*, np2a_mouse_*) and
 *     np2a_audio_available(). Input events are queued and applied at the start
 *     of the next np2a_run_frame().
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
 *   Everything the core reads or writes by name lives in the base directory:
 *   the settings file (np2a.ini), BIOS/font/sound ROM files (bios.rom,
 *   font.rom, sound.rom, ...; all optional), and the font cache font.tmp
 *   that the core generates from a system font when no font ROM is present.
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

/** Version of this interface. Bumped on incompatible changes. */
#define NP2A_API_VERSION 1

/** Result codes. Zero is success; all errors are negative. */
typedef enum np2a_result {
	NP2A_OK = 0,
	NP2A_ERROR_INVALID_ARGUMENT = -1,	/**< bad argument (range, NULL) */
	NP2A_ERROR_STATE = -2,			/**< not initialised / already initialised */
	NP2A_ERROR_IO = -3,			/**< a file could not be read or written */
	NP2A_ERROR_FAILED = -4			/**< the core reported a failure */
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
	/** Extended memory size in MB; the core caps it at 4000 (MEMORY_MAXSIZE
	    with SUPPORT_LARGE_MEMORY). UINT32_MAX = keep. */
	uint32_t memory_mb;
	/** Audio sample rate: 11025, 22050, 44100, 48000, 88200 or 96000;
	    0 = keep (default 44100). */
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
} np2a_config;

/** Fills *config with defaults (all "keep", load_settings = true). */
void np2a_config_init(np2a_config *config);

/* ---- lifecycle ---------------------------------------------------------- */

/**
 * Creates the emulated machine and resets it. Fails with NP2A_ERROR_STATE if
 * already initialised. The calling thread becomes the emulation thread.
 */
np2a_result np2a_initialize(const np2a_config *config);

/** Shuts the machine down. Safe to call when not initialised. */
void np2a_terminate(void);

/** True between a successful np2a_initialize() and np2a_terminate(). */
bool np2a_is_initialized(void);

/**
 * Hardware reset. Settings changed through np2a_setting_set() that need a
 * reset (most machine settings) take effect here.
 */
void np2a_reset(void);

/**
 * Runs the machine for one emulated video frame (one vertical sync period,
 * about 1/56.4 s in the default 24.8 kHz mode), renders the frame into the
 * framebuffer, and moves the audio produced during that frame into the audio
 * queue. Pacing (calling it at the right rate) is the caller's job; the
 * audio queue level (np2a_audio_available) is a good clock.
 */
void np2a_run_frame(void);

/** Number of frames run since np2a_initialize(). */
uint64_t np2a_frame_count(void);

/** Upstream NP2kai version string (e.g. "0.86.0.22 5939e0c"). Any thread. */
const char *np2a_core_version(void);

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
np2a_result np2a_get_framebuffer(np2a_framebuffer *fb);

/* ---- audio -------------------------------------------------------------- */

/** Sample rate of the audio produced by the core (0 if not initialised). */
uint32_t np2a_audio_sample_rate(void);

/**
 * [audio thread] Copies up to 'frames' stereo frames of interleaved signed
 * 16-bit samples (L, R, L, R, ...) from the audio queue into dst
 * (2 * frames int16_t). If the queue holds fewer frames, the rest of dst is
 * filled with silence. Returns the number of frames that came from the
 * emulator (the rest is padding).
 */
size_t np2a_audio_pull(int16_t *dst, size_t frames);

/** [any thread] Stereo frames currently waiting in the audio queue. */
size_t np2a_audio_available(void);

/** [any thread] Capacity of the audio queue in stereo frames. When the queue
    is full, newly produced audio is dropped. */
size_t np2a_audio_capacity(void);

/* ---- input -------------------------------------------------------------- */

/*
 * Keys use PC-98 key codes (the keyboard's make codes 0x00-0x7f, e.g.
 * 0x00 ESC, 0x1c RETURN, 0x34 SPACE, 0x62 F1, 0x70 SHIFT, 0x74 CTRL).
 */

/** [any thread] Key pressed. */
void np2a_key_down(uint8_t pc98_code);
/** [any thread] Key released. */
void np2a_key_up(uint8_t pc98_code);
/** [any thread] Releases every key (use when the host window loses focus). */
void np2a_key_release_all(void);

/** [any thread] Relative mouse motion in host pixels (accumulated). */
void np2a_mouse_move(int32_t dx, int32_t dy);
/** [any thread] Current state of the mouse buttons. */
void np2a_mouse_buttons(bool left, bool right);

/* ---- drives ------------------------------------------------------------- */

/** Number of floppy drives addressed by the facade (0..3). */
#define NP2A_FDD_COUNT 4

/**
 * Inserts a floppy image (D88/D98, FDI, HDM, XDF, NFD, DCP, ...). Before the
 * first frame after initialise/reset the disk is ready at once (so the
 * machine can boot from it); later it goes through the usual eject/insert
 * delay so that the guest sees a disk change. The image is opened read-only
 * if read_only is true or the file is not writable.
 */
np2a_result np2a_fdd_insert(int drive, const char *path, bool read_only);

/** Ejects the floppy in the drive (no-op if empty). */
np2a_result np2a_fdd_eject(int drive);

/** Hard disk / CD slots. */
typedef enum np2a_hdd_slot {
	NP2A_HDD_IDE0 = 0x00,	/**< IDE primary master (SASI #0 on non-IDE machines) */
	NP2A_HDD_IDE1 = 0x01,	/**< IDE primary slave (SASI #1) */
	NP2A_HDD_IDE2 = 0x02,	/**< IDE secondary master */
	NP2A_HDD_IDE3 = 0x03,	/**< IDE secondary slave (CD-ROM by default) */
	NP2A_HDD_SCSI0 = 0x20,
	NP2A_HDD_SCSI1 = 0x21,
	NP2A_HDD_SCSI2 = 0x22,
	NP2A_HDD_SCSI3 = 0x23
} np2a_hdd_slot;

/**
 * Sets (or clears, with path NULL or "") the hard disk image of a slot
 * (HDI, NHD, THD, VHD, HDD, ...). Takes effect at the next np2a_reset().
 */
np2a_result np2a_hdd_set(np2a_hdd_slot slot, const char *path);

/** Drive status bits (np2a_drive_status). */
enum {
	NP2A_DRIVE_FDD0_INSERTED = 1u << 0,	/**< FDD n inserted: bit n (0..3) */
	NP2A_DRIVE_FDD0_ACCESS = 1u << 4,	/**< FDD n accessed recently: bit 4+n */
	NP2A_DRIVE_HDD_ACCESS = 1u << 8,	/**< any hard disk / CD accessed recently */
	NP2A_DRIVE_CD_ACCESS = 1u << 9		/**< a CD drive accessed recently */
};

/**
 * Drive LED state. "Recently" means during one of the last few frames, so
 * that a frontend polling once per frame sees a visible blink.
 */
uint32_t np2a_drive_status(void);

/* ---- state -------------------------------------------------------------- */

/**
 * Saves the machine state (NP2kai statsave format) to path. Audio the core
 * has produced but not yet queued (less than 256 frames) is discarded, so
 * that loading the state later replays exactly the same audio.
 */
np2a_result np2a_state_save(const char *path);

/**
 * Loads a machine state saved by np2a_state_save(). Disk images referenced
 * by the state must still exist at their paths. A build without fmgen
 * (NP2A_FMGEN=0) cannot restore a state saved while fmgen was in use: it
 * resets the machine and returns NP2A_ERROR_FAILED.
 */
np2a_result np2a_state_load(const char *path);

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
void np2a_set_message_callback(np2a_message_callback callback, void *context);

/**
 * Takes the oldest queued message. Returns false if the queue is empty.
 * Strings are truncated to the buffer sizes and always NUL-terminated.
 */
bool np2a_poll_message(np2a_message_level *level, char *title, size_t title_size,
		       char *text, size_t text_size);

/* ---- settings ----------------------------------------------------------- */

/*
 * Generic access to the core's settings by np2a.ini key (section [NP2A]),
 * values as text in the INI syntax: decimal numbers, hex numbers without
 * prefix for HEX types, "true"/"false" for booleans, space-separated lists
 * for arrays, plain text for strings. np2a_setting_count()/np2a_setting_key()
 * enumerate the keys. Most machine settings take effect at the next
 * np2a_reset().
 */

/** Number of settings keys. Any thread. */
size_t np2a_setting_count(void);
/** Key at index (0..count-1), or NULL. Any thread. */
const char *np2a_setting_key(size_t index);
/** Writes the value of key into buf as text (truncated to buf_size). */
np2a_result np2a_setting_get(const char *key, char *buf, size_t buf_size);
/** Parses value and stores it. */
np2a_result np2a_setting_set(const char *key, const char *value);
/** Writes all settings to np2a.ini in the base directory now. */
np2a_result np2a_settings_save(void);

#ifdef __cplusplus
}
#endif

#endif /* NP2A_H */
