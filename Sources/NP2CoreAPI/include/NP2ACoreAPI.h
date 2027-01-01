/*
 * NP2ACoreAPI.h: the function table of a build of the core.
 *
 * Generated from NP2A.h by Scripts/gen-core-api; do not edit. Run the script
 * after changing a function of NP2A.h; "Scripts/gen-core-api --check" fails
 * while this file or port/np2a_entry.c is out of date.
 *
 * The package links two builds of the core into one binary: NP2Core, the
 * PC-9821 core (upstream's np21kai configuration, IA-32 CPU), and NP2Core98,
 * the PC-9801 core (np2kai, i286 CPU). Both are compiled with hidden
 * visibility: each exports one symbol, its entry below, and the rest of it
 * is reached through the table that entry returns. The tables are constant
 * data of the cores, valid for the life of the process.
 *
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 */

#ifndef NP2A_CORE_API_H
#define NP2A_CORE_API_H

#include "NP2A.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The members are _Nonnull, so Swift imports them as functions rather than
   optionals; the pointer parameters keep NP2A.h's unspecified nullability. */
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wnullability-completeness"

/**
 * The functions of one build of the core. Each member is the NP2A.h function
 * of the same name with the np2a_ prefix and behaves as documented there,
 * for that core: the two builds have separate state, so a call through one
 * core's table never reaches the other.
 */
