// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#ifndef NP2A_RS_MODEL_H
#define NP2A_RS_MODEL_H

// A virtual Family 6 profile. These values identify a generation, not an
// Intel SKU. Legacy presets have different signatures and do not opt in.
enum {
    RS_FAMILY = 6, RS_MODEL = 0x3d, RS_STEPPING = 4,
    RS_MODEL_SIGNATURE = (RS_FAMILY << 8) | ((RS_MODEL & 15) << 4) |
                         ((RS_MODEL & 0xf0) << 12) | RS_STEPPING,
    RS_BMI1 = 1 << 3, RS_BMI2 = 1 << 8, RS_ADX = 1 << 19,
    RS_MOVBE = 1 << 22, RS_LZCNT = 1 << 5, RS_RDTSCP = 1 << 27
};
#define RS_PRESET_NAME "RS-CPU (IA-32)"
#define RS_BRAND "NP2A-RS PC-9821 RS-CPU (IA-32)"

#endif
