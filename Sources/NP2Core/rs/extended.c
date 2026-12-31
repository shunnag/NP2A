// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// The additional instructions are enabled together with the RS model.
// Secondary opcodes are consumed once. Never guess beyond a cold page or
// replace a split/device fetch by reading it twice.
#include "machine.h"
#include "bits.h"
#include "rs_mp.h"
#include "simd.h"
#include <np2a_pcmp.h>
#include <i386c/ia32/resolve.h>
#include <pccore.h>

static void identify(void)
{
    uint32_t leaf = CPU_EAX, sub = CPU_ECX;
    uint32_t a = 0, b = 0, c = 0, d = 0;
    CPU_WORKCLOCK(12);
    switch (leaf) {
    case 0: {
        const char *vendor = np2cfg.cpu_vendor_o[0] ? i386cpuid.cpu_vendor : CPU_VENDOR_INTEL;
        a = rs_mp_count > 1 ? 0x0b : 7;
        memcpy(&b, vendor, 4);
        memcpy(&d, vendor + 4, 4);
        memcpy(&c, vendor + 8, 4);
        break;
    }
    case 1:
        a = RS_MODEL_SIGNATURE;
        d = rs_mp_features();
        b = (rs_mp_id << 24) | (rs_mp_count << 16) | ((d & CPU_FEATURE_CLFSH) ? 8u << 8 : 0);
        c = (i386cpuid.cpu_feature_ecx & CPU_FEATURES_ECX_ALL) | RS_MOVBE;
        break;
    case 2: a = 1; break;
    case 7:
        if (!sub) b = RS_BMI1 | RS_BMI2 | RS_ADX;
        break;
    case 0x0b: // One thread per core, one package.
        if (rs_mp_count > 1) {
            c = sub & 255;
            d = rs_mp_id;
            if (!sub) { b = 1; c |= 1u << 8; }
            else if (sub == 1) {
                a = __builtin_ctz(rs_mp_count);
                b = rs_mp_count;
                c |= 2u << 8;
            }
        }
        break;
    case 0x80000000: a = 0x80000004; break;
    case 0x80000001: c = RS_LZCNT; d = RS_RDTSCP; break;
    case 0x80000002: case 0x80000003: case 0x80000004: {
        char name[48] = RS_BRAND;
        if (np2cfg.cpu_brandstring_o[0]) {
            memset(name, 0, sizeof(name));
            memcpy(name, i386cpuid.cpu_brandstring, strnlen(i386cpuid.cpu_brandstring, sizeof(name)));
        }
        const char *p = name + (leaf - 0x80000002) * 16;
        memcpy(&a, p, 4); memcpy(&b, p + 4, 4);
        memcpy(&c, p + 8, 4); memcpy(&d, p + 12, 4);
        break;
    }
    }
    CPU_EAX = a; CPU_EBX = b; CPU_ECX = c; CPU_EDX = d;
}

// IA-32 SYSENTER/SYSEXIT synthesize flat descriptors. Even a selector
// beyond the GDT limit is legal here. Reuse the CPU's actual CS/SS loads
// to switch the fetch mask, stack width and paging access class together.
static void system_call(bool leave)
{
    uint16_t base = i386msr.reg.ia32_sysenter_cs & 0xfffcu;
    if (!CPU_STAT_PM || !base || (leave && (CPU_STAT_VM86 || CPU_STAT_CPL))) {
        EXCEPTION(GP_EXCEPTION, 0);
        return;
    }
    unsigned cpl = leave ? 3 : 0;
    uint16_t cs = base + (leave ? 16 : 0);
    descriptor_t segment = {
        .valid = 1, .p = 1, .type = 11, .dpl = cpl, .rpl = cpl, .s = 1, .d = 1,
        .u.seg = {.limit = UINT32_MAX, .c = 1, .g = 1, .wr = 1}
    };
    CPU_WORKCLOCK(12);
    if (!leave) {
        if (CPU_STAT_VM86) change_vm(0);
        CPU_EFLAG &= ~(VM_FLAG | I_FLAG | RF_FLAG);
    }
    load_cs(cs, &segment, cpl);
    segment.u.seg.c = 0;
    segment.type = 3;
    load_ss((uint16_t)(cs + 8), &segment, cpl);
    CPU_ESP = leave ? CPU_ECX : (uint32_t)i386msr.reg.ia32_sysenter_esp;
    CPU_EIP = leave ? CPU_EDX : (uint32_t)i386msr.reg.ia32_sysenter_eip;
}

