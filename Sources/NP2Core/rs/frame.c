// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Multi-operand stack transactions. Complete every permission and mapping
// check before touching memory. A cold or split page, a wrapping frame or
// any device falls back as one restartable instruction, never a partial one.
#include "machine.h"
#include "runtime.h"

static uint8_t *ram(unsigned seg, uint32_t index, unsigned size, bool store)
{
    if (!CPU_STAT_PM) {
        if (!rs_real_span(seg, index, size)) return NULL;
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

static bool registers(unsigned w, unsigned sw, bool pop, RSFrameStore *store)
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
        if (w > sw && rs_386()) CPU_ESP = rs_read(p + 3 * w, w);
        sp += bytes;
    } else {
        *store = (RSFrameStore){p, bytes};
        // The saved value is the original SP/ESP, before the first push.
        for (unsigned i = 0; i < 8; ++i) rs_write(p + (7 - i) * w, w, rs_get(i, w));
    }
    rs_put(RS_SP, sw, sp);
    return true;
}

static bool enter(const RSOp *o, unsigned w, unsigned sw, RSFrameStore *store)
{
    unsigned level = o->extra, count = level + 1;
    uint32_t sp = (rs_get(RS_SP, sw) - count * w) & rs_mask(sw);
    // ENTER checks the last address for write permission even when
    // the local area stays untouched. A cold or split translation
    // must perform the ordered pushes and fault on the slow path.
    if (CPU_STAT_PAGING && !stack_span((sp - o->imm) & rs_mask(sw), sw, w, true))
        return false;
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
    *store = (RSFrameStore){p, count * w};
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

static bool pop_rm(const RSOp *o, unsigned w, unsigned sw, RSFrameStore *store)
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
        uint32_t delta = ((sp + w) & rs_mask(sw)) - sp;
        if (o->base == RS_SP) offset += delta;
        if (o->index == RS_SP) offset += delta << o->scale; // scaled 386 base
        dst = ram(o->seg, offset, w, true);
        if (!dst) return false;
    }
    save_sp(CPU_ESP);
    rs_put(RS_SP, sw, sp + w);
    if (dst) {
        *store = (RSFrameStore){dst, w};
        rs_write(dst, w, value);
    } else rs_put(o->dst, w, value);
    return true;
}

static bool push_rm(const RSOp *o, unsigned w, unsigned sw, uint32_t *next, RSFrameStore *store)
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
    } else {
        *store = (RSFrameStore){p, w};
        rs_write(p, w, value);
    }
    rs_put(RS_SP, sw, sp);
    return true;
}

// A same-ring 32-bit return can share the ordinary far-call path.
// Always sample the actual GDT, including present, D, type and DPL.
// Only accept an already accessed, readable, nonconforming code
// descriptor. Cold translations, missing access bits, gates and any
// privilege changes require the ordered descriptor and exception path.
bool rs_kernel_transfer(const RSOp *o, uint32_t *next, uint32_t *flags)
{
    if (!rs_runtime.jit || CPU_STAT_CPL || CPU_STAT_USER_MODE || !CPU_STAT_SS32 ||
        !CPU_STATSAVE.cpu_inst_default.op_32 || o->width != 4 ||
        !(o->mode & RS_AS32) || (o->mode & RS_OVERRIDE) || o->opcode == 0xff) return false;
    bool irq = flags != NULL, call = o->opcode == 0x9a;
    bool pop = irq || o->opcode == 0xca || o->opcode == 0xcb;
    if (irq && (CPU_EFLAG & NT_FLAG)) return false;

    uint32_t sp = CPU_ESP, ip = o->imm;
    uint16_t cs = (uint16_t)o->disp;
    if (pop) {
        unsigned n = irq ? 12 : 8;
        if (sp > UINT32_MAX - (n - 1) || !rs_call_stack(4, sp + n - 1)) return false;
        const uint8_t *src = stack_span(sp, 4, n, false);
        if (!src) return false;
        ip = rs_read(src, 4);
        cs = rs_read(src + 4, 2);
        if (irq) {
            *flags = rs_read(src + 8, 4);
            if (*flags & VM_FLAG) return false;
        }
        sp += n + (irq ? 0 : o->imm);
    }
    if (!cs || (cs & 7) || (unsigned)cs + 7 > CPU_GDTR_LIMIT) return false;
    uint32_t addr = CPU_GDTR_BASE + cs;
    if ((addr & CPU_PAGE_MASK) > CPU_PAGE_SIZE - 8) return false;
    const uint8_t *p = rs_page(addr, false);
    if (!p || p[5] != 0x9b || (p[6] & 0x60) != 0x40) return false;
    uint32_t high = rs_read(p + 4, 4);
    uint32_t limit = rs_read(p, 2) | (high & 0xf0000);
    bool pages = (p[6] & 0x80) != 0;
    if (pages) limit = (limit << 12) | 4095;
    if (ip > limit) return false;
    descriptor_t code = {
        .valid = 1, .p = 1, .type = 11, .s = 1, .d = 1,
        .u.seg = {.limit = limit, .c = 1, .g = pages, .wr = 1,
                  .segbase = rs_read(p + 2, 2) | ((high & 255) << 16) | (high & 0xff000000)}
    };
    // A stack write may overwrite the descriptor itself. Latch the
    // whole target first. A faultable push must go through the machine.
    if (call) {
        if (sp < 8 || !rs_call_stack(4, sp - 1)) return false;
        sp -= 8;
        uint8_t *dst = stack_span(sp, 4, 8, true);
        if (!dst) return false;
        rs_write(dst + 4, 4, CPU_CS);
        rs_write(dst, 4, *next);
    }
    if (irq) rs_runtime.kernel_iret++;
    else rs_runtime.kernel_far++;
    CPU_ESP = sp;
    load_cs(cs, &code, 0);
    *next = ip;
    return true;
}

