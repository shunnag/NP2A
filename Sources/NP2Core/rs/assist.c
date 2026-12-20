// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Interfaces to the existing PC-98 machine. Assists operate on one
// instruction (or one interruptible REP), never on an instruction loop.
#include "machine.h"
#include <stdatomic.h>

extern uint32_t MEMCALL mem_rep_match(const uint8_t *, const uint8_t *, uint32_t,
                                      unsigned, uint8_t, BOOL);
extern uint32_t MEMCALL mem_string_loop(uint32_t, uint32_t, uint32_t, unsigned, uint32_t, BOOL);
extern unsigned gdc_vsync_cycles(unsigned, unsigned, unsigned);
extern unsigned rs_io_bus_clocks(void);

// Advance only over comparisons that cannot decide the result, hit an
// event, change page or wrap an index. Always let one real comparison
// establish the flags before there is another opportunity for a fault.
static const uint8_t *compare_data(unsigned seg, uint32_t index, unsigned w,
                                   bool reverse, unsigned *count)
{
    uint32_t linear = CPU_STAT_SREGBASE(seg) + index;
    uint32_t space = reverse ? index : (CPU_INST_AS32 ? UINT32_MAX : UINT16_MAX) - index;
    unsigned start = 0, end = CPU_MEMWRITEMAX;
    const uint8_t *p;
    if (CPU_STAT_PM) {
        if (!rs_whole_segment(seg, false)) return NULL;
        start = linear & ~CPU_PAGE_MASK;
        end = start + CPU_PAGE_SIZE;
        p = cpu_rep_page(linear, 0);
    } else {
        if (linear >= end) return NULL;
        p = mem + linear;
    }
    if (!p || end - linear < w) return NULL;
    unsigned bytes = reverse ? linear - start : end - linear - w;
    if (bytes > space) bytes = space;
    if (*count > bytes / w) *count = bytes / w;
    return *count >= 8 ? p : NULL;
}

static unsigned compare_many(unsigned opcode, unsigned count)
{
    bool scan = opcode == 0xae;
    if (CPU_REMCLOCK <= 0 || (scan ? CPU_INST_REPUSE != 0xf2 :
        (opcode & 0xfe) != 0xa6 || CPU_INST_REPUSE != 0xf3)) return 0;
    unsigned cost = scan ? 7 : 8;
    unsigned n = (CPU_REMCLOCK - 1u) / cost;
    if (n >= count) n = count - 1;
    if (n < 8) return 0;
    unsigned width = opcode == 0xa7 ? (CPU_INST_OP32 ? 4 : 2) : 1;
    unsigned aw = CPU_INST_AS32 ? 4 : 2;
    bool reverse = (CPU_FLAG & D_FLAG) != 0;
    const uint8_t *d = compare_data(RS_ES, rs_get(RS_DI, aw), width, reverse, &n);
    if (!d) return 0;
    const uint8_t *s = NULL;
    if (!scan) {
        s = compare_data(DS_FIX, rs_get(RS_SI, aw), width, reverse, &n);
        if (!s) return 0;
    }
    n = mem_rep_match(d, s, n, width, CPU_AL, reverse);
    uint32_t delta = (reverse ? 0u - n : n) * width;
    rs_put(RS_DI, aw, CPU_EDI + delta);
    if (!scan) rs_put(RS_SI, aw, CPU_ESI + delta);
    CPU_WORKCLOCK((int)(cost * n));
    return n;
}

static void repeat(unsigned opcode, bool step, void (*one)(void))
{
    CPU_WORKCLOCK(5);
    unsigned aw = CPU_INST_AS32 ? 4 : 2;
    unsigned n = rs_get(RS_CX, aw);
    if (!n) return;
    bool conditional = (insttable_info[opcode] & REP_CHECKZF) != 0;
    bool equal = CPU_INST_REPUSE == 0xf3;
    void (*bulk)(int) = insttable_1byte_repfunc[CPU_INST_OP32][opcode];
    if (!step && bulk && !conditional && n > 1) {
        bulk(0);
        return;
    }
    for (;;) {
        if (!step && conditional && n >= 16) {
            n -= compare_many(opcode, n);
            rs_put(RS_CX, aw, n);
        }
        one();
        rs_put(RS_CX, aw, --n);
        if (!n || (conditional && !!(CPU_FLAGL & RS_ZF) != equal)) break;
        if (CPU_REMCLOCK <= 0) {
            CPU_EIP = CPU_PREV_EIP;
            break;
        }
    }
}

static void service(const RSOp *op, bool step)
{
    unsigned b = op->opcode;
    rs_set_context(op, false);
    if (op->mode & RS_LOCK) atomic_thread_fence(memory_order_seq_cst);
    if ((b == 0x0f || b == 0xc4) && rs_modern()) {
        rs_extended(op);
        if (op->mode & RS_LOCK) atomic_thread_fence(memory_order_seq_cst);
        return;
    }
    void (*action)(void) = insttable_1byte[CPU_INST_OP32][b];
    if (op->rep && (insttable_info[b] & INST_STRING)) repeat(b, step, action);
    else action();
    if (op->mode & RS_LOCK) atomic_thread_fence(memory_order_seq_cst);
}