unsigned rs_octet(void)
{
    uint32_t mask = rs_ip_mask(rs_defaults());
    if (((CPU_EIP - CPU_PREV_EIP) & mask) >= 15) { EXCEPTION(GP_EXCEPTION, 0); }
    unsigned x;
    GET_PCBYTE(x);
    return x;
}

uint32_t rs_ea(unsigned m)
{
    uint32_t addr = calc_ea_dst(m);
    if (((CPU_EIP - CPU_PREV_EIP) & rs_ip_mask(rs_defaults())) > 15) {
        EXCEPTION(GP_EXCEPTION, 0);
    }
    return addr;
}

static inline uint32_t source(unsigned m, uint32_t addr, unsigned w)
{
    if (m >= 0xc0) return rs_get(m & 7, w);
    unsigned seg = CPU_INST_SEGREG_INDEX;
    if (w == 1) return cpu_vmemoryread(seg, addr);
    if (w == 2) return cpu_vmemoryread_w(seg, addr);
    return cpu_vmemoryread_d(seg, addr);
}

static inline void rs_commit_flags(RSFlags f)
{
    CPU_FLAGL = f.low;
    CPU_OV = f.ov;
}

static inline bool size_override(void)
{
    return CPU_INST_OP32 != CPU_STATSAVE.cpu_inst_default.op_32;
}

static void vex_or_les(const RSOp *op)
{
    unsigned map = rs_octet();
    if (map < 0xc0) {
        // C4 with a memory ModR/M remains LES, including across pages.
        unsigned width = CPU_INST_OP32 ? 4 : 2;
        uint32_t addr = rs_ea(map);
        uint32_t value = source(map, addr, width);
        uint16_t selector = cpu_vmemoryread_w(CPU_INST_SEGREG_INDEX, addr + width);
        LOAD_SEGREG(RS_ES, selector);
        rs_put((map >> 3) & 7, width, value);
        return;
    }
    map &= 31;
    if (!CPU_STAT_PM || CPU_STAT_VM86 ||
        size_override() || op->rep || (map != 2 && map != 3)) goto invalid;
    unsigned v = rs_octet(), pp = v & 3, src = (~v >> 3) & 7;
    if (v & 4) goto invalid; // L must be 0; W is ignored outside long mode
    unsigned opcode = rs_octet();
    if (map == 3) {
        if (opcode != 0xf0 || pp != 3 || (v & 0x78) != 0x78) goto invalid;
    } else {
        if (!((opcode == 0xf2 && !pp) || (opcode == 0xf3 && !pp) ||
              (opcode == 0xf5 && pp != 1) || (opcode == 0xf6 && pp == 3) ||
              opcode == 0xf7)) goto invalid;
    }
    unsigned m = rs_octet(), dst = (m >> 3) & 7;
    if (opcode == 0xf3 && (dst == 0 || dst > 3)) goto invalid;
    uint32_t addr = m < 0xc0 ? rs_ea(m) : 0;
    unsigned rotate = map == 3 ? rs_octet() & 31 : 0;
    CPU_WORKCLOCK((m < 0xc0 ? 5 : 2));
    uint32_t x = source(m, addr, 4), y = CPU_REGS_DWORD(src);
    uint32_t result, cf = 0;
    bool flags = true;
    switch (opcode) {
    case 0xf0: // RORX
        result = (x >> rotate) | (x << ((0u - rotate) & 31));
        flags = false;
        break;
    case 0xf2: result = ~y & x; break; // ANDN
    case 0xf3:
        if (dst == 1) result = x & (x - 1); // BLSR
        else if (dst == 2) result = x ^ (x - 1); // BLSMSK
        else result = x & (0u - x); // BLSI
        cf = dst == 3 ? x != 0 : x == 0;
        dst = src;
        break;
    case 0xf5:
        if (!pp) {
            result = rs_bzhi(x, y);
            cf = (y & 255) >= 32;
        } else {
            result = rs_permute(y, x, pp == 3); // PDEP / PEXT
            flags = false;
        }
        break;
    case 0xf6: { // MULX, high half wins for coinciding destinations
        uint64_t wide = (uint64_t)CPU_EDX * x;
        CPU_REGS_DWORD(src) = (uint32_t)wide;
        result = (uint32_t)(wide >> 32);
        flags = false;
        break;
    }
    default:
        if (!pp) result = rs_bextr(x, y);
        else {
            unsigned n = y & 31;
            result = pp == 1 ? x << n : pp == 2 ? (uint32_t)((int32_t)x >> n) : x >> n;
            flags = false;
        }
        break;
    }
    CPU_REGS_DWORD(dst) = result;
    if (flags) {
        CPU_FLAGL = cf | (!result ? RS_ZF : 0) |
                    (opcode != 0xf7 && (result >> 31) ? RS_SF : 0);
        CPU_OV = 0;
    }
    return;
invalid:
    EXCEPTION(UD_EXCEPTION, 0);
}