// Real-mode and V86 far transfers use a fresh CS with a 64 KiB limit.
// Finish all probes first. CALL may overwrite the pointer it just read,
// while RETF n must pop both fields before discarding the parameters.
static bool far_transfer(const RSOp *o, unsigned w, unsigned sw, uint32_t *next)
{
    if (CPU_STAT_PM && !CPU_STAT_VM86) return rs_kernel_transfer(o, next, NULL);
    uint32_t ip = o->imm, cs = o->disp;
    uint32_t sp = rs_get(RS_SP, sw);
    if (o->opcode == 0xca || o->opcode == 0xcb) {
        const uint8_t *p = stack_span(sp, sw, 2 * w, false);
        if (!p) return false;
        ip = rs_read(p, w);
        if (ip > UINT16_MAX) return false;
        cs = rs_read(p + w, w);
        save_sp(CPU_ESP);
        rs_put(RS_SP, sw, sp + 2 * w + o->imm);
    } else {
        if (o->opcode == 0xff) {
            uint32_t offset = rs_offset(o);
            if ((o->mode & (RS_386 | RS_AS32)) == RS_386 && offset + w > UINT16_MAX)
                return false;
            const uint8_t *p = ram(o->seg, offset, w + 2, false);
            if (!p) return false;
            ip = rs_read(p, w);
            cs = rs_read(p + w, 2);
        }
        if (ip > UINT16_MAX) return false;
        if (o->opcode == 0x9a || o->extra == 3) {
            if (sp < 2 * w || !rs_call_stack(sw, sp - 1)) return false;
            sp -= 2 * w;
            uint8_t *p = stack_span(sp, sw, 2 * w, true);
            if (!p) return false;
            rs_write(p + w, w, CPU_CS);
            rs_write(p, w, *next);
            rs_put(RS_SP, sw, sp);
        }
    }
    LOAD_SEGREG(RS_CS, (uint16_t)cs);
    *next = ip;
    return true;
}

bool rs_frame(const RSOp *o, uint32_t *next, RSFrameStore *store)
{
    unsigned w = o->width, sw = CPU_STAT_SS32 ? 4 : 2;
    switch (o->opcode) {
    case 0x60: case 0x61: return registers(w, sw, o->opcode & 1, store);
    case 0x8f: return pop_rm(o, w, sw, store);
    case 0x9a: case 0xea: case 0xca: case 0xcb:
        return far_transfer(o, w, sw, next);
    case 0xff:
        if (o->extra == 3 || o->extra == 5) return far_transfer(o, w, sw, next);
        return push_rm(o, w, sw, next, store);
    case 0xc8: return enter(o, w, sw, store);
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
