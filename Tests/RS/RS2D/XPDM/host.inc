/* Only compiled into the private host. The Windows app reports public
 * DirectX results. The driver and PCI device are independent witnesses.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
extern void xpdm_inventory(unsigned cards);
extern unsigned xpdm_pixels(unsigned, unsigned, unsigned, unsigned, unsigned, uint32_t *);
extern void xpdm_result(unsigned);
static unsigned cards, requested, observed, finished, screenshot, origin, hash, previous;
static unsigned begin_at, end_at, checked, first_sw, first_hw, dx_seen[100], dx[100];
static unsigned width, height, pitch, count, mapped, unmapped, available, transfers, submits;
static uint32_t scene[480][640];

void xpdm_kernel(unsigned id, unsigned value)
{
    switch (id) {
    case 0:
        break; // test-only CPUID handshake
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
        hash = xpdm_pixels(value, width, height, pitch, count, scene[0]);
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
    case 88:
        CHECK(checked == value && observed == checked + 2 && checked < requested);
        if (!checked) begin_at = frames;
        end_at = frames;
        if (++checked == requested) screenshot = frames + 3;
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
    CHECK(checked == (cards ? requested : 0) && observed == checked + !!cards && !screenshot);
    CHECK(dx_seen[84] == !!cards && dx_seen[85] == checked && dx_seen[86] == checked &&
          dx_seen[87] == checked);
    CHECK(dx_seen[90] == !!cards && dx_seen[91] == !!cards && dx_seen[92] == !!cards);
    CHECK(mapped == unmapped && (cards ? mapped >= 2 : !mapped));
    xpdm_result(checked);
    printf("D3D7: %u RGB, %u HAL, %u mapped views released, %u animated frames in %u retraces\n", first_sw,
           first_hw, unmapped, checked, end_at - begin_at);
    FILE *s = fopen("result.txt", "wx");
    CHECK(s);
    fprintf(s, "%u %u %u\n", cards, checked, end_at - begin_at);
    CHECK(fclose(s) == 0);
}