static bool packed_access(const RSOp *, unsigned sub, bool map38);

static void map38(const RSOp *op)
{
    unsigned sub = rs_octet(), wide = CPU_INST_OP32 ? 4 : 2;
    if (sub == 0xf6 && (op->rep == 0xf3 || (size_override() && !op->rep))) {
        unsigned m = rs_octet(), dst = (m >> 3) & 7;
        uint32_t addr = m < 0xc0 ? rs_ea(m) : 0;
        CPU_WORKCLOCK((m < 0xc0 ? 5 : 2));
        uint32_t input = source(m, addr, 4);
        RSFlags f = {CPU_FLAGL, CPU_OV};
        CPU_REGS_DWORD(dst) = rs_adx(CPU_REGS_DWORD(dst), input, op->rep == 0xf3, &f);
        rs_commit_flags(f);
        return;
    }
    if (sub == 0xf0 || sub == 0xf1) {
        if (op->rep == 0xf3) goto invalid;
        if (op->rep && !(i386cpuid.cpu_feature_ecx & CPU_FEATURE_ECX_SSE4_2)) goto invalid;
        unsigned m = rs_octet(), dst = (m >> 3) & 7;
        if (!op->rep && m >= 0xc0) goto invalid;
        uint32_t addr = m < 0xc0 ? rs_ea(m) : 0;
        CPU_WORKCLOCK((m < 0xc0 ? 5 : 2));
        if (op->rep) {
            unsigned w = sub == 0xf0 ? 1 : wide;
            uint32_t value = source(m, addr, w);
            CPU_REGS_DWORD(dst) = rs_crc32c(CPU_REGS_DWORD(dst), value, w);
        } else if (sub == 0xf0) {
            uint32_t v = source(m, addr, wide);
            rs_put(dst, wide, wide == 2 ? __builtin_bswap16(v) : __builtin_bswap32(v));
        } else {
            uint32_t value = CPU_REGS_DWORD(dst);
            if (wide == 2)
                cpu_vmemorywrite_w(CPU_INST_SEGREG_INDEX, addr, __builtin_bswap16(value));
            else cpu_vmemorywrite_d(CPU_INST_SEGREG_INDEX, addr, __builtin_bswap32(value));
        }
        return;
    }
    if (rs_media(op, sub, size_override())) return;
    if (packed_access(op, sub, true)) return;
    if (!(i386cpuid.cpu_feature_ecx & CPU_FEATURE_ECX_SSSE3)) goto invalid;
    void (*fn)(void) = size_override() ? insttable_3byte660F38_32[sub] : NULL;
    if (!fn && op->rep == 0xf2)
        fn = CPU_INST_OP32 ? insttable_3byteF20F38_32[sub] : insttable_3byteF20F38_16[sub];
    if (!fn) fn = insttable_2byte0F38_32[sub];
    if (fn) { fn(); return; }
invalid:
    EXCEPTION(UD_EXCEPTION, 0);
}

