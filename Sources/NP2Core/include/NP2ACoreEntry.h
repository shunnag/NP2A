/*
 * NP2ACoreEntry.h: the entry point of each build of the core.
 *
 * The package links two builds of the core into one binary: NP2Core, the
 * PC-9821 core (upstream's np21kai configuration, IA-32 CPU), and NP2Core98,
 * the PC-9801 core (np2kai, i286 CPU). NP2Core98 is compiled with hidden
 * visibility, so np2a_core_i286() is its only global symbol and the rest of
 * it is reached through the table that function returns. NP2Core still
 * exports the functions of NP2A.h as well.
 *
 * The table holds only the functions the tests need so far.
 *
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 */

#ifndef NP2A_CORE_ENTRY_H
#define NP2A_CORE_ENTRY_H

#include "NP2A.h"

#ifdef __cplusplus
extern "C" {
#endif

#pragma clang assume_nonnull begin

/** Functions of one build of the core; each is the NP2A.h function of the
    same name without the np2a_ prefix, and behaves as documented there. */
typedef struct np2a_core_api {
	/** NP2A_API_VERSION of the build. */
	int api_version;
	/** NP2A_CORE_VARIANT of the build: "ia32" or "i286". */
	const char *variant;
	void (*config_init)(np2a_config *config);
	np2a_result (*initialize)(const np2a_config *config);
	void (*terminate)(void);
	bool (*is_initialized)(void);
	bool (*has_feature)(np2a_feature feature);
	void (*run_frame)(void);
	uint64_t (*frame_count)(void);
	np2a_result (*fdd_insert)(int drive, const char *path, bool read_only);
	np2a_result (*hdd_set)(np2a_hdd_slot slot, const char *_Nullable path);
	int (*cd_drive)(void);
	np2a_result (*debug_read_memory)(uint32_t address, void *dst, size_t size);
} np2a_core_api;

/** The PC-9821 core (NP2Core). */
const np2a_core_api *np2a_core_ia32(void);
/** The PC-9801 core (NP2Core98). */
const np2a_core_api *np2a_core_i286(void);

#pragma clang assume_nonnull end

#ifdef __cplusplus
}
#endif

#endif /* NP2A_CORE_ENTRY_H */
