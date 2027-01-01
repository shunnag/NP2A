/*
 * Hardware vector runner for Scripts/test-core-vectors.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 */
#include <NP2ACoreAPI.h>
#include <stdio.h>
#include <string.h>

int vectors_ia32(int extended);
int vectors_i286(int v30, int full_flags);

int main(int argc, char **argv)
{
	if (argc != 3) return 2;
	const char *preset = !strcmp(argv[1], "rs-faults") ? "RS-CPU (IA-32)" :
	                     !strcmp(argv[1], "rs386-faults") ? "Intel 80386" : NULL;
	int faults = preset || !strcmp(argv[1], "80386-faults");
	int extended = faults ? 2 : !strcmp(argv[1], "80386-full");
	int ia32 = extended || !strcmp(argv[1], "80386");
	int v30_flags = !strcmp(argv[1], "v30-flags");
	int v30 = v30_flags || !strcmp(argv[1], "v20") || !strcmp(argv[1], "v30");
	int full_flags = v30_flags || !strcmp(argv[1], "80286-flags");
	if (!ia32 && !v30 && !full_flags && strcmp(argv[1], "80286")) return 2;
	const np2a_core_api *api = ia32 ? np2a_core_ia32() : np2a_core_i286();
	np2a_config config;
	api->config_init(&config);
	config.base_dir = argv[2];
	config.deterministic = true;
	if (api->initialize(&config) != NP2A_OK) return 1;
	api->set_save_on_terminate(false);
	if (preset) {
		size_t i = 0;
		while (i < api->cpu_preset_count() && strcmp(preset, api->cpu_preset_name(i))) i++;
		if (i == api->cpu_preset_count() || api->cpu_preset_apply(i) != NP2A_OK) return 1;
		api->reset();
		if (api->cpu_preset_current() != (int)i) return 1;
	}
	int error = ia32 ? vectors_ia32(extended) : vectors_i286(v30, full_flags);
	api->terminate();
	return error || fflush(stdout) || ferror(stdout);
}
