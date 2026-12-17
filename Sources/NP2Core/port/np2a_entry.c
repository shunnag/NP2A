/*
 * NP2A port layer: the entry point of a build of the core (NP2ACoreEntry.h).
 *
 * Compiled into both core targets. Package.swift names the entry and the
 * build per target: NP2A_CORE_ENTRY is np2a_core_ia32 in NP2Core and
 * np2a_core_i286 in NP2Core98, NP2A_CORE_VARIANT "ia32" or "i286". The entry
 * has default visibility, so it stays global where the rest of the target
 * is hidden.
 *
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 */

#include "NP2ACoreEntry.h"

#if !defined(NP2A_CORE_ENTRY) || !defined(NP2A_CORE_VARIANT)
#error "np2a_entry.c: Package.swift defines NP2A_CORE_ENTRY and NP2A_CORE_VARIANT for each core target"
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
		.has_feature = np2a_has_feature,
		.run_frame = np2a_run_frame,
		.frame_count = np2a_frame_count,
		.fdd_insert = np2a_fdd_insert,
		.hdd_set = np2a_hdd_set,
		.cd_drive = np2a_cd_drive,
		.debug_read_memory = np2a_debug_read_memory,
	};
	return &api;
}
