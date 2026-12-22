/* Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Same decoder is used in the WDM filter and the host unit tests.
 * The sysport returns NUL-terminated ASCII. No unaligned guest accesses. */
#ifndef RS_MOUSE_PACKET_H
#define RS_MOUSE_PACKET_H

typedef struct {
    unsigned x, y;
    int steps;
} RS_POINTER;

static int rs_axis(const unsigned char *p)
{
    return (p[0] - 32) + 64 * (p[1] - 32) + 4096 * (p[2] - 32);
}

static int rs_pointer_v1(const unsigned char *s, unsigned len, RS_POINTER *out)
{
    unsigned i, sum = 0;
    if (len != 9 || s[0] != 'W') return 0;
    for (i = 1; i <= 7; ++i) {
        if (s[i] < 32 || s[i] > 95) return 0;
        sum = sum * 3 + s[i];
    }
    if (s[8] != 32 + (sum & 63) || s[3] > 47 || s[6] > 47 || s[7] == 32)
        return 0;
    out->x = rs_axis(s + 1);
    out->y = rs_axis(s + 4);
    out->steps = (int)s[7] - 64;
    return 1;
}

/* NP21/W getmpos mode 0. Both components are mandatory. */
static int rs_pointer_v0(const unsigned char *s, unsigned len, RS_POINTER *out)
{
    unsigned i, value = 0, x = 0, digits = 0, comma = 0;
    for (i = 0; i < len; ++i) {
        if (s[i] == ',' && digits && !comma) {
            comma = 1;
            x = value;
            value = digits = 0;
        } else {
            if (s[i] < '0' || s[i] > '9' || ++digits > 5) return 0;
            value = value * 10 + s[i] - '0';
            if (value > 65535) return 0;
        }
    }
    if (!comma || !digits) return 0;
    out->x = x;
    out->y = value;
    out->steps = 0;
    return 1;
}

/* A class read may contain several packets for just one sampled position.
 * Never multiply the wheel delta by the number of queued movements. */
static void rs_apply_pointer(PMOUSE_INPUT_DATA p, unsigned count, const RS_POINTER *sample)
{
    unsigned i;
    for (i = 0; i < count; i++) {
        p[i].Flags |= MOUSE_MOVE_ABSOLUTE;
        /* Win2000 can ignore an exact zero at the top or left edge. */
        p[i].LastX = sample->x ? sample->x : 1;
        p[i].LastY = sample->y ? sample->y : 1;
    }
    if (sample->steps) {
        while (count) {
            PMOUSE_INPUT_DATA last = &p[--count];
            if (!(last->ButtonFlags & (MOUSE_WHEEL | MOUSE_HWHEEL))) {
                last->ButtonFlags |= MOUSE_WHEEL;
                last->ButtonData = (unsigned short)(120 * sample->steps);
                break;
            }
        }
    }
}
#endif
