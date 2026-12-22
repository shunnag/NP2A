/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <NP2ACoreAPI.h>
#include <stdio.h>
#include <string.h>

int post_run(void);

int main(int argc, char **argv)
{
    if (argc != 3) return 2;
    const np2a_core_api *api = np2a_core_ia32();
    np2a_config config;
    api->config_init(&config);
    config.base_dir = argv[2];
    config.deterministic = true;
    if (api->initialize(&config) != NP2A_OK) return 1;
    api->set_save_on_terminate(false);
    const char *cpu = argv[1];
    size_t i = 0;
    while (i < api->cpu_preset_count() && strcmp(cpu, api->cpu_preset_name(i))) i++;
    if (i == api->cpu_preset_count() || api->cpu_preset_apply(i) != NP2A_OK) return 1;
    api->reset();
    if (api->cpu_preset_current() != (int)i) return 1;
    int error = post_run();
    api->terminate();
    return error || fflush(stdout) || ferror(stdout);
}
