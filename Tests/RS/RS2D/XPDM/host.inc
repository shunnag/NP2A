/* Only compiled into the private host. The Windows app reports public
 * DirectX results. The driver and PCI device are independent witnesses.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <time.h>
extern void xpdm_inventory(unsigned cards);
extern unsigned xpdm_pixels(unsigned, unsigned, unsigned, unsigned, unsigned, unsigned, unsigned, unsigned,
                            unsigned, uint32_t *);
extern void xpdm_window(unsigned, const uint32_t *);
extern void xpdm_result(unsigned);
static unsigned cards, requested, observed, finished, screenshot, origin, hash, previous;
static unsigned begin_at[2], end_at[2], checked, first_sw, first_hw, dx_seen[100], dx[100];
static unsigned width, height, pitch, count, mapped, unmapped, available, transfers, submits;
static uint32_t scene[480][640], reference_scene[480][640];
static unsigned depth, zPitch, zcopies, indexed, imageAddress, uploads, presents, rectangles;
static FILE *images;
static unsigned zPhase, zCases, zStep, opens, closes, sessionFrames;
static uint64_t cpuTimes[2][240];

// Preserve the first pass privately. The second pass uses a different
// API and draw order. Check each pixel, independent of the guest hash.
static void compare_scene(void)
{
    CHECK(requested && checked < 2 * requested);
    if (!checked) {
        images = fopen("plain.rgb", "w+bx");
        CHECK(images);
    }
    if (checked < requested) {
        CHECK(!depth && !zPitch);
        CHECK(fwrite(scene, sizeof scene, 1, images) == 1);
        if (checked + 1 == requested) CHECK(fseek(images, 0, SEEK_SET) == 0);
    } else {
        CHECK(depth && zPitch && zcopies == checked + 1 - requested && indexed == zcopies);
        CHECK(fread(reference_scene, sizeof reference_scene, 1, images) == 1);
        CHECK(!memcmp(scene, reference_scene, sizeof scene));
        if (checked + 1 == 2 * requested) {
            CHECK(!fclose(images));
            images = NULL;
        }
    }
}

void xpdm_kernel(unsigned id, unsigned value)
{
    // test_machine() precedes every video miniport submission. It is
    // independent of both the application and the drawn primitive.
    if (!id) {
        CHECK(!value);
        return;
    }
    if (zPhase) {
        if (id == 5 || id == 6) return; // pitch and dimensions
        const unsigned sequence[] = {13, 7, 8, 12, 9};
        if (zStep >= 5 || id != sequence[zStep])
            fprintf(stderr, "Z case %u step %u received DDI %u=%08x\n", zCases, zStep, id, value);
        CHECK(zStep < 5 && id == sequence[zStep]);
        ++zStep;
        if (id == 13) CHECK(!value);
        if (id == 7) CHECK(value == 48);
        if (id == 8 || id == 12) CHECK(value == (getenv("XPDM_SLOW") ? 3 : 1));
        if (id == 9) CHECK(value >= 3145728);
        return;
    }
    switch (id) {
    case 17:
        CHECK(cards && value == cards && opens == closes);
        ++opens;
        sessionFrames = 0;
        break;
    case 18:
        CHECK(cards && value == cards && opens == closes + 1);
        CHECK(sessionFrames == (opens == 1 ? 1 : requested));
        ++closes;
        break;
    case 1:
        CHECK(value == cards);
        ++available;
        break;
    case 2:
        CHECK(value);
        ++mapped;
        break;
    case 3:
        CHECK(value);
        ++unmapped;
        break;
    case 4:
        CHECK(value && !depth && checked == requested);
        depth = value;
        break;
    case 11:
        CHECK(value && depth);
        zPitch = value;
        break;
    case 12:
        CHECK(value == (getenv("XPDM_SLOW") ? 3 : 1) && depth);
        ++zcopies;
        break;
    case 13:
        CHECK(depth && value == 486);
        ++indexed;
        break;
    case 16:
        CHECK(getenv("XPDM_TEXTURE") && value == (getenv("XPDM_GDI") ? 0u : 1u));
        CHECK(rectangles == presents);
        ++rectangles;
        break;
    case 15:
        CHECK(getenv("XPDM_TEXTURE") && value == (480u << 16 | 640u) && presents == checked);
        ++presents;
        break;
    case 14:
        CHECK(getenv("XPDM_TEXTURE") && value >= 3145728 && !imageAddress && observed);
        imageAddress = value;
        ++uploads;
        break;
    case 5:
        pitch = value;
        break;
    case 6:
        width = value & 65535;
        height = value >> 16;
        break;
    case 7:
        count = value;
        ++submits;
        break;
    case 8:
        CHECK(value == (getenv("XPDM_SLOW") ? 3 : 1));
        ++transfers;
        break;
    case 9:
        CHECK(count == (observed ? 486u : 1u));
        CHECK(opens == closes + 1);
        ++sessionFrames;
        hash = xpdm_pixels(value, width, height, pitch, count, depth, zPitch, imageAddress, sessionFrames,
                           scene[0]);
        imageAddress = 0;
        if (observed) compare_scene();
        ++observed;
        CHECK(observed == transfers && submits == transfers);
        break;
    default:
        fprintf(stderr, "Unexpected display DDI event %u=%x\n", id, value);
        CHECK(0);
    }
}

static void xpdm_user(unsigned id, unsigned value)
{
    CHECK(id < sizeof(dx) / sizeof(*dx));
    dx_seen[id]++;
    dx[id] = value;
    switch (id) {
    case 50:
    case 57:
    case 84:
        CHECK(!value);
        break;
    case 56:
        CHECK(!value && dx[60] == 1 && dx[61] == 0xff0000 && dx[62] == 0xff && dx[63] == 1);
        CHECK(dx_seen[60] == dx_seen[56] && dx_seen[63] == dx_seen[56]);
        if (dx[54] == 0x84e63de0u) {
            CHECK(cards && (dx[55] & 0x80000) && observed == 1);
            ++first_hw;
        } else {
            CHECK(dx[54] == 0xa4665c60u && !(dx[55] & 0x80000));
            ++first_sw;
        }
        printf("D3D7 %08x caps=%08x, fill + triangle OK\n", dx[54], dx[55]);
        break;
    case 72:
        CHECK(value <= 1);
        puts(value ? "Removed failed Xe10 display on the NPDISP copy" :
                     "Xe10 registration left intact (no confirmed match or removal declined)");
        break;
    case 97:
        CHECK(!zPhase && value == zCases && zCases < 10 && depth && checked == 2 * requested);
        zStep = 0;
        zPhase = 1;
        break;
    case 98:
        CHECK(zPhase && zStep == 5 && zCases == value);
        ++zCases;
        zPhase = 0;
        break;
    case 96:
        CHECK(!value && presents == checked + 1);
        xpdm_window(origin, scene[0]);
        break;
    case 94:
        CHECK(getenv("XPDM_TEXTURE") && value == 1);
        break;
    case 95:
        fprintf(stderr, "Direct3D HRESULT %08x\n", value);
        break;
    case 64:
    case 83:
        fprintf(stderr, "DirectX failed at %u\n", value);
        CHECK(0);
        break;
    case 65:
        printf("DirectDrawCreateEx(HARDWAREONLY) = %08x\n", value);
        break;
    case 85:
        CHECK(value == hash && (!checked || value != previous));
        previous = value;
        break;
    case 86:
        CHECK(value == 0x080c21);
        break;
    case 87:
        CHECK(value == 480);
        break;
    case 88: {
        unsigned pass = !!depth;
        CHECK(checked == pass * requested + value && observed == checked + 2 && value < requested);
        if (!value) begin_at[pass] = frames;
        end_at[pass] = frames;
        if (getenv("XPDM_UPLOAD")) {
            CHECK(value < 240);
            cpuTimes[pass][value] = clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID);
        }
        if (++checked == 2 * requested) screenshot = frames + 3;
        break;
    }
    case 93:
        CHECK(depth && value > 500 && value <= 1900);
        break;
    case 89:
        CHECK(value == 1);
        finished = 1;
        break;
    case 90:
        CHECK(value == 0x84e63de0u);
        break;
    case 91:
        CHECK(value & 0x80000);
        break;
    case 92:
        origin = value;
        break;
    }
}

static void scene_capture(void)
{
    np2a_framebuffer f;
    CHECK(api->get_framebuffer(&f) == NP2A_OK && f.format == NP2A_PIXEL_FORMAT_BGRX8888);
    CHECK(f.width == 1024 && f.height == 768 && f.bytes_per_row >= 4096);
    unsigned sx = origin & 65535, sy = origin >> 16;
    CHECK(sx && sx <= 1024 - 640 && sy && sy <= 768 - 480);
    FILE *out = fopen("scene.ppm", "wbx");
    CHECK(out);
    fprintf(out, "P6\n1024 768\n255\n");
    unsigned result = 2166136261u;
    for (unsigned y = 0; y < 768; y++) {
        const uint8_t *src = f.pixels + y * f.bytes_per_row;
        uint8_t row[3072];
        for (unsigned x = 0; x < 1024; x++, src += 4) {
            row[3 * x] = src[2];
            row[3 * x + 1] = src[1];
            row[3 * x + 2] = src[0];
            if (x >= sx && x < sx + 640 && y >= sy && y < sy + 480) {
                uint32_t v = ((unsigned)src[2] << 16) | ((unsigned)src[1] << 8) | src[0];
                CHECK(scene[y - sy][x - sx] == v);
                if (!((x - sx) % 13) && !((y - sy) % 13)) result = (result ^ v) * 16777619u;
            }
        }
        CHECK(fwrite(row, 1, sizeof row, out) == sizeof row);
    }
    CHECK(fclose(out) == 0);
    CHECK(result == hash);
    out = fopen("window.rgb", "wbx");
    CHECK(out);
    CHECK(fwrite(scene, 1, sizeof scene, out) == sizeof scene && fclose(out) == 0);
    screenshot = 0;
}

static void xpdm_summary(void)
{
    CHECK(finished && dx_seen[89] == 1 && available && dx_seen[65] == 1);
    CHECK(dx[58] == 1 && dx_seen[57] == 1 && first_sw == 1 && first_hw == !!cards);
    CHECK(!cards ? (dx[53] & 0x02000000) : ((dx[53] & 1) && !dx[65]));
    CHECK(checked == (cards ? 2 * requested : 0) && observed == checked + !!cards && !screenshot);
    CHECK(dx_seen[84] == 2 * !!cards && dx_seen[85] == checked && dx_seen[86] == checked &&
          dx_seen[87] + dx_seen[96] == checked);
    CHECK(dx_seen[90] == 2 * !!cards && dx_seen[91] == 2 * !!cards && dx_seen[92] == 2 * !!cards &&
          dx_seen[93] == checked / 2);
    CHECK(mapped == unmapped && (cards ? mapped >= 3 : !mapped));
    CHECK(!zPhase && zCases == (cards ? 10u : 0u));
    if (zCases) puts("D3D7: all 8 Z comparisons, 3 clear depths and equal-depth draw order OK");
    CHECK(opens == closes && opens == (cards ? 3u : 0u));
    if (opens)
        printf("D3D7: %u draws across %u WDM sessions, all handles released\n", observed + zCases, opens);
    xpdm_result(checked + zCases);
    unsigned plain = end_at[0] - begin_at[0], reverse = end_at[1] - begin_at[1];
    CHECK(!images && indexed == checked / 2 && zcopies == indexed);
    CHECK(!imageAddress && uploads == (getenv("XPDM_TEXTURE") ? checked : 0));
    CHECK(dx_seen[94] == (getenv("XPDM_TEXTURE") ? 2 : 0));
    CHECK(rectangles == presents && presents == uploads && dx_seen[96] == presents);
    if (uploads)
        printf("D3D7: %u RGB565 texture transfers per board and %u DirectDraw primary blits verified pixel "
               "by pixel\n",
               uploads, presents);
    printf("D3D7: %u RGB, %u HAL, %u maps released, %u pairs of identical frames (%u plain, %u indexed Z16 "
           "retraces)\n",
           first_sw, first_hw, unmapped, indexed, plain, reverse);
    if (getenv("XPDM_UPLOAD")) {
        FILE *timings = fopen("thread-ns.txt", "wx");
        CHECK(timings && cards && requested <= 240);
        for (unsigned j = 1; j < requested; ++j)
            CHECK(fprintf(timings, "%llu %llu\n", cpuTimes[0][j] - cpuTimes[0][j - 1],
                          cpuTimes[1][j] - cpuTimes[1][j - 1]) > 0);
        CHECK(fclose(timings) == 0);
    }
    FILE *s = fopen("result.txt", "wx");
    CHECK(s);
    fprintf(s, "%u %u %u %u\n", cards, checked, plain, reverse);
    CHECK(fclose(s) == 0);
}
