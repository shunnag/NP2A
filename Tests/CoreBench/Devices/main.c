/* Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <NP2ACoreAPI.h>
#include <stdio.h>
#include <string.h>

#define REQUIRE(expr) do { if (!(expr)) { fprintf(stderr, "%s failed\n", #expr); return 1; } } while (0)
extern int check_cirrus(void);
extern int check_pci(const char *path, int enabled);

int main(int argc, char **argv)
{
    REQUIRE(argc == 4);
    const np2a_core_api *api = np2a_core_ia32();
    np2a_config config;
    api->config_init(&config);
    config.base_dir = argv[1];
    config.deterministic = true;
    REQUIRE(api->initialize(&config) == NP2A_OK);
    api->set_save_on_terminate(false);
    api->run_frame();
    int pci = !strcmp(argv[3], "true");
    REQUIRE(api->state_save(argv[2]) == NP2A_OK);
    REQUIRE(check_pci(argv[2], pci));
    REQUIRE(api->state_load(argv[2]) == NP2A_OK);
    REQUIRE(check_pci(argv[2], pci));
    REQUIRE(check_cirrus());
    api->terminate();
    printf("PCI=%s: callbacks, idle and active Cirrus transfers OK\n", argv[3]);
    return 0;
}
