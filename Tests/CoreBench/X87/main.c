/* Guest instruction tests for Scripts/test-core-x87-ops.
 * Copyright (c) 2027 shunnag. MIT licence (see LICENSE). */
#include <NP2ACoreAPI.h>
#include <stdio.h>

int x87_instructions(void);

int main(int argc, char **argv)
{
    if (argc != 2) return 2;
    const np2a_core_api *api = np2a_core_ia32();
    np2a_config config;
    api->config_init(&config);
    config.base_dir = argv[1];
    config.deterministic = true;
    if (api->initialize(&config) != NP2A_OK) return 1;
    api->set_save_on_terminate(false);
    int error = x87_instructions();
    api->terminate();
    return error || fflush(stdout) || ferror(stdout);
}