void rs_assist(const RSOp *op, bool step)
{
    CPU_EIP = (CPU_PREV_EIP + op->head) & rs_ip_mask(rs_defaults());
    service(op, step);
}

void rs_boundary(bool step)
{
    unsigned defaults = rs_defaults();
    RSOp op = { .mode = defaults, .seg = RS_NO_SEG };
    CPU_STATSAVE.cpu_inst = CPU_STATSAVE.cpu_inst_default;
    for (unsigned i = 0; i < 15; ++i) {
        unsigned b;
        GET_PCBYTE(b);
        if (rs_prefix(&op, b, defaults)) {
            rs_set_context(&op, false);
            continue;
        }
        op.opcode = b;
        op.head = i + 1;
        service(&op, step);
        return;
    }
    EXCEPTION(UD_EXCEPTION, 0);
}

// Reuse the PC-98 device's own bound on a vertical-retrace wait. This is
// legal only for an exact, live IN / mask / Jcc loop with no port trap.
// The final IN still observes horizontal sync and the real device binding.
void rs_poll(const uint8_t *p, unsigned available, unsigned previous)
{
    if (CPU_TRAP || CPU_REMCLOCK <= 22 || CPU_EIP > CPU_STAT_CS_LIMIT) return;
    if (*p == 0xec || *p == 0xe4) {
        unsigned n = *p == 0xec ? 1 : 2;
        if (available < n + 4 || CPU_STAT_CS_LIMIT - CPU_EIP < n + 3 ||
            (CPU_STAT_PM && (CPU_STAT_VM86 || CPU_STAT_CPL > CPU_STAT_IOPL))) return;
        unsigned port = n == 1 ? CPU_DX : p[1];
        const uint8_t *q = p + n;
        if ((port != 0x60 && port != 0xa0) || (q[0] != 0x24 && q[0] != 0xa8) ||
            q[1] != 0x20 || (q[2] & 0xfe) != 0x74) return;
        unsigned load = 0;
        if (q[3] != 252 - n) {
            // Re-establishing DX is idempotent only if this very MOV
            // was just run. A resumed IN may have a different DX.
            if (n != 1 || q[3] != 248 || previous != 3 || CPU_INST_OP32 ||
                p[-3] != 0xba || rs_read(p - 2, 2) != port) return;
            load = 2;
        }
        unsigned mask = (q[2] & 1) * 32;
        unsigned cycles = gdc_vsync_cycles(port, mask, 22 + load);
        if (!cycles && !load && available >= n + 6 &&
            CPU_STAT_CS_LIMIT - CPU_EIP >= n + 5 && q[4] == 0xe2 && q[5] == 250 - n) {
            // The opposite level can also be a loop: IN / TEST / Jcc
            // (not taken) / LOOP. Leave the terminal iteration and all
            // incomplete iterations to the ordinary interpreter.
            unsigned aw = CPU_INST_AS32 ? 4 : 2;
            unsigned count = rs_get(RS_CX, aw);
            if (count <= 1) return;
            mask ^= 32;
            cycles = gdc_vsync_cycles(port, mask, 25);
            if (!cycles) return;
            unsigned period = 25 + rs_io_bus_clocks();
            unsigned complete = cycles / period;
            if (complete >= count) complete = count - 1;
            cycles = period * complete;
            rs_put(RS_CX, aw, count - complete);
        }
        if (cycles) {
            CPU_WORKCLOCK((int)cycles);
            CPU_OV = 0;
            CPU_FLAGL = rs_szp(mask, 1);
        }
    } else if (!CPU_STAT_PM && available >= 3 && CPU_REMCLOCK > 88 &&
               ((*p & 0xfa) == 0xaa) &&
               p[1] == ((*p & 4) ? 0xe1 : 0xe2) && p[2] == 0xfd &&
               CPU_STAT_CS_LIMIT - CPU_EIP >= 2) {
        unsigned width = (*p & 1) ? (CPU_INST_OP32 ? 4 : 2) : 1;
        unsigned aw = CPU_INST_AS32 ? 4 : 2;
        unsigned count = rs_get(RS_CX, aw);
        if (count < 16) return;
        unsigned di = rs_get(RS_DI, aw);
        unsigned n = (rs_mask(aw) - di) / width;
        if (n >= count) n = count - 1;
        n = mem_string_loop(CS_BASE + CPU_EIP, ES_BASE + di, n, width, CPU_EAX, *p & 4);
        rs_put(RS_CX, aw, count - n);
        rs_put(RS_DI, aw, di + n * width);
    }
}
