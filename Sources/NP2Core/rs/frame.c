// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Multi-operand stack transactions. Complete every permission and mapping
// check before touching memory. A cold or split page, a wrapping frame or
// any device falls back as one restartable instruction, never a partial one.
#include "machine.h"

static uint8_t *ram(unsigned seg, uint32_t index, unsigned size, bool store)
{
    if (!CPU_STAT_PM) {
        uint32_t linear = CPU_STAT_SREGBASE(seg) + index;
        return linear <= CPU_MEMWRITEMAX - size ? mem + linear : NULL;
    }
    return rs_operand(seg, index, size, store, false);
}

static inline uint8_t *stack_span(uint32_t index, unsigned sw, unsigned size, bool store)
{
    if (index > rs_mask(sw) - (size - 1)) return NULL;
    return ram(RS_SS, index, size, store);
}

static inline void save_sp(uint32_t value)
{
    CPU_PREV_ESP = value;
    CPU_CLEAR_PREV_ESP();
}

static bool registers(unsigned w, unsigned sw, bool pop)
{
    uint32_t sp = rs_get(RS_SP, sw);
    unsigned bytes = w * 8;
    if (!pop) sp = (sp - bytes) & rs_mask(sw);
    uint8_t *p = stack_span(sp, sw, bytes, !pop);
    if (!p) return false;
    save_sp(CPU_ESP);
    if (pop) {
        for (unsigned i = 0; i < 8; ++i) {
            if (7 - i != RS_SP) rs_put(7 - i, w, rs_read(p + i * w, w));
        }
        sp += bytes;
    } else {
        // The saved value is the original SP/ESP, before the first push.
        for (unsigned i = 0; i < 8; ++i) rs_write(p + (7 - i) * w, w, rs_get(i, w));
    }
    rs_put(RS_SP, sw, sp);
    return true;
}

static bool enter(const RSOp *o, unsigned w, unsigned sw)
{
    unsigned level = o->extra, count = level + 1;
    uint32_t sp = (rs_get(RS_SP, sw) - count * w) & rs_mask(sw);
    uint8_t *p = stack_span(sp, sw, count * w, true);
    if (!p) return false;
    const uint8_t *chain = NULL;
    if (level > 1) {
        unsigned span = (level - 1) * w;
        uint32_t start = (rs_get(RS_BP, sw) - span) & rs_mask(sw);
        chain = stack_span(start, sw, span, false);
        if (!chain) return false;
    }
    save_sp(CPU_ESP);
    // The source chain may overlap the stack. Read each entry only after
    // the preceding push, including the first push of the old BP.
    rs_write(p + level * w, w, rs_get(RS_BP, w));
    unsigned mask = rs_mask(sw);
    uint32_t frame = (CPU_ESP & ~mask) | ((CPU_ESP - w) & mask);
    if (level) {
        for (unsigned i = level - 1; i; --i)
            rs_write(p + i * w, w, rs_read(chain + (i - 1) * w, w));
        rs_write(p, w, frame);
    }
    rs_put(RS_BP, w, frame);
    rs_put(RS_SP, sw, sp - o->imm);
    return true;
}

static bool pop_rm(const RSOp *o, unsigned w, unsigned sw)
{
    uint32_t sp = rs_get(RS_SP, sw);
    const uint8_t *p = stack_span(sp, sw, w, false);
    if (!p) return false;
    uint32_t value = rs_read(p, w);
    uint8_t *dst = NULL;
    if (o->dst == RS_MEM) {
        uint32_t offset = rs_offset(o);
        // 8F /0 computes the destination EA *after* incrementing SP.
        // A 16-bit stack may wrap even when the SIB base is ESP.
        if (o->base == RS_SP) offset += ((sp + w) & rs_mask(sw)) - sp;
        dst = ram(o->seg, offset, w, true);
        if (!dst) return false;
    }
    save_sp(CPU_ESP);
    rs_put(RS_SP, sw, sp + w);
    if (dst) rs_write(dst, w, value);
    else rs_put(o->dst, w, value);
    return true;
}

static bool push_rm(const RSOp *o, unsigned w, unsigned sw, uint32_t *next)
{
    // Both CALL r/m and PUSH r/m see the old stack pointer.
    uint32_t value;
    if (o->src == RS_MEM) {
        const uint8_t *p = ram(o->seg, rs_offset(o), w, false);
        if (!p) return false;
        value = rs_read(p, w);
    } else value = rs_get(o->src, w);
    uint32_t sp = (rs_get(RS_SP, sw) - w) & rs_mask(sw);
    uint8_t *p = stack_span(sp, sw, w, true);
    if (!p) return false;
    if (o->extra == 2) {
        if (value > CPU_STAT_CS_LIMIT) return false;
        save_sp(CPU_ESP);
        rs_write(p, w, *next);
        *next = value;
    } else rs_write(p, w, value);
    rs_put(RS_SP, sw, sp);
    return true;
}

bool rs_frame(const RSOp *o, uint32_t *next)
{
    unsigned w = o->width, sw = CPU_STAT_SS32 ? 4 : 2;
    switch (o->opcode) {
    case 0x60: case 0x61: return registers(w, sw, o->opcode & 1);
    case 0x8f: return pop_rm(o, w, sw);
    case 0xff: return push_rm(o, w, sw, next);
    case 0xc8: return enter(o, w, sw);
    case 0xc9: {
        uint32_t bp = rs_get(RS_BP, sw);
        const uint8_t *p = stack_span(bp, sw, w, false);
        if (!p) return false;
        save_sp(CPU_ESP);
        rs_put(RS_SP, sw, bp + w);
        rs_put(RS_BP, w, rs_read(p, w));
        return true;
    }
    default: return false;
    }
}
