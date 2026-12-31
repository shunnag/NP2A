/*
 * NP2A port layer: the entry of a build of the core (NP2ACoreAPI.h).
 *
 * Generated from NP2A.h by Scripts/gen-core-api; do not edit.
 *
 * Compiled into both core targets. Package.swift names the entry and the
 * build per target: NP2A_CORE_ENTRY is np2a_core_ia32 in NP2Core and
 * np2a_core_i286 in NP2Core98, NP2A_CORE_VARIANT "ia32" or "i286". The entry
 * has default visibility, so it stays global where the rest of the target
 * is hidden.
 *
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 */

#include "NP2ACoreAPI.h"

#if !defined(NP2A_CORE_ENTRY) || !defined(NP2A_CORE_VARIANT) || !defined(NP2A_IN_CORE)
#error "np2a_entry.c: Package.swift defines NP2A_CORE_ENTRY, NP2A_CORE_VARIANT and NP2A_IN_CORE for each core target"
#endif

__attribute__((visibility("default")))
const np2a_core_api *NP2A_CORE_ENTRY(void)
{
	static const np2a_core_api api = {
		.api_version = NP2A_API_VERSION,
		.variant = NP2A_CORE_VARIANT,
		.config_init = np2a_config_init,
		.initialize = np2a_initialize,
		.terminate = np2a_terminate,
		.is_initialized = np2a_is_initialized,
		.set_save_on_terminate = np2a_set_save_on_terminate,
		.has_feature = np2a_has_feature,
		.core_kind_get = np2a_core_kind_get,
		.reset = np2a_reset,
		.run_frame = np2a_run_frame,
		.frame_count = np2a_frame_count,
		.emulated_time_ns = np2a_emulated_time_ns,
		.core_version = np2a_core_version,
		.get_framebuffer = np2a_get_framebuffer,
		.audio_sample_rate = np2a_audio_sample_rate,
		.audio_pull = np2a_audio_pull,
		.audio_available = np2a_audio_available,
		.audio_capacity = np2a_audio_capacity,
		.key_down = np2a_key_down,
		.key_up = np2a_key_up,
		.key_release_all = np2a_key_release_all,
		.keyboard_locks = np2a_keyboard_locks,
		.mouse_move = np2a_mouse_move,
		.mouse_buttons = np2a_mouse_buttons,
		.joystick_set = np2a_joystick_set,
		.fdd_insert = np2a_fdd_insert,
		.fdd_eject = np2a_fdd_eject,
		.fdd_get = np2a_fdd_get,
		.hdd_set = np2a_hdd_set,
		.hdd_get = np2a_hdd_get,
		.cd_drive = np2a_cd_drive,
		.cd_insert = np2a_cd_insert,
		.cd_get = np2a_cd_get,
		.drive_status = np2a_drive_status,
		.midi_status_get = np2a_midi_status_get,
		.midi_load_soundfont_fd = np2a_midi_load_soundfont_fd,
		.midi_panic = np2a_midi_panic,
		.soundfont_open = np2a_soundfont_open,
		.soundfont_close = np2a_soundfont_close,
		.midi_install_soundfont = np2a_midi_install_soundfont,
		.create_floppy = np2a_create_floppy,
		.create_hard_disk = np2a_create_hard_disk,
		.state_save = np2a_state_save,
		.state_load = np2a_state_load,
		.images_in_use = np2a_images_in_use,
		.images_flush = np2a_images_flush,
		.set_message_callback = np2a_set_message_callback,
		.poll_message = np2a_poll_message,
		.debug_read_memory = np2a_debug_read_memory,
		.debug_unit_connected = np2a_debug_unit_connected,
		.debug_hostdrv_list = np2a_debug_hostdrv_list,
		.debug_sound_resources_get = np2a_debug_sound_resources_get,
		.debug_io_out8 = np2a_debug_io_out8,
		.debug_exit_get = np2a_debug_exit_get,
		.debug_midi_get = np2a_debug_midi_get,
		.debug_midi_state_get = np2a_debug_midi_state_get,
		.setting_count = np2a_setting_count,
		.setting_key = np2a_setting_key,
		.setting_get = np2a_setting_get,
		.setting_set = np2a_setting_set,
		.settings_save = np2a_settings_save,
		.setting_info_get = np2a_setting_info_get,
		.setting_default = np2a_setting_default,
		.setting_choices = np2a_setting_choices,
		.cpu_preset_count = np2a_cpu_preset_count,
		.cpu_preset_name = np2a_cpu_preset_name,
		.cpu_preset_current = np2a_cpu_preset_current,
		.cpu_preset_apply = np2a_cpu_preset_apply,
		.cpu_preset_cpuid = np2a_cpu_preset_cpuid,
		.cpu_preset_match = np2a_cpu_preset_match,
		.calendar_get = np2a_calendar_get,
		.calendar_set = np2a_calendar_set,
		.initialize_with_soundfont = np2a_initialize_with_soundfont,
		.neirokit_version = np2a_neirokit_version,
		.rs_select = np2a_rs_select,
		.rs_get_status = np2a_rs_get_status,
		.rs_processors = np2a_rs_processors,
		.rs_text_send = np2a_rs_text_send,
		.rs_text_receive = np2a_rs_text_receive,
		.joystick_sample = np2a_joystick_sample,
		.mouse_position = np2a_mouse_position,
		.mouse_position_used = np2a_mouse_position_used,
		.rs_share_folder = np2a_rs_share_folder,
		.audio_fast_forward = np2a_audio_fast_forward,
		.audio_output_epoch = np2a_audio_output_epoch,
		.mouse_wheel = np2a_mouse_wheel,
		.get_rgb565 = np2a_get_rgb565,
		.run_frame_with_flips = np2a_run_frame_with_flips,
		.loaded_roms = np2a_loaded_roms,
	};
	return &api;
}
