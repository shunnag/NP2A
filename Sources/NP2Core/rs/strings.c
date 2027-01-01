// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Restartable string execution, shared by ordinary decode and a fetch
// crossing a page. The PC-98 bus owns write mapping, waits and dirty bits.
#include "machine.h"
#include "rs_display.h"
#include "rs_voodoo2.h"
#include "scan.h"

extern uint32_t MEMCALL mem_rep_write(uint32_t, uint32_t, uint32_t, unsigned, uint32_t, BOOL);

// Number of complete elements before an index rolls over. Avoid a 4 GiB
// intermediate even for ECX = -1. A straddling element uses the bus.
static inline unsigned limit(unsigned n, uint32_t index, unsigned width, uint32_t end, bool reverse)
{
    if (index > end || end - index < width - 1) return 0;
    uint32_t room = reverse ? index : end - index;
    if (!reverse) room -= width - 1;
    unsigned extra = room / width;
    return n > extra ? extra + 1 : n;
}

static inline const uint8_t *read_span(unsigned seg, uint32_t index, unsigned w,
                                        bool reverse, unsigned *count)
{
    uint32_t linear = CPU_STAT_SREGBASE(seg) + index;
    uint32_t left = linear, size = CPU_MEMWRITEMAX;
    const uint8_t *p;
    if (CPU_STAT_PM) {
        if (!rs_whole_segment(seg, false)) return NULL;
        left &= CPU_PAGE_MASK;
        size = CPU_PAGE_SIZE;
        p = cpu_rep_page(linear, false);
        if (!p) return NULL;
    } else {
        if (linear >= size) return NULL;
        p = mem + linear;
    }
    if (size - left < w) return NULL;
    unsigned n = reverse ? left / w + 1 : (size - left) / w;
    if (*count > n) *count = n;
    return p;
}

static inline uint32_t read_bus(unsigned seg, unsigned index, unsigned w)
{
    if (w == 1) return cpu_vmemoryread(seg, index);
    if (w == 2) return cpu_vmemoryread_w(seg, index);
    return cpu_vmemoryread_d(seg, index);
}

static inline void write_bus(unsigned index, unsigned w, uint32_t v)
{
    if (w == 1) cpu_vmemorywrite(RS_ES, index, (uint8_t)v);
    else if (w == 2) cpu_vmemorywrite_w(RS_ES, index, (uint16_t)v);
    else cpu_vmemorywrite_d(RS_ES, index, v);
}

// After a bus rejects a span (e.g. EGC), pay for the actual accesses,
// not another range/alias/page probe per element. Keep the per-element
// loads and register commits here. Either access can leave via #PF/#GP.
static inline __attribute__((always_inline))
void repeat_bus(unsigned seg, unsigned aw, unsigned width, unsigned delta, bool move)
{
    do {
        unsigned di = rs_get(RS_DI, aw), si = rs_get(RS_SI, aw);
        CPU_WORKCLOCK(move ? 5 : 3);
        uint32_t value = move ? read_bus(seg, si, width) : CPU_EAX;
        write_bus(di, width, value);
        if (move) rs_put(RS_SI, aw, si + delta);
        rs_put(RS_DI, aw, di + delta);
        unsigned left = rs_get(RS_CX, aw) - 1;
        rs_put(RS_CX, aw, left);
        if (!left) return;
    } while (CPU_REMCLOCK > 0);
    CPU_EFLAG |= RF_FLAG;
    CPU_EIP = CPU_PREV_EIP;
}

static inline __attribute__((always_inline))
void repeat_width(unsigned seg, unsigned aw, unsigned w, bool reverse, bool move)
{
    unsigned delta = reverse ? 0u - w : w;
    if (w == 1) repeat_bus(seg, aw, 1, delta, move);
    else if (w == 2) repeat_bus(seg, aw, 2, delta, move);
    else repeat_bus(seg, aw, 4, delta, move);
}

// mem_rep_write has already handled ordinary RAM. Stay within the
// current pair of pages and charge the same last partial time slice
// as repeat_bus. SEG limits and 16-bit index wrap already bound n.
static unsigned display_movsd(uint32_t dst, uint32_t src, unsigned n)
{
    if (CPU_REMCLOCK <= 15 || !CPU_STAT_PAGING) return 0;
    unsigned bytes = CPU_PAGE_SIZE - (dst & CPU_PAGE_MASK);
    unsigned room = CPU_PAGE_SIZE - (src & CPU_PAGE_MASK);
    if (bytes > room) bytes = room;
    unsigned budget = 1 + ((unsigned)CPU_REMCLOCK - 1) / 5;
    if (n > budget) n = budget;
    if (n > bytes / 4) n = bytes / 4;
    if (n < 4 || !cpu_rs_display_movsd(dst, src, n * 4)) return 0;
    CPU_WORKCLOCK((int)(n * 5));
    return n;
}