// Decoded vectors can reach this point on a cold page, with an
// invalid control bit, or through a split instruction fetch.
static bool packed_access(const RSOp *op, unsigned sub, bool map38)
{
    RSOp v = *op;
    if (map38 ? !rs_packed38(&v, sub, rs_defaults()) : !rs_packed(&v, sub, rs_defaults())) return false;
    if (!rs_extensions(rs_vector_extension(v.cc))) { EXCEPTION(UD_EXCEPTION, 0); }
    unsigned m = rs_octet(), reg = (m >> 3) & 7, rm = m < 0xc0 ? RS_MEM : m & 7;
    v.src = sub == 0x7f ? reg : rm;
    v.dst = sub == 0x7f ? rm : reg;
    uint32_t offset = m < 0xc0 ? rs_ea(m) : 0;
    if (rs_shuffle(v.cc)) v.imm = rs_octet();
    bool single = v.cc == RSV_SHUFPS || (!map38 && (sub == 0x14 || sub == 0x15) && v.extra == 2);
    uint32_t need = single ? CPU_FEATURE_SSE :
                    v.width == 16 ? CPU_FEATURE_SSE2 : CPU_FEATURE_MMX;
    if (!(i386cpuid.cpu_feature & need) || (CPU_CR0 & CPU_CR0_EM) ||
        (v.width == 16 && !(CPU_CR4 & CPU_CR4_OSFXSR))) { EXCEPTION(UD_EXCEPTION, 0); }
    if (CPU_CR0 & CPU_CR0_TS) { EXCEPTION(NM_EXCEPTION, 0); }
    CPU_WORKCLOCK(2);
    if (m >= 0xc0) rs_simd_step(&v, NULL);
    else {
        uint8_t operand[16];
        bool store = v.dst == RS_MEM;
        unsigned align = rs_xmm_aligned(&v) ? 16 : 1;
        RSOperand mem = rs_prepare(offset, v.width, align, store);
        if (!store) rs_transfer(mem, operand, 0, v.width, false);
        rs_simd_step(&v, operand);
        if (store) rs_transfer(mem, operand, 0, v.width, true);
    }
    return true;
}

// The memory form accepts unaligned data. Bounds and permissions
// still apply to the entire 16-byte operand, even for empty strings.
static void text_compare(const RSOp *op, unsigned code)
{
    if (!size_override() || op->rep || !rs_extensions(4) ||
        (CPU_CR0 & CPU_CR0_EM) || !(CPU_CR4 & CPU_CR4_OSFXSR)) {
        EXCEPTION(UD_EXCEPTION, 0);
    }
    if (CPU_CR0 & CPU_CR0_TS) { EXCEPTION(NM_EXCEPTION, 0); }
    unsigned m = rs_octet();
    uint32_t address = m < 0xc0 ? rs_ea(m) : 0;
    unsigned control = rs_octet();
    CPU_WORKCLOCK(2);
    const uint8_t *left = rs_simd_register((m >> 3) & 7, 16);
    uint8_t bytes[16];
    const uint8_t *right;
    if (m < 0xc0) {
        rs_transfer(rs_prepare(address, 16, 1, false), bytes, 0, 16, false);
        right = bytes;
    } else right = rs_simd_register(m & 7, 16);
    NP2APcmp result = np2a_pcmp(left, right, control, code & 2, CPU_EAX, CPU_EDX);
    if (code & 1) CPU_ECX = np2a_pcmp_index(result.bits, control);
    else np2a_pcmp_mask(rs_simd_register(0, 16), result.bits, control);
    CPU_FLAGL = (uint8_t)((CPU_FLAGL & ~0xd5u) | result.flags);
    CPU_OV = result.flags & O_FLAG;
}

