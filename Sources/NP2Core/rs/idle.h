// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Prove a fixed point, never infer one from a repeated PC or a PAUSE.
// This is a read-only check of a single path between interrupt boundaries.
// No instruction pointer or borrowed page survives the check.
#ifndef NP2A_RS_IDLE_H
#define NP2A_RS_IDLE_H
#include "block.h"
#include "integer.h"
#include <string.h>

// Return only complete, side-effect-free periods in a dispatch. The
// scheduler owns the outer deadline and any previous overrun ("ahead").
static inline uint32_t rs_idle_group(uint32_t ticks, uint32_t ahead, uint32_t window)
{
    if (!ticks || window <= ahead) return 0;
    return (window - ahead) / ticks;
}

enum { RS_IDLE_LIMIT = 32 };
typedef struct {
    uint32_t linear;
    uint16_t index, size;
    int access;
} RSIdleRead;

typedef struct { uint32_t periods, runs; } RSIdleSpan;

// The first slice has 'budget' clocks left. Every further idle period
// adds exactly 'ticks' clocks after charging the previous overrun.
// Stop within a suffix the caller can retire precisely. For x87 only
// the taken branch qualifies. A pixel copy can stop at its last store
// or later and must leave any unissued instructions for the next slice.
// 'room' excludes the first slice and is bounded by the board deadline.
static inline RSIdleSpan rs_idle_span(uint32_t budget, uint32_t ticks, uint32_t room,
                                     uint32_t cost, uint32_t suffix, uint32_t last)
{
    const RSIdleSpan none = {0, 0};
    if (!budget || !ticks || !suffix || suffix >= cost || !last) return none;
    uint64_t cap = (uint64_t)cost * last;
    if (cap <= budget) return none;
    if (cap - budget < room) room = (uint32_t)(cap - budget);
    uint32_t periods = room / ticks;
    // Some loop lengths have no such boundary. Limit the search cost.
    for (unsigned i = 0; periods && i < 32; ++i, --periods) {
        uint64_t end = (uint64_t)budget + periods * ticks;
        uint32_t runs = (uint32_t)((end - 1) / cost + 1);
        if ((uint64_t)runs * cost - end < suffix) return (RSIdleSpan){periods, runs};
    }
    return none;
}

// Each range has already passed its segment, page and access checks.
// Collapse overlapping decoder windows once, after a successful probe.
// Never read a gap, cross a page, or use a read to justify a stack write.
static inline unsigned rs_idle_compact(RSIdleRead *reads, unsigned n, unsigned page_size)
{
    for (unsigned j = 1; j < n; ++j) {
        RSIdleRead key = reads[j];
        unsigned i = j;
        while (i) {
            const RSIdleRead *r = &reads[i - 1];
            if (r->access < key.access ||
                (r->access == key.access && r->linear <= key.linear)) break;
            reads[i] = *r;
            --i;
        }
        reads[i] = key;
    }
    unsigned count = 0;
    for (unsigned j = 0; j < n; ++j) {
        RSIdleRead r = reads[j];
        if (count) {
            RSIdleRead *prev = &reads[count - 1];
            unsigned offset = r.linear - prev->linear;
            if (prev->access == r.access && offset <= prev->size &&
                (prev->linear ^ r.linear) < page_size) {
                if (offset + r.size > prev->size) prev->size = (uint16_t)(offset + r.size);
                continue;
            }
        }
        reads[count++] = r;
    }
    return count;
}

typedef struct {
    uint32_t pc, reg[8], pci_entry;
    bool issue;
    RSFlags flags;
    const void *context;
    // The caller guarantees flat 32-bit code and validates the live mapping,
    // segment, width and permission without filling a TLB or reading a device.
    const uint8_t *(*borrow)(const void *, unsigned seg, uint32_t offset, unsigned size, bool store);
} RSIdleView;

static inline bool rs_idle_word(const RSIdleView *v, unsigned seg, uint32_t offset,
                                bool store, uint32_t *word)
{
    if (seg >= RS_NO_SEG || seg == RS_CS) return false;
    const uint8_t *p = v->borrow(v->context, seg, offset, 4, store);
    if (!p) return false;
    memcpy(word, p, 4);
    return true;
}