typedef struct np2a_core_api {
	/** NP2A_API_VERSION of the build. */
	int api_version;
	/** NP2A_CORE_VARIANT of the build: "ia32" (PC-9821) or "i286" (PC-9801). */
	const char *_Nonnull variant;
	void (*_Nonnull config_init)(np2a_config *config);
	np2a_result (*_Nonnull initialize)(const np2a_config *config);
	void (*_Nonnull terminate)(void);
	bool (*_Nonnull is_initialized)(void);
	void (*_Nonnull set_save_on_terminate)(bool save);
	bool (*_Nonnull has_feature)(np2a_feature feature);
	np2a_core_kind (*_Nonnull core_kind_get)(void);
	void (*_Nonnull reset)(void);
	void (*_Nonnull run_frame)(void);
	uint64_t (*_Nonnull frame_count)(void);
	uint64_t (*_Nonnull emulated_time_ns)(void);
	const char *(*_Nonnull core_version)(void);
	np2a_result (*_Nonnull get_framebuffer)(np2a_framebuffer *fb);
	uint32_t (*_Nonnull audio_sample_rate)(void);
	size_t (*_Nonnull audio_pull)(int16_t *dst, size_t frames) NP2A_NONBLOCKING;
	size_t (*_Nonnull audio_available)(void) NP2A_NONBLOCKING;
	size_t (*_Nonnull audio_capacity)(void);
	void (*_Nonnull key_down)(uint8_t pc98_code);
	void (*_Nonnull key_up)(uint8_t pc98_code);
	void (*_Nonnull key_release_all)(void);
	uint32_t (*_Nonnull keyboard_locks)(void);
	void (*_Nonnull mouse_move)(int32_t dx, int32_t dy);
	void (*_Nonnull mouse_buttons)(bool left, bool right);
	void (*_Nonnull joystick_set)(bool connected, uint32_t buttons);
	np2a_result (*_Nonnull fdd_insert)(int drive, const char *path, bool read_only);
	np2a_result (*_Nonnull fdd_eject)(int drive);
	np2a_result (*_Nonnull fdd_get)(int drive, char *path, size_t path_size, np2a_fdd_state *state);
	np2a_result (*_Nonnull hdd_set)(np2a_hdd_slot slot, const char *path);
	np2a_result (*_Nonnull hdd_get)(np2a_hdd_slot slot, char *path, size_t path_size);
	int (*_Nonnull cd_drive)(void);
	np2a_result (*_Nonnull cd_insert)(const char *path);
	np2a_result (*_Nonnull cd_get)(char *path, size_t path_size);
	uint32_t (*_Nonnull drive_status)(void);
	np2a_result (*_Nonnull midi_status_get)(np2a_midi_status *out);
	np2a_result (*_Nonnull midi_load_soundfont_fd)(int fd);
	np2a_result (*_Nonnull midi_panic)(void);
	np2a_soundfont *(*_Nonnull soundfont_open)(const char *path, np2a_soundfont_info *info);
	void (*_Nonnull soundfont_close)(np2a_soundfont *soundfont);
	np2a_result (*_Nonnull midi_install_soundfont)(np2a_soundfont *soundfont, np2a_soundfont_info *info);
	np2a_result (*_Nonnull create_floppy)(const char *path, np2a_floppy_format format, const char *label);
	np2a_result (*_Nonnull create_hard_disk)(const char *path, np2a_hdd_format format, uint32_t size_mb);
	np2a_result (*_Nonnull state_save)(const char *path);
	np2a_result (*_Nonnull state_load)(const char *path);
	np2a_result (*_Nonnull images_in_use)(char *buf, size_t buf_size);
	np2a_result (*_Nonnull images_flush)(void);
	void (*_Nonnull set_message_callback)(np2a_message_callback callback, void *context);
	bool (*_Nonnull poll_message)(np2a_message_level *level, char *title, size_t title_size, char *text, size_t text_size);
	np2a_result (*_Nonnull debug_read_memory)(uint32_t address, void *dst, size_t size);
	bool (*_Nonnull debug_unit_connected)(unsigned unit);
	np2a_result (*_Nonnull debug_hostdrv_list)(const char *dos_dir, char *buf, size_t buf_size);
	np2a_result (*_Nonnull debug_sound_resources_get)(np2a_debug_sound_resources *out);
	np2a_result (*_Nonnull debug_io_out8)(uint16_t port, uint8_t value);
	np2a_result (*_Nonnull debug_exit_get)(np2a_debug_exit *out);
	np2a_result (*_Nonnull debug_midi_get)(np2a_debug_midi *out);
	np2a_result (*_Nonnull debug_midi_state_get)(np2a_debug_midi_state *out);
	size_t (*_Nonnull setting_count)(void);
	const char *(*_Nonnull setting_key)(size_t index);
	np2a_result (*_Nonnull setting_get)(const char *key, char *buf, size_t buf_size);
	np2a_result (*_Nonnull setting_set)(const char *key, const char *value);
	np2a_result (*_Nonnull settings_save)(void);
	np2a_result (*_Nonnull setting_info_get)(const char *key, np2a_setting_info *info);
	np2a_result (*_Nonnull setting_default)(const char *key, char *buf, size_t buf_size);
	size_t (*_Nonnull setting_choices)(const char *key, uint64_t *values, size_t capacity);
	size_t (*_Nonnull cpu_preset_count)(void);
	const char *(*_Nonnull cpu_preset_name)(size_t index);
	int (*_Nonnull cpu_preset_current)(void);
	np2a_result (*_Nonnull cpu_preset_apply)(size_t index);
	np2a_result (*_Nonnull cpu_preset_cpuid)(size_t index, np2a_cpuid *cpuid);
	int (*_Nonnull cpu_preset_match)(const np2a_cpuid *cpuid);
	np2a_result (*_Nonnull calendar_get)(np2a_datetime *datetime);
	np2a_result (*_Nonnull calendar_set)(const np2a_datetime *datetime);
	np2a_result (*_Nonnull initialize_with_soundfont)(const np2a_config *config, const char *soundfont);
	const char *(*_Nonnull neirokit_version)(void);
	np2a_result (*_Nonnull rs_select)(np2a_rs_backend mode);
	np2a_result (*_Nonnull rs_get_status)(np2a_rs_status *out);
	np2a_result (*_Nonnull rs_processors)(uint32_t count);
	bool (*_Nonnull rs_text_send)(uint32_t session, const uint8_t *text, uint32_t bytes);
	bool (*_Nonnull rs_text_receive)(uint32_t session, uint32_t generation, uint8_t *text, uint32_t bytes);
	void (*_Nonnull joystick_sample)(bool connected, uint32_t buttons, uint16_t x, uint16_t y, uint8_t face);
	void (*_Nonnull mouse_position)(bool available, uint16_t x, uint16_t y);
	bool (*_Nonnull mouse_position_used)(void);
	bool (*_Nonnull rs_share_folder)(const char *folder);
	uint64_t (*_Nonnull audio_fast_forward)(bool enabled);
	uint32_t (*_Nonnull audio_output_epoch)(void) NP2A_NONBLOCKING;
	void (*_Nonnull mouse_wheel)(int32_t steps);
	bool (*_Nonnull get_rgb565)(np2a_rgb565 *frame);
	void (*_Nonnull run_frame_with_flips)(np2a_flip_callback callback, void *context);
	uint32_t (*_Nonnull loaded_roms)(void);
} np2a_core_api;

/** The PC-9821 core (NP2Core: IA-32 CPU). */
__attribute__((visibility("default")))
const np2a_core_api *_Nonnull np2a_core_ia32(void);

/** The PC-9801 core (NP2Core98: i286 CPU). */
__attribute__((visibility("default")))
const np2a_core_api *_Nonnull np2a_core_i286(void);

#pragma clang diagnostic pop

#ifdef __cplusplus
}
#endif

#endif /* NP2A_CORE_API_H */
