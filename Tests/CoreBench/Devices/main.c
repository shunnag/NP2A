/* Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <NP2ACoreAPI.h>
#include <stdio.h>
#include <string.h>

#define REQUIRE(expr) do { if (!(expr)) { fprintf(stderr, "%s failed\n", #expr); return 1; } } while (0)
extern int check_cirrus(void);
extern int check_hma(void);
extern int check_ide(void);
extern int check_atapi(const char *dir);
extern int check_pci(const char *path, int enabled);
extern int check_mouse_ia32(void);
extern int check_mouse_i286(void);
extern int check_display_ia32(void);
extern int check_display_i286(void);
extern int check_wss_ia32(void);
extern int check_wss_i286(void);

int main(int argc, char **argv)
{
    REQUIRE(argc == 5);
    const np2a_core_api *api = np2a_core_ia32();
    np2a_config config;
    api->config_init(&config);
    config.base_dir = argv[1];
    config.deterministic = true;
    REQUIRE(api->initialize(&config) == NP2A_OK);
    api->set_save_on_terminate(false);
    api->run_frame();
    /* The built-in BIOS advertises the IDE controller even with no
       hard disk attached. Check before the second BIOS initialization. */
    uint8_t system_type;
    REQUIRE(api->debug_read_memory(0x480, &system_type, 1) == NP2A_OK);
    REQUIRE((system_type & 0x80) != 0);
    REQUIRE(check_ide());
    REQUIRE(check_atapi(argv[1]));
    int pci = !strcmp(argv[3], "true");
    int cirrus = !strcmp(argv[4], "true");
    REQUIRE(api->state_save(argv[2]) == NP2A_OK);
    REQUIRE(check_pci(argv[2], pci));
    REQUIRE(api->state_load(argv[2]) == NP2A_OK);
    REQUIRE(check_pci(argv[2], pci));
    REQUIRE(check_mouse_ia32());
    REQUIRE(check_hma());
    REQUIRE(check_cirrus());
    if (cirrus) REQUIRE(check_display_ia32());
    REQUIRE(check_wss_ia32());
    api->terminate();
    api = np2a_core_i286();
    api->config_init(&config);
    config.base_dir = argv[1];
    config.deterministic = true;
    REQUIRE(api->initialize(&config) == NP2A_OK);
    api->set_save_on_terminate(false);
    api->run_frame();
    REQUIRE(check_mouse_i286());
    if (cirrus) REQUIRE(check_display_i286());
    REQUIRE(check_wss_i286());
    api->terminate();
    printf("PCI=%s Cirrus=%s: IDE, READ CD, HMA, callbacks, transfer state, WSS, mouse%s OK\n",
           argv[3], argv[4], cirrus ? ", scanout and cursors" : "");
    return 0;
}