void rs_string(unsigned opcode, bool step)
{
    const unsigned op = opcode & ~1u;
    const bool move = op == 0xa4, store = op == 0xaa, load = op == 0xac, scan = op == 0xae;
    const bool write = move || store, compare = !write && !load, source = !scan && !store;
    const bool repeat = CPU_INST_REPUSE != 0, equal = CPU_INST_REPUSE == 0xf3;
    const bool reverse = (CPU_FLAG & D_FLAG) != 0;
    const unsigned w = !(opcode & 1) ? 1 : CPU_INST_OP32 ? 4 : 2;
    const unsigned aw = CPU_INST_AS32 ? 4 : 2;
    const unsigned cost = store ? 3 : scan ? 7 : compare ? 8 : 5;
    unsigned count = repeat ? rs_get(RS_CX, aw) : 1;
    if (repeat) {
        CPU_WORKCLOCK(5);
        if (!count) return;
    }
    const bool trace = step && CPU_TRAP;
    bool retried = false;
    unsigned seg = DS_FIX;
    if (source) CPU_INST_SEGREG_INDEX = seg;
    // Both the address-size wrap and the cached descriptor bound the
    // bulk transfer. The bus handles a single straddling element, so
    // a fault leaves all prior iterations committed, never the next.
    uint32_t src_end = rs_mask(aw), dst_end = src_end;
    if (!CPU_STAT_PM && rs_checked()) {
        if (source && src_end > CPU_STAT_SREG(seg).u.seg.limit)
            src_end = CPU_STAT_SREG(seg).u.seg.limit;
        if (!load && dst_end > CPU_STAT_SREG(RS_ES).u.seg.limit)
            dst_end = CPU_STAT_SREG(RS_ES).u.seg.limit;
    }
    for (;;) {
        unsigned si = rs_get(RS_SI, aw), di = rs_get(RS_DI, aw);
        unsigned n = step ? 1 : count;
        if (source) n = limit(n, si, w, src_end, reverse);
        if (!load) n = limit(n, di, w, dst_end, reverse);
        unsigned done = 0;
        if (write && n >= 4 && (!CPU_STAT_PM || (rs_whole_segment(RS_ES, true) &&
                                                  (!move || rs_whole_segment(seg, false))))) {
            // Includes PC-98 plane selection, GRCG, overlapping source
            // and destination, and all model-specific memory waits.
            done = mem_rep_write(ES_BASE + di, CPU_STAT_SREGBASE(seg) + si,
                                 n, w, CPU_EAX, move);
            if (!done && move && w == 4 && !reverse && (rs_nd2.movsd || rs_v2_count))
                done = display_movsd(ES_BASE + di, CPU_STAT_SREGBASE(seg) + si, n);
        }
        if (write && repeat && !trace) {
            // One scalar element can prime the protected-mode page cache
            // or finish a crossing. Retry once before staying on the bus.
            if (!done && (retried || reverse || !CPU_STAT_PM || step || count < 4)) {
                if (move) {
                    if (aw == 2) repeat_width(seg, 2, w, reverse, true);
                    else repeat_width(seg, 4, w, reverse, true);
                } else {
                    if (aw == 2) repeat_width(seg, 2, w, reverse, false);
                    else repeat_width(seg, 4, w, reverse, false);
                }
                return;
            }
            retried = !done;
        }
        if (!done) {
            // The first element still executes when REP startup alone
            // spent the slice. Complete this operand before advancing CX,
            // SI or DI, so an exception can restart at precisely that item.
            const uint8_t *from = NULL, *to = NULL;
            if (!write && n > 1 && CPU_REMCLOCK > (int)cost) {
                unsigned budget = 1 + ((unsigned)CPU_REMCLOCK - 1) / cost;
                if (n > budget) n = budget;
                if (source) from = read_span(seg, si, w, reverse, &n);
                if (!load) to = read_span(RS_ES, di, w, reverse, &n);
            }
            uint32_t lhs, rhs = 0;
            if (!write && (!source || from) && (load || to)) {
                unsigned skip = load ? n - 1 : rs_skip(to, from, n, w, CPU_EAX, equal, reverse);
                ptrdiff_t last = reverse ? -(ptrdiff_t)(skip * w) : (ptrdiff_t)(skip * w);
                done = skip + 1;
                CPU_WORKCLOCK((int)(cost * done));
                lhs = source ? rs_read(from + last, w) : rs_get(RS_AX, w);
                if (compare) rhs = rs_read(to + last, w);
            } else {
                done = 1;
                CPU_WORKCLOCK((int)cost);
                lhs = source ? read_bus(seg, si, w) : rs_get(RS_AX, w);
                if (compare) rhs = read_bus(RS_ES, di, w);
                if (write) write_bus(di, w, lhs);
            }
            if (load) rs_put(RS_AX, w, lhs);
            if (compare) {
                RSFlags f = {0};
                rs_alu(RS_CMP, w, lhs, rhs, &f);
                CPU_FLAGL = (uint8_t)f.low;
                CPU_OV = f.ov;
            }
        }
        unsigned delta = (reverse ? 0u - done : done) * w;
        if (source) rs_put(RS_SI, aw, si + delta);
        if (!load) rs_put(RS_DI, aw, di + delta);
        if (!repeat) return;
        count -= done;
        rs_put(RS_CX, aw, count);
        if (!count || (compare && !!(CPU_FLAGL & RS_ZF) != equal)) return;
        if (trace || CPU_REMCLOCK <= 0) {
            CPU_EFLAG |= RF_FLAG;
            CPU_EIP = CPU_PREV_EIP;
            return;
        }
    }
}
