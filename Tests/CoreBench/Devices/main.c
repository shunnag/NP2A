/* Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <NP2ACoreAPI.h>
#include <stdio.h>
#include <string.h>

#define REQUIRE(expr) do { if (!(expr)) { fprintf(stderr, "%s failed\n", #expr); return 1; } } while (0)
extern int check_cirrus(void);
extern int check_floppy_ia32(const char *root);
extern int check_floppy_i286(const char *root);
extern int check_artic_ia32(void);
extern int check_tms_ia32(void);
extern int check_beep_ia32(void);
extern int check_beep_i286(void);
extern int check_tms_i286(void);
extern int check_artic_i286(void);
extern int check_gdc_ia32(const char *state);
extern int check_gdc_i286(const char *state);
extern int check_hma(void);
extern int check_bus_ia32(void);
extern int check_bus_i286(void);
extern int check_i286_steps(void);
extern int check_i286_flags(void);
extern int check_i286_pairs(void);
extern int check_i286_words(void);
extern int check_i286_arithmetic(void);
extern int check_i286_shifts(void);
extern int check_i286_lock(void);
extern int check_roms_ia32(const char *dir, const char *scsi);
extern int check_roms_i286(const char *dir, const char *scsi);
extern int check_ide(void);
extern int check_scsi_boot_ia32(void);
extern int check_scsi_boot_i286(void);
extern int check_atapi(const char *dir);
extern int check_pci(const char *path, int enabled);
extern int check_mouse_ia32(void);
extern int check_mouse_i286(void);
extern int check_display_ia32(void);
extern int check_display_i286(void);
extern int check_wss_ia32(void);
extern int check_wss_i286(void);
extern int check_biosdisk_ia32(const char *directory);
extern int check_biosdisk_i286(const char *directory);
extern int check_hostdrv_ia32(const char *temporary);
extern int check_hostdrv_i286(const char *temporary);

/* Boot a SCSI disk alone. At 32x, the first disk call can return
 * before the keyboard interrupt makes a held Tab visible in the BIOS. */
static int scsi_ipl(const np2a_core_api *api, const char *dir, const char *disk, int tab, int multiplier)
{
    np2a_config config;
    api->config_init(&config);
    config.base_dir = dir;
    config.deterministic = true;
    config.cpu_multiplier = multiplier;
    REQUIRE(api->initialize(&config) == NP2A_OK);
    api->set_save_on_terminate(false);
    REQUIRE(api->hdd_set(NP2A_HDD_SCSI0, disk) == NP2A_OK);
    api->reset();
    uint8_t result[2] = {0};
    for (int i = 0; i < 600; ++i) {
        if (tab && i == 56) api->key_down(0x0f);
        api->run_frame();
        REQUIRE(api->debug_read_memory(0x26000, result, sizeof result) == NP2A_OK);
        if (result[1] == 0x5a) break;
    }
    if (tab) api->key_up(0x0f);
    api->terminate();
    REQUIRE(result[1] == 0x5a);
    REQUIRE(result[0] == (tab ? 0x80 : 0));
    return 0;
}

int main(int argc, char **argv)
{
    REQUIRE(argc == 7);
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
    REQUIRE(check_scsi_boot_ia32());
    REQUIRE(check_biosdisk_ia32(argv[1]));
    REQUIRE(check_atapi(argv[1]));
    int pci = !strcmp(argv[3], "true");
    int cirrus = !strcmp(argv[4], "true");
    REQUIRE(api->state_save(argv[2]) == NP2A_OK);
    REQUIRE(check_pci(argv[2], pci));
    REQUIRE(api->state_load(argv[2]) == NP2A_OK);
    REQUIRE(check_pci(argv[2], pci));
    REQUIRE(check_mouse_ia32());
    REQUIRE(check_hma());
    REQUIRE(check_bus_ia32());
    REQUIRE(check_cirrus());
    if (cirrus) REQUIRE(check_display_ia32());
    REQUIRE(check_wss_ia32());
    REQUIRE(check_hostdrv_ia32(argv[1]));
    api->reset();
    api->run_frame();
    REQUIRE(check_artic_ia32());
    REQUIRE(check_tms_ia32());
    REQUIRE(check_beep_ia32());
    REQUIRE(check_gdc_ia32(argv[2]));
    REQUIRE(check_floppy_ia32(argv[1]));
    api->terminate();
    api = np2a_core_i286();
    api->config_init(&config);
    config.base_dir = argv[1];
    config.deterministic = true;
    REQUIRE(api->initialize(&config) == NP2A_OK);
    api->set_save_on_terminate(false);
    api->run_frame();
    REQUIRE(check_scsi_boot_i286());
    REQUIRE(check_biosdisk_i286(argv[1]));
    REQUIRE(check_mouse_i286());
    REQUIRE(check_bus_i286());
    if (cirrus) REQUIRE(check_display_i286());
    REQUIRE(check_wss_i286());
    REQUIRE(check_hostdrv_i286(argv[1]));
    REQUIRE(check_i286_steps());
    REQUIRE(check_i286_flags());
    REQUIRE(check_i286_pairs());
    REQUIRE(check_i286_words());
    REQUIRE(check_i286_arithmetic());
    REQUIRE(check_i286_shifts());
    REQUIRE(check_i286_lock());
    api->reset();
    api->run_frame();
    REQUIRE(check_artic_i286());
    REQUIRE(check_tms_i286());
    REQUIRE(check_beep_i286());
    REQUIRE(check_gdc_i286(argv[2]));
    REQUIRE(check_floppy_i286(argv[1]));
    api->terminate();
    if (!pci && !cirrus) {
        REQUIRE(check_roms_ia32(argv[6], argv[5]));
        REQUIRE(check_roms_i286(argv[6], argv[5]));
        puts("PC-9821 and PC-9801 ROM switches, legacy font cache, ANK and gaiji OK");
        const int speeds[] = {8, 32, 96};
        for (unsigned i = 0; i < sizeof speeds / sizeof speeds[0]; i++)
        for (int tab = 0; tab <= 1; ++tab) {
            REQUIRE(!scsi_ipl(np2a_core_ia32(), argv[1], argv[5], tab, speeds[i]));
            REQUIRE(!scsi_ipl(np2a_core_i286(), argv[1], argv[5], tab, speeds[i]));
        }
    }
    printf("PCI=%s Cirrus=%s: ARTIC, GDC, IDE, INT 1Bh, floppy transfers, disk images, SCSI boot keys, READ CD, HMA, EMS, paged BIOS transfers, text updates, callbacks, transfer state, HOSTDRV, WSS, beeper, i286 steps, FLAGS, i286 LOCK, mouse%s OK\n",
           argv[3], argv[4], cirrus ? ", scanout and cursors" : "");
    return 0;
}