void rs_extended(const RSOp *op)
{
    if (op->opcode == 0xc4) { vex_or_les(op); return; }
    unsigned sub = rs_octet();
    if (rs_386() && !rs_386_secondary(sub)) { EXCEPTION(UD_EXCEPTION, 0); }
    if ((op->mode & RS_LOCK) || (sub & 0xfe) == 0xb0 || (sub & 0xfe) == 0xc0 ||
        sub == 0xc7 || sub == 0xa3 || sub == 0xab || sub == 0xb3 || sub == 0xbb || sub == 0xba) {
        rs_rmw(op, sub);
        return;
    }
    if ((sub & 0xf6) == 0xa0 && CPU_INST_OP32) {
        rs_selector32(sub & 8 ? RS_GS : RS_FS, sub & 1);
        return;
    }
    if (rs_386()) { rs_386_extended(sub); return; }
    if (sub == 0xae) { rs_group15(op, size_override()); return; }
    if (sub == 0x31) { rs_mp_timestamp(false); return; }
    if (sub == 0x34 || sub == 0x35) { system_call(sub == 0x35); return; }
    if (sub == 0x01) {
        // Read the ModR/M byte just once. Other group 7 memory operands
        // retain the board's system-register and page invalidation paths.
        unsigned m = rs_octet();
        if (m == 0xf9) { rs_mp_timestamp(true); return; }
        unsigned group = (m >> 3) & 7;
        if (m >= 0xc0 && group != 4 && group != 6) { EXCEPTION(UD_EXCEPTION, 0); }
        insttable_G7[group](m);
        return;
    }
    if ((sub == 0x30 || sub == 0x32) && rs_mp_msr(sub == 0x30)) return;
    if (sub == 0x38) { map38(op); return; }
    if (sub == 0x3a) {
        if (!(i386cpuid.cpu_feature_ecx & CPU_FEATURE_ECX_SSSE3)) { EXCEPTION(UD_EXCEPTION, 0); }
        unsigned code = rs_octet();
        if (code == 0x0f && packed_access(op, 0x10f, false)) return;
        if (rs_media(op, 0x100 | code, size_override())) return;
        if (code >= 0x60 && code <= 0x63) { text_compare(op, code); return; }
        if ((code >= 8 && code <= 11) || code == 0x40 || code == 0x41) {
            rs_xmm(op, 0x100 | code, size_override());
            return;
        }
        void (*fn)(void) = size_override() ? insttable_3byte660F3A_32[code] : NULL;
        if (!fn) fn = insttable_2byte0F3A_32[code];
        if (!fn) { EXCEPTION(UD_EXCEPTION, 0); return; }
        fn();
        return;
    }
    if (sub == 0xa2) {
        identify();
        return;
    }
    if (op->rep == 0xf3 && (sub == 0xb8 || sub == 0xbc || sub == 0xbd)) {
        if (sub == 0xb8 && !(i386cpuid.cpu_feature_ecx & CPU_FEATURE_ECX_POPCNT)) {
            EXCEPTION(UD_EXCEPTION, 0);
            return;
        }
        unsigned m = rs_octet(), wide = CPU_INST_OP32 ? 4 : 2;
        uint32_t addr = m < 0xc0 ? rs_ea(m) : 0;
        CPU_WORKCLOCK((m < 0xc0 ? 5 : 2));
        uint32_t input = source(m, addr, wide);
        RSFlags f;
        uint32_t value = rs_count(sub, input, wide, &f);
        rs_put((m >> 3) & 7, wide, value);
        rs_commit_flags(f);
        return;
    }
    if (rs_xmm(op, sub, size_override())) return;
    if (packed_access(op, sub, false)) return;
    // Preserve the machine's prefix precedence for shared instruction
    // helpers. We already fetched the secondary byte, so dispatch here.
    void (*fn)(void) = size_override() ? insttable_2byte660F_32[sub] : NULL;
    if (!fn && op->rep == 0xf2) fn = insttable_2byteF20F_32[sub];
    if (!fn && op->rep == 0xf3) fn = insttable_2byteF30F_32[sub];
    if (!fn) fn = insttable_2byte[CPU_INST_OP32][sub];
    if (!fn) { EXCEPTION(UD_EXCEPTION, 0); return; }
    fn();
}