// A nonzero result certifies ONE complete period from IF=1 through
// CLI ... STI and its NOP shadow. All GPR writes must be identities.
// A single balanced near call is possible if its stack write would
// reproduce the return address already in ordinary writable RAM.
static inline unsigned rs_idle_period(const RSIdleView *v)
{
    const unsigned mode = RS_OP32 | RS_AS32;
    uint32_t pc = v->pc, sp = v->reg[RS_SP], ret = 0;
    unsigned ticks = 0;
    RSFlags flags = v->flags;
    bool cli = false, call = false;
    for (unsigned n = 0; n < RS_IDLE_LIMIT; ++n) {
        // Leave split instructions, IP wrap and the PCI BIOS32 hook
        // with the ordinary engine. Only an unprefixed NOP may end STI.
        const uint8_t *p = v->borrow(v->context, RS_CS, pc, 15, false);
        if (!p) return 0;
        if (*p == 0x90 || (*p == 0xf3 && p[1] == 0x90)) {
            unsigned length = *p == 0x90 ? 1 : 2;
            if (!rs_pci_padding(pc, length, v->pci_entry)) return 0;
            pc += length; // NP2kai's NOP and PAUSE cost zero bus clocks.
            continue;
        }
        RSOp o;
        if (!rs_decode(&o, p, 15, mode) || o.width != 4 || o.rep ||
            (o.mode & ~RS_OVERRIDE) != mode ||
            (o.head != 1 && !(o.head == 2 && (o.mode & RS_OVERRIDE)))) return 0;
        pc += o.len;
        if (v->issue) o.cycles = rs_issue_cost(&o);
        ticks += o.cycles;
        if (o.kind == RS_FLAG) {
            if (o.head != 1) return 0;
            if (o.opcode == 0xfa && !cli) { cli = true; continue; }
            if (o.opcode != 0xfb || !cli || call || pc + 1 != v->pc ||
                flags.low != v->flags.low || flags.ov != v->flags.ov ||
                !rs_pci_padding(pc, 1, v->pci_entry) || p[1] != 0x90) return 0;
            return ticks;
        }
        if (o.kind == RS_JCC) {
            if (rs_condition(o.cc, flags)) {
                pc += o.imm;
                ticks += rs_branch_cost(&o) - o.cycles;
            }
            continue;
        }
        if (o.kind == RS_RET) {
            uint32_t word;
            if (!call || o.opcode != 0xc3 ||
                !rs_idle_word(v, RS_SS, sp, false, &word) || word != ret) return 0;
            call = false;
            sp += 4;
            pc = ret;
            continue;
        }
        bool indirect = o.kind == RS_FRAME && o.opcode == 0xff && o.extra == 2 && o.src == RS_MEM;
        if (!indirect && o.kind != RS_LEA && o.kind != RS_MOV && o.kind != RS_CMP) return 0;
        // Avoid implicit changes to address expressions through the call.
        if (o.base == RS_SP || o.index == RS_SP || o.dst == RS_SP || o.src == RS_SP) return 0;
        uint32_t a = o.disp, word = 0;
        if (o.base < 8) a += v->reg[o.base];
        if (o.index < 8) a += v->reg[o.index] << o.scale;
        if (rs_memory(&o) && !rs_idle_word(v, o.seg, a, false, &word)) return 0;
        if (indirect) {
            uint32_t saved;
            if (call || sp < 4 || !rs_idle_word(v, RS_SS, sp - 4, true, &saved) || saved != pc)
                return 0;
            call = true;
            sp -= 4;
            ret = pc;
            pc = word;
        } else if (o.kind == RS_CMP) {
            if (o.dst > RS_MEM || o.src > RS_IMM) return 0;
            uint32_t left = o.dst == RS_MEM ? word : v->reg[o.dst];
            uint32_t right = o.src == RS_MEM ? word : o.src == RS_IMM ? o.imm : v->reg[o.src];
            rs_alu(RS_CMP, 4, left, right, &flags);
        } else {
            if (o.dst >= 8 || (o.kind == RS_MOV && o.src != RS_MEM) ||
                v->reg[o.dst] != (o.kind == RS_LEA ? a : word)) return 0;
        }
    }
    return 0;
}
#endif
