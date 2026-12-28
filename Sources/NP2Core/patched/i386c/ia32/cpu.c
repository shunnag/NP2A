/*
 * Copyright (c) 2002-2003 NONAKA Kimihiro
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE AUTHOR ``AS IS'' AND ANY EXPRESS OR
 * IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES
 * OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
 * IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR ANY DIRECT, INDIRECT,
 * INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT
 * NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
 * THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include <compiler.h>
#include <dosio.h>
#include <i386c/ia32/cpu.h>
#include <i386c/ia32/ia32.mcr>

#include <i386c/ia32/inst_table.h>

#if defined(ENABLE_TRAP)
#include "trap/steptrap.h"
#endif

#if defined(SUPPORT_ASYNC_CPU)
#include <timing.h>
#include <nevent.h>
#include <pccore.h>
#include	<io/iocore.h>
#include	<sound/sound.h>
#include	<sound/beep.h>
#include	<sound/fmboard.h>
#include	<sound/soundrom.h>
#include	<cbus/mpu98ii.h>
#if defined(SUPPORT_SMPU98)
#include	<cbus/smpu98.h>
#endif
#endif

sigjmp_buf exec_1step_jmpbuf;

#if defined(IA32_INSTRUCTION_TRACE)
typedef struct {
	CPU_REGS		regs;
	disasm_context_t	disasm;

	BYTE			op[MAX_PREFIX + 2];
	int			opbytes;
} ia32_context_t;

#define	NCTX	1024

ia32_context_t ctx[NCTX];
int ctx_index = 0;

int cpu_inst_trace = 0;
#endif

#if defined(DEBUG)
int cpu_debug_rep_cont = 0;
CPU_REGS cpu_debug_rep_regs;
#endif

/* Only an unfinished REP rewinds EIP. The board can deliver an
 * interrupt or a trace trap before the following iteration. */
static inline void
np2a_finish_rep(void)
{
	if (CPU_EIP == CPU_PREV_EIP) CPU_EFLAG |= RF_FLAG;
}

void
exec_1step(void)
{
	int prefix;
	UINT32 op;

	CPU_PREV_EIP = CPU_EIP;
	if (CPU_EFLAG & RF_FLAG) CPU_EFLAG &= ~RF_FLAG;
	CPU_STATSAVE.cpu_inst = CPU_STATSAVE.cpu_inst_default;

#if defined(ENABLE_TRAP)
	steptrap(CPU_CS, CPU_EIP);
#endif

#if defined(IA32_INSTRUCTION_TRACE)
	ctx[ctx_index].regs = CPU_STATSAVE.cpu_regs;
	if (cpu_inst_trace) {
		disasm_context_t *d = &ctx[ctx_index].disasm;
		UINT32 eip = CPU_EIP;
		int rv;

		rv = disasm(&eip, d);
		if (rv == 0) {
			char buf[256];
			char tmp[32];
			int len = d->nopbytes > 8 ? 8 : d->nopbytes;
			int i;

			buf[0] = '\0';
			for (i = 0; i < len; i++) {
				snprintf(tmp, sizeof(tmp), "%02x ", d->opbyte[i]);
				milstr_ncat(buf, tmp, sizeof(buf));
			}
			for (; i < 8; i++) {
				milstr_ncat(buf, "   ", sizeof(buf));
			}
			VERBOSE(("%04x:%08x: %s%s", CPU_CS, CPU_EIP, buf, d->str));

			buf[0] = '\0';
			for (; i < d->nopbytes; i++) {
				snprintf(tmp, sizeof(tmp), "%02x ", d->opbyte[i]);
				milstr_ncat(buf, tmp, sizeof(buf));
				if ((i % 8) == 7) {
					VERBOSE(("             : %s", buf));
					buf[0] = '\0';
				}
			}
			if ((i % 8) != 0) {
				VERBOSE(("             : %s", buf));
			}
		}
	}
	ctx[ctx_index].opbytes = 0;
#endif

	for (prefix = 0; prefix < MAX_PREFIX; prefix++) {
		GET_PCBYTE(op);
#if defined(IA32_INSTRUCTION_TRACE)
		ctx[ctx_index].op[prefix] = op;
		ctx[ctx_index].opbytes++;
#endif

		/* prefix */
		if (insttable_info[op] & INST_PREFIX) {
			(*insttable_1byte[0][op])();
			continue;
		}
		break;
	}
	if (prefix == MAX_PREFIX) {
		EXCEPTION(UD_EXCEPTION, 0);
	}

#if defined(IA32_INSTRUCTION_TRACE)
	if (op == 0x0f) {
		BYTE op2;
		op2 = cpu_codefetch(CPU_EIP);
		ctx[ctx_index].op[prefix + 1] = op2;
		ctx[ctx_index].opbytes++;
	}
	ctx_index = (ctx_index + 1) % NELEMENTS(ctx);
#endif
	
	/* normal / rep, but not use */
	if (!(insttable_info[op] & INST_STRING) || !CPU_INST_REPUSE) {
#if defined(DEBUG)
		cpu_debug_rep_cont = 0;
#endif
		const int restore = CPU_TRAP && (op == 0x9d || op == 0xcf);
		(*insttable_1byte[CPU_INST_OP32][op])();
		if (restore && !CPU_TRAP)
			CPU_STAT_BP_EVENT |= CPU_STAT_BP_EVENT_STEP;
		return;
	}

	/* rep */
	CPU_WORKCLOCK(5);
#if defined(DEBUG)
	if (!cpu_debug_rep_cont) {
		cpu_debug_rep_cont = 1;
		cpu_debug_rep_regs = CPU_STATSAVE.cpu_regs;
	}
#endif
	if (!CPU_INST_AS32) {
		if (CPU_CX != 0) {
			if (!(insttable_info[op] & REP_CHECKZF)) {
				/* rep */
				for (;;) {
					(*insttable_1byte[CPU_INST_OP32][op])();
					if (--CPU_CX == 0) {
#if defined(DEBUG)
						cpu_debug_rep_cont = 0;
#endif
						break;
					}
					if (CPU_TRAP || CPU_REMCLOCK <= 0) {
						CPU_EIP = CPU_PREV_EIP;
						break;
					}
				}
			} else if (CPU_INST_REPUSE != 0xf2) {
				/* repe */
				for (;;) {
					(*insttable_1byte[CPU_INST_OP32][op])();
					if (--CPU_CX == 0 || CC_NZ) {
#if defined(DEBUG)
						cpu_debug_rep_cont = 0;
#endif
						break;
					}
					if (CPU_TRAP || CPU_REMCLOCK <= 0) {
						CPU_EIP = CPU_PREV_EIP;
						break;
					}
				}
			} else {
				/* repne */
				for (;;) {
					(*insttable_1byte[CPU_INST_OP32][op])();
					if (--CPU_CX == 0 || CC_Z) {
#if defined(DEBUG)
						cpu_debug_rep_cont = 0;
#endif
						break;
					}
					if (CPU_TRAP || CPU_REMCLOCK <= 0) {
						CPU_EIP = CPU_PREV_EIP;
						break;
					}
				}
			}
		}
	} else {
		if (CPU_ECX != 0) {
			if (!(insttable_info[op] & REP_CHECKZF)) {
				/* rep */
				for (;;) {
					(*insttable_1byte[CPU_INST_OP32][op])();
					if (--CPU_ECX == 0) {
#if defined(DEBUG)
						cpu_debug_rep_cont = 0;
#endif
						break;
					}
					if (CPU_TRAP || CPU_REMCLOCK <= 0) {
						CPU_EIP = CPU_PREV_EIP;
						break;
					}
				}
			} else if (CPU_INST_REPUSE != 0xf2) {
				/* repe */
				for (;;) {
					(*insttable_1byte[CPU_INST_OP32][op])();
					if (--CPU_ECX == 0 || CC_NZ) {
#if defined(DEBUG)
						cpu_debug_rep_cont = 0;
#endif
						break;
					}
					if (CPU_TRAP || CPU_REMCLOCK <= 0) {
						CPU_EIP = CPU_PREV_EIP;
						break;
					}
				}
			} else {
				/* repne */
				for (;;) {
					(*insttable_1byte[CPU_INST_OP32][op])();
					if (--CPU_ECX == 0 || CC_Z) {
#if defined(DEBUG)
						cpu_debug_rep_cont = 0;
#endif
						break;
					}
					if (CPU_TRAP || CPU_REMCLOCK <= 0) {
						CPU_EIP = CPU_PREV_EIP;
						break;
					}
				}
			}
		}
	}
	np2a_finish_rep();
}

#if !defined(USE_LEGACY_MEMORY_ACCESS) && !defined(SUPPORT_IA32_HAXM)
/* Read the one existing cache, owned and invalidated by paging.c.
 * Keep this declaration in sync with codefetch_cache_entry_t there.
 * Never remember a decoded byte: self-modifying code stays visible. */
extern struct codefetch_cache_entry {
	UINT32 lpage;
	int ucrw;
	UINT8 *host_page;
} codefetch_cache;
#endif

static inline const UINT8 *
fetch_page(UINT32 addr, UINT width, int access)
{
#if !defined(USE_LEGACY_MEMORY_ACCESS) && !defined(SUPPORT_IA32_HAXM)
	UINT offset = addr & CPU_PAGE_MASK;
	if (codefetch_cache.host_page != NULL &&
	    codefetch_cache.lpage == (addr & ~CPU_PAGE_MASK) &&
	    codefetch_cache.ucrw == access && offset <= CPU_PAGE_SIZE - width)
		return codefetch_cache.host_page + offset;
#endif
	return NULL;
}

#if !defined(USE_LEGACY_MEMORY_ACCESS) && !defined(SUPPORT_IA32_HAXM)
/* The code-fetch bus uses memf800 for ITF, and memmain for
 * either HMA slot if the MMIO table selected memfn0. Data accesses
 * can have additional device handlers. Never use this for data. */
#if !defined(NP2_MEMORY_ASM)
extern const unsigned int *const memp_hma_map;
#endif

static inline const UINT8 *
upper_code(UINT32 addr, UINT width)
{
#if !defined(NP2_MEMORY_ASM)
	if (addr < 0xf8000 || addr >= USE_HIMEM ||
	    (addr & CPU_ADRSMASK) != addr ||
	    (addr & 0x7fff) > 0x8000 - width)
		return NULL;
	if (addr < 0x100000)
		return mem + addr + (CPU_ITFBANK ? VRAM_STEP : 0);
	if (*memp_hma_map != 0)
		return mem + addr;
#endif
	return NULL;
}
#endif

/* The three code accessors live next to the interpreter so it can
 * inline opcode fetch. Keep the original limit test before any paging
 * and let the original accessors handle misses and boundary crossings. */
#if defined(__GNUC__)
__attribute__((always_inline))
#endif
PF_UINT8 MEMCALL
cpu_codefetch(UINT32 offset)
{
	const int access = CPU_PAGE_READ_CODE | CPU_STAT_USER_MODE;
	UINT32 addr = CS_BASE + offset;

	if (!CPU_STAT_PM || offset <= CPU_STAT_CS_LIMIT) {
		if (CPU_STAT_PM && CPU_STAT_PAGING) {
			const UINT8 *p = fetch_page(addr, 1, access);
			if (p) return *p;
			return cpu_lmemoryread_codefetch(addr, access);
		}
#if !defined(USE_LEGACY_MEMORY_ACCESS) && !defined(SUPPORT_IA32_HAXM)
		if (addr <= CPU_MEMREADMAX - 1) return mem[addr];
		{
			const UINT8 *p = upper_code(addr, 1);
			if (p) return *p;
		}
#endif
		return cpu_memoryread_codefetch(addr);
	}
	EXCEPTION(GP_EXCEPTION, 0);
	return 0;
}

PF_UINT16 MEMCALL
cpu_codefetch_w(UINT32 offset)
{
	const int access = CPU_PAGE_READ_CODE | CPU_STAT_USER_MODE;
	UINT32 addr = CS_BASE + offset;

	if (!CPU_STAT_PM || offset <= CPU_STAT_CS_LIMIT - 1) {
		if (CPU_STAT_PM && CPU_STAT_PAGING) {
			const UINT8 *p = fetch_page(addr, 2, access);
			if (p) return LOADINTELWORD(p);
			return cpu_lmemoryread_w_codefetch(addr, access);
		}
#if !defined(USE_LEGACY_MEMORY_ACCESS) && !defined(SUPPORT_IA32_HAXM)
		if (addr <= CPU_MEMREADMAX - 2) return LOADINTELWORD(mem + addr);
		{
			const UINT8 *p = upper_code(addr, 2);
			if (p) return LOADINTELWORD(p);
		}
#endif
		return cpu_memoryread_w_codefetch(addr);
	}
	EXCEPTION(GP_EXCEPTION, 0);
	return 0;
}

PF_UINT32 MEMCALL
cpu_codefetch_d(UINT32 offset)
{
	const int access = CPU_PAGE_READ_CODE | CPU_STAT_USER_MODE;
	UINT32 addr = CS_BASE + offset;

	if (!CPU_STAT_PM || offset <= CPU_STAT_CS_LIMIT - 3) {
		if (CPU_STAT_PM && CPU_STAT_PAGING) {
			const UINT8 *p = fetch_page(addr, 4, access);
			if (p) return LOADINTELDWORD(p);
			return cpu_lmemoryread_d_codefetch(addr, access);
		}
#if !defined(USE_LEGACY_MEMORY_ACCESS) && !defined(SUPPORT_IA32_HAXM)
		if (addr <= CPU_MEMREADMAX - 4) return LOADINTELDWORD(mem + addr);
		{
			const UINT8 *p = upper_code(addr, 4);
			if (p) return LOADINTELDWORD(p);
		}
#endif
		return cpu_memoryread_d_codefetch(addr);
	}
	EXCEPTION(GP_EXCEPTION, 0);
	return 0;
}

UINT8 * MEMCALL cpu_rep_page(UINT32 addr, int write);

UINT32 MEMCALL mem_rep_match(const UINT8 *dst, const UINT8 *src,
                            UINT32 n, UINT width, UINT8 key, BOOL reverse);

/* Preserve one complete element on this same page. Its flags must
 * be set before any exception raised by the next comparison. */
static const UINT8 *
compare_span(int seg, UINT32 index, UINT width, UINT32 *n, BOOL reverse)
{
	UINT32 addr = CPU_STAT_SREGBASE(seg) + index;
	UINT32 left, right, room;
	UINT32 limit = CPU_INST_AS32 ? 0xffffffffU : 0xffffU;
	const UINT8 *p;

	if (CPU_STAT_PM) {
		const UINT rd = CPU_DESC_FLAG_WHOLEADR | CPU_DESC_FLAG_READABLE;
		if (!SEG_IS_VALID(&CPU_STAT_SREG(seg)) ||
		    (CPU_STAT_SREG(seg).flag & rd) != rd)
			return NULL;
		p = cpu_rep_page(addr, FALSE);
		if (!p) return NULL;
		left = addr & CPU_PAGE_MASK;
		right = CPU_PAGE_SIZE - left;
	} else {
		if (addr >= CPU_MEMWRITEMAX) return NULL;
		p = mem + addr;
		left = addr;
		right = CPU_MEMWRITEMAX - addr;
	}
	if (right < width) return NULL;
	room = (reverse ? left : right - width) / width;
	if (*n > room) *n = room;
	if (*n < 8 || *n * width > (reverse ? index : limit - index))
		return NULL;
	return p;
}

/* Leave the deciding comparison and the last one before an event
 * to the original instruction, including all arithmetic flags. */
static UINT32
compare_prefix(UINT32 count, BOOL scan, UINT width, UINT cycles, BOOL reverse)
{
	UINT32 di = CPU_INST_AS32 ? CPU_EDI : CPU_DI;
	UINT32 si = CPU_INST_AS32 ? CPU_ESI : CPU_SI;
	UINT32 n = ((UINT32)CPU_REMCLOCK - 1) / cycles;
	const UINT8 *dst, *src = NULL;

	if (n >= count) n = count - 1;
	if (n < 8) return 0;
	dst = compare_span(CPU_ES_INDEX, di, width, &n, reverse);
	if (!dst) return 0;
	if (!scan) {
		src = compare_span(DS_FIX, si, width, &n, reverse);
		if (!src) return 0;
	}
	return mem_rep_match(dst, src, n, width, CPU_AL, reverse);
}

#if defined(__GNUC__)
__attribute__((noinline))
#endif
static int
rep_compare(UINT op, void (*single)(void))
{
	UINT32 count = CPU_INST_AS32 ? CPU_ECX : CPU_CX;
	BOOL scan = op == 0xae;
	UINT width = op == 0xa7 ? (CPU_INST_OP32 ? 4 : 2) : 1;
	UINT cycles = scan ? 7 : 8;
	BOOL retry = FALSE;
	BOOL reverse = (CPU_FLAG & D_FLAG) != 0;

	if (CPU_INST_REPUSE != (scan ? 0xf2 : 0xf3))
		return 0;
	while (count >= 16 && CPU_REMCLOCK > 0) {
		UINT32 n = compare_prefix(count, scan, width, cycles, reverse);
		if (n) {
			UINT32 delta = reverse ? 0U - n * width : n * width;
			count -= n;
			if (CPU_INST_AS32) {
				CPU_EDI += delta;
				if (!scan) CPU_ESI += delta;
				CPU_ECX = count;
			} else {
				CPU_DI += delta;
				if (!scan) CPU_SI += delta;
				CPU_CX = (UINT16)count;
			}
			CPU_WORKCLOCK(n * cycles);
			retry = FALSE;
		} else {
			/* A cold page or segment may need one real access. Give
			 * the interpreter the remainder on a second miss. */
			if (!CPU_STAT_PM || retry) return 0;
			retry = TRUE;
		}
		single();
		count--;
		if (CPU_INST_AS32) CPU_ECX = count;
		else CPU_CX = (UINT16)count;
		if (!count || (scan ? CC_Z : CC_NZ)) {
#if defined(DEBUG)
			cpu_debug_rep_cont = 0;
#endif
			return 1;
		}
		if (CPU_REMCLOCK <= 0) {
			CPU_EIP = CPU_PREV_EIP;
			np2a_finish_rep();
			return 1;
		}
	}
	return 0;
}

#if defined(__aarch64__) && defined(__clang__) && defined(BYTESEX_LITTLE) && \
    !defined(DEBUG) && !defined(ENABLE_TRAP) && \
    !defined(IA32_INSTRUCTION_TRACE) && !defined(USE_CPU_MODRMPREFETCH) && \
    !defined(USE_CPU_INLINEINST) && !defined(USE_CPU_EIPMASK) && \
    !defined(SUPPORT_MULTITHREAD) && !defined(SUPPORT_ASYNC_CPU) && \
    !defined(USE_LEGACY_MEMORY_ACCESS) && !defined(SUPPORT_IA32_HAXM)
#define IA32_CODE_PAIR
extern UINT gdc_vsync_cycles(UINT port, UINT waiting, UINT clocks);

/* IN AL,port (or DX) / TEST or AND AL,20h / JZ or JNZ back to IN.
 * A miss stays with the original handler. In particular, never inspect
 * a second page, read the I/O bitmap speculatively or prefetch MMIO. */
static __attribute__((noinline)) void
poll_vsync(UINT port, UINT size, UINT32 ip, UINT32 addr, const UINT8 *src)
{
	UINT mask, elapsed;
	if (CPU_TRAP || ip > CPU_STAT_CS_LIMIT || CPU_STAT_CS_LIMIT - ip < size + 3 ||
	    (!CPU_INST_OP32 && ip > 0xffff - size - 3))
		return;
	if (CPU_STAT_PM && (CPU_STAT_VM86 || CPU_STAT_CPL > CPU_STAT_IOPL))
		return;
	/* src is a live two-byte hit. Require the entire loop in the
	 * same region. The next real IN always sees the current binding. */
	/* The caller validates the mapping, including ITF ROM. All
	 * mapping boundaries are at least 4 KiB aligned. */
	if ((addr & CPU_PAGE_MASK) > CPU_PAGE_SIZE - size - 4) return;
	src += size;
	if ((src[0] != 0xa8 && src[0] != 0x24) || src[1] != 0x20 ||
	    (src[2] & 0xfe) != 0x74 || src[3] != 0x100 - size - 4)
		return;
	mask = (src[2] & 1) << 5;
	elapsed = gdc_vsync_cycles(port, mask, 12 + 3 + 7);
	if (elapsed) {
		/* Flags still matter if the next IN runs out of clocks.
		 * Its read will replace AL, including horizontal sync. */
		CPU_WORKCLOCK(elapsed);
		BYTE_AND(mask, 0x20);
	}
}

/* The table selects handlers only. Decode each instruction from
 * live bytes, even when the previous instruction wrote to code.
 * A zero entry keeps the original handler. */
enum { PAIR_OTHER, PAIR_BINARY, PAIR_IN, PAIR_TEST, PAIR_JUMP, PAIR_INCDEC,
       PAIR_IMM, PAIR_ACC, PAIR_SHIFT, PAIR_STRING, PAIR_STACK,
       PAIR_MOVE_IMM, PAIR_REL8, PAIR_PREFIX, PAIR_MASK };
static const UINT8 ia32_pairs[256] = {
#define PAIR_FOUR(base) \
	[base] = PAIR_BINARY, [base+1] = PAIR_BINARY, [base+2] = PAIR_BINARY, [base+3] = PAIR_BINARY
	PAIR_FOUR(0x00), PAIR_FOUR(0x08), PAIR_FOUR(0x10), PAIR_FOUR(0x18),
	PAIR_FOUR(0x20), PAIR_FOUR(0x28), PAIR_FOUR(0x30), PAIR_FOUR(0x38),
	PAIR_FOUR(0x88), [0x84] = PAIR_BINARY, [0x85] = PAIR_BINARY,
	[0xa8] = PAIR_TEST, [0xe4] = PAIR_IN, [0xec] = PAIR_IN,
	[0x74] = PAIR_JUMP, [0x75] = PAIR_JUMP, [0xe2] = PAIR_JUMP,
#define STEP_FOUR(base) \
	[base] = PAIR_INCDEC, [base+1] = PAIR_INCDEC, [base+2] = PAIR_INCDEC, [base+3] = PAIR_INCDEC
	STEP_FOUR(0x40), STEP_FOUR(0x44), STEP_FOUR(0x48), STEP_FOUR(0x4c),
#undef STEP_FOUR
	[0x80] = PAIR_IMM, [0x81] = PAIR_IMM, [0x83] = PAIR_IMM,
	[0xa9] = PAIR_IMM,
	[0xf6] = PAIR_MASK, [0xf7] = PAIR_MASK,
	[0x26] = PAIR_PREFIX, [0x2e] = PAIR_PREFIX, [0x36] = PAIR_PREFIX, [0x3e] = PAIR_PREFIX,
	[0x64] = PAIR_PREFIX, [0x65] = PAIR_PREFIX, [0x66] = PAIR_PREFIX, [0x67] = PAIR_PREFIX,
	[0xc0] = PAIR_SHIFT, [0xc1] = PAIR_SHIFT, [0xd0] = PAIR_SHIFT, [0xd1] = PAIR_SHIFT,
	[0x04] = PAIR_ACC, [0x05] = PAIR_ACC,
	[0x0c] = PAIR_ACC, [0x0d] = PAIR_ACC,
	[0x14] = PAIR_ACC, [0x15] = PAIR_ACC,
	[0x1c] = PAIR_ACC, [0x1d] = PAIR_ACC,
	[0x24] = PAIR_ACC, [0x25] = PAIR_ACC,
	[0x2c] = PAIR_ACC, [0x2d] = PAIR_ACC,
	[0x34] = PAIR_ACC, [0x35] = PAIR_ACC,
	[0x3c] = PAIR_ACC, [0x3d] = PAIR_ACC,
	[0xaa] = PAIR_STRING, [0xab] = PAIR_STRING, [0xae] = PAIR_STRING, [0xaf] = PAIR_STRING,
	[0x50] = PAIR_STACK, [0x51] = PAIR_STACK, [0x52] = PAIR_STACK, [0x53] = PAIR_STACK,
	[0x54] = PAIR_STACK, [0x55] = PAIR_STACK, [0x56] = PAIR_STACK, [0x57] = PAIR_STACK,
	[0x58] = PAIR_STACK, [0x59] = PAIR_STACK, [0x5a] = PAIR_STACK, [0x5b] = PAIR_STACK,
	[0x5d] = PAIR_STACK, [0x5e] = PAIR_STACK, [0x5f] = PAIR_STACK, [0x06] = PAIR_STACK,
	[0x0e] = PAIR_STACK, [0x16] = PAIR_STACK, [0x1e] = PAIR_STACK, [0xe8] = PAIR_STACK,
	[0xc2] = PAIR_STACK, [0xc3] = PAIR_STACK,
	[0xb0] = PAIR_MOVE_IMM, [0xb1] = PAIR_MOVE_IMM, [0xb2] = PAIR_MOVE_IMM, [0xb3] = PAIR_MOVE_IMM,
	[0xb4] = PAIR_MOVE_IMM, [0xb5] = PAIR_MOVE_IMM, [0xb6] = PAIR_MOVE_IMM, [0xb7] = PAIR_MOVE_IMM,
	[0xb8] = PAIR_MOVE_IMM, [0xb9] = PAIR_MOVE_IMM, [0xba] = PAIR_MOVE_IMM, [0xbb] = PAIR_MOVE_IMM,
	[0xbc] = PAIR_MOVE_IMM, [0xbd] = PAIR_MOVE_IMM, [0xbe] = PAIR_MOVE_IMM, [0xbf] = PAIR_MOVE_IMM,
	[0x72] = PAIR_REL8, [0x73] = PAIR_REL8, [0xeb] = PAIR_REL8,
#undef PAIR_FOUR
};

/* Keep arith.mcr's flag rules. Read both operands before any write
 * back, including aliases such as AH/AL. */
static inline __attribute__((always_inline)) void binary_value(UINT op, UINT8 *out, UINT32 src)
{
	UINT32 dst, res;
	if (!(op & 1)) {
		dst = *out;
		switch (op & 0xfc) {
		case 0x00: BYTE_ADD(res, dst, src); break;
		case 0x08: BYTE_OR(dst, src); res = dst; break;
		case 0x10: BYTE_ADC(res, dst, src); break;
		case 0x18: BYTE_SBB(res, dst, src); break;
		case 0x20: BYTE_AND(dst, src); res = dst; break;
		case 0x28: BYTE_SUB(res, dst, src); break;
		case 0x30: BYTE_XOR(dst, src); res = dst; break;
		case 0x84: BYTE_AND(dst, src); return; /* TEST */
		case 0x88: res = src; break; /* MOV */
		default:   BYTE_SUB(res, dst, src); return; /* CMP */
		}
		*out = (UINT8)res;
	} else if (CPU_INST_OP32) {
		dst = LOADINTELDWORD(out);
		switch (op & 0xfc) {
		case 0x00: DWORD_ADD(res, dst, src); break;
		case 0x08: DWORD_OR(dst, src); res = dst; break;
		case 0x10: DWORD_ADC(res, dst, src); break;
		case 0x18: DWORD_SBB(res, dst, src); break;
		case 0x20: DWORD_AND(dst, src); res = dst; break;
		case 0x28: DWORD_SUB(res, dst, src); break;
		case 0x30: DWORD_XOR(dst, src); res = dst; break;
		case 0x84: DWORD_AND(dst, src); return; /* TEST */
		case 0x88: res = src; break; /* MOV */
		default:   DWORD_SUB(res, dst, src); return; /* CMP */
		}
		STOREINTELDWORD(out, res);
	} else {
		dst = LOADINTELWORD(out);
		switch (op & 0xfc) {
		case 0x00: WORD_ADD(res, dst, src); break;
		case 0x08: WORD_OR(dst, src); res = dst; break;
		case 0x10: WORD_ADC(res, dst, src); break;
		case 0x18: WORD_SBB(res, dst, src); break;
		case 0x20: WORD_AND(dst, src); res = dst; break;
		case 0x28: WORD_SUB(res, dst, src); break;
		case 0x30: WORD_XOR(dst, src); res = dst; break;
		case 0x84: WORD_AND(dst, src); return; /* TEST */
		case 0x88: res = src; break; /* MOV */
		default:   WORD_SUB(res, dst, src); return; /* CMP */
		}
		STOREINTELWORD(out, (UINT16)res);
	}
}
/* reg8_b20 maps the low three bits to AL..BL and AH..BH. */
static inline UINT8 *binary_register(UINT op, UINT i)
{
	if (!(op & 1)) return reg8_b20[i];
	return (UINT8 *)&CPU_REGS_DWORD(i);
}

static inline UINT32 binary_source(UINT op, UINT i)
{
	if (!(op & 1)) return *reg8_b20[i];
	return CPU_INST_OP32 ? CPU_REGS_DWORD(i) : CPU_REGS_WORD(i);
}

static inline __attribute__((always_inline)) void register_value(UINT op, UINT di, UINT32 src)
{
	binary_value(op, binary_register(op, di), src);
}

static inline void register_binary(UINT op, UINT modrm)
{
	UINT di = modrm & 7, si = (modrm >> 3) & 7;
	UINT32 src;
	if (op & 2) {
		di = (modrm >> 3) & 7;
		si = modrm & 7;
	}
	src = binary_source(op, si);
	CPU_WORKCLOCK(2);
	register_value(op, di, src);
}

/* Decode an ordinary memory operand from the same validated code
 * span. Return without changing guest state on any slow path, so the
 * normal handler still performs all fetches in order and can fault. */
static inline __attribute__((always_inline)) int
memory_binary(UINT op, UINT modrm, const UINT8 *src, UINT *segment)
{
	UINT size = 2, base = modrm & 7, mode = modrm >> 6;
	UINT reg = (modrm >> 3) & 7, seg = DS_FIX;
	UINT width = !(op & 1) ? 1 : CPU_INST_OP32 ? 4 : 2;
	UINT mov = (op & 0xfc) == 0x88, cmp = (op & 0xfc) == 0x38;
	UINT write = !(op & 2) && !cmp && (op & 0xfc) != 0x84;
	UINT32 offset = 0, linear;
	UINT8 *p;

	if (__builtin_expect(!CPU_INST_AS32, 1)) {
		/* BX+SI, BX+DI, BP+SI, BP+DI, SI, DI, BP/disp16, BX. */
		static const UINT8 bases[] = {3, 3, 5, 5, 6, 7, 5, 3};
		if (base == 6 && !mode) mode = 2;
		else {
			offset = CPU_REGS_WORD(bases[base]);
			if (bases[base] == 5) seg = SS_FIX;
			if (base < 4) offset += CPU_REGS_WORD(6 + (base & 1));
		}
		if (mode == 1) {
			offset += __CBW(src[2]);
			size++;
		} else if (mode) {
			offset += LOADINTELWORD(src + 2);
			size += 2;
		}
		offset &= 0xffff;
	} else {
		if (base == 4) {
			UINT sib = src[size++], index = (sib >> 3) & 7;
			base = sib & 7;
			if (index != 4) offset = CPU_REGS_DWORD(index) << (sib >> 6);
		}
		if (!mode && base == 5) mode = 2; /* disp32, no base */
		else {
			offset += CPU_REGS_DWORD(base);
			if (base == 4 || base == 5) seg = SS_FIX;
		}
		if (mode == 1) {
			offset += __CBD(src[size]);
			size++;
		} else if (mode) {
			offset += LOADINTELDWORD(src + size);
			size += 4;
		}
	}

	linear = CPU_STAT_SREGBASE(seg) + offset;
	/* Match cpu_mem.mcr's access class, including write permission
	 * for RMW. Only a valid whole segment and a single ordinary RAM
	 * page can avoid the slow path. cpu_rep_page never walks a page
	 * table or sets A/D bits. Keep the 0457h byte guard on aliases. */
	if (__builtin_expect(CPU_STAT_PM, 0)) {
		UINT required = CPU_DESC_FLAG_WHOLEADR |
		    (write ? CPU_DESC_FLAG_WRITABLE : CPU_DESC_FLAG_READABLE);
		if (!SEG_IS_VALID(&CPU_STAT_SREG(seg)) ||
		    (CPU_STAT_SREG(seg).flag & required) != required ||
		    (linear & CPU_PAGE_MASK) > CPU_PAGE_SIZE - width ||
		    (write && width == 1 && (linear & CPU_PAGE_MASK) == 0x457))
			return 0;
		p = cpu_rep_page(linear, write);
		if (!p) return 0;
	} else {
		if (linear > CPU_MEMWRITEMAX - width) {
#if defined(NP2_MEMORY_ASM)
			return 0;
#else
			extern UINT8 * MEMCALL memp_live_operand(UINT32 addr, UINT width, int write, int rmw);
			p = memp_live_operand(linear, width, write, write && !mov);
			if (!p) return 0;
#endif
		} else {
			if (write && width == 1 && linear == 0x457) return 0;
			p = mem + linear;
		}
	}
	*segment = seg;
	CPU_WORKCLOCK((mov ? (write ? 3 : 5) : cmp ? 5 : 7));
	if (mov) {
		UINT8 *r = binary_register(op, reg);
		UINT8 *out = write ? p : r;
		UINT8 *in = write ? r : p;
		if (width == 2) {
			memcpy(out, in, 2);
		} else if (width == 4) {
			memcpy(out, in, 4);
		} else *out = *in;
		return size;
	}
	UINT8 *out = p;
	UINT32 value;
	if (op & 2) {
		out = binary_register(op, reg);
		value = width == 1 ? *p : width == 2 ? LOADINTELWORD(p) : LOADINTELDWORD(p);
	} else {
		value = binary_source(op, reg);
	}
	binary_value(op, out, value);
	return size;
}

UINT32 MEMCALL mem_string_loop(UINT32 pc, UINT32 addr, UINT32 n,
                               UINT width, UINT32 value, BOOL scan);

static __attribute__((noinline)) void
string_loop(UINT op, UINT32 pc)
{
	UINT width = op & 1 ? (CPU_INST_OP32 ? 4 : 2) : 1;
	UINT32 di = CPU_INST_AS32 ? CPU_EDI : CPU_DI;
	UINT32 count = CPU_INST_AS32 ? CPU_ECX : CPU_CX;
	UINT32 mask = CPU_INST_AS32 ? 0xffffffffU : 0xffff;
	UINT32 n = (mask - di) / width;

	if (CPU_STAT_PM || CPU_TRAP || count < 16) return;
	if (n >= count) n = count - 1;
	n = mem_string_loop(pc, ES_BASE + di, n, width, CPU_EAX, op & 4);
	if (CPU_INST_AS32) {
		CPU_EDI += n * width;
		CPU_ECX -= n;
	} else {
		CPU_DI += n * width;
		CPU_CX -= n;
	}
}

/* Ordinary real-mode stack. Do not commit SP, a return address or
 * call/return rollback state until every byte and target is safe.
 * POP SP/ESP and unreadable, protected or device-backed stacks keep
 * the original handlers. */
static inline __attribute__((always_inline)) int
stack_step(UINT op, const UINT8 *src, UINT32 ip, UINT32 mask, UINT32 *target)
{
	UINT width = CPU_INST_OP32 ? 4 : 2;
	UINT32 sp = CPU_STAT_SS32 ? CPU_ESP : CPU_SP;
	UINT32 addr, value, next = (ip + 1) & mask;
	int pop = (op & 0xf8) == 0x58, ret = (op & 0xfe) == 0xc2;

	if (CPU_STAT_PM) return 0;
	if (!pop && !ret) {
		sp -= width;
		if (!CPU_STAT_SS32) sp &= 0xffff;
	}
	addr = SS_BASE + sp;
	if (addr > CPU_MEMWRITEMAX - width) return 0;
	if (pop || ret) {
		value = width == 2 ? LOADINTELWORD(mem + addr) : LOADINTELDWORD(mem + addr);
		sp += width;
		if (ret) {
			if (value > CPU_STAT_CS_LIMIT) return 0;
			CPU_SET_PREV_ESP();
			if (op == 0xc2) sp += LOADINTELWORD(src + 1);
			next = value;
			CPU_WORKCLOCK(11);
			CPU_CLEAR_PREV_ESP();
		} else {
			if (width == 2) CPU_REGS_WORD(op & 7) = (UINT16)value;
			else CPU_REGS_DWORD(op & 7) = value;
			CPU_WORKCLOCK(5);
		}
	} else {
		if (op == 0xe8) {
			value = (next + width) & mask;
			next = width == 2 ? (value + LOADINTELWORD(src + 1)) & 0xffff :
			                    value + LOADINTELDWORD(src + 1);
			if (next > CPU_STAT_CS_LIMIT) return 0;
			CPU_SET_PREV_ESP();
			CPU_WORKCLOCK(7);
			CPU_CLEAR_PREV_ESP();
		} else {
			value = op < 0x40 ? CPU_REGS_SREG(op >> 3) : CPU_REGS_DWORD(op & 7);
			CPU_WORKCLOCK(3);
		}
		if (width == 2) {
			STOREINTELWORD(mem + addr, (UINT16)value);
		} else {
			STOREINTELDWORD(mem + addr, value);
		}
	}
	if (CPU_STAT_SS32) CPU_ESP = sp;
	else CPU_SP = (UINT16)sp;
	*target = next;
	return 1;
}

#endif

void
exec_allstep(void)
{
	int prefix;
	UINT32 op;
	UINT8 info;
	void (*func)(void);
	
	do {

		CPU_PREV_EIP = CPU_EIP;
		if (CPU_EFLAG & RF_FLAG) CPU_EFLAG &= ~RF_FLAG;
		CPU_STATSAVE.cpu_inst = CPU_STATSAVE.cpu_inst_default;

#if defined(ENABLE_TRAP)
		steptrap(CPU_CS, CPU_EIP);
#endif

#if defined(IA32_INSTRUCTION_TRACE)
		ctx[ctx_index].regs = CPU_STATSAVE.cpu_regs;
		if (cpu_inst_trace) {
			disasm_context_t *d = &ctx[ctx_index].disasm;
			UINT32 eip = CPU_EIP;
			int rv;

			rv = disasm(&eip, d);
			if (rv == 0) {
				char buf[256];
				char tmp[32];
				int len = d->nopbytes > 8 ? 8 : d->nopbytes;
				int i;

				buf[0] = '\0';
				for (i = 0; i < len; i++) {
					snprintf(tmp, sizeof(tmp), "%02x ", d->opbyte[i]);
					milstr_ncat(buf, tmp, sizeof(buf));
				}
				for (; i < 8; i++) {
					milstr_ncat(buf, "   ", sizeof(buf));
				}
				VERBOSE(("%04x:%08x: %s%s", CPU_CS, CPU_EIP, buf, d->str));

				buf[0] = '\0';
				for (; i < d->nopbytes; i++) {
					snprintf(tmp, sizeof(tmp), "%02x ", d->opbyte[i]);
					milstr_ncat(buf, tmp, sizeof(buf));
					if ((i % 8) == 7) {
						VERBOSE(("             : %s", buf));
						buf[0] = '\0';
					}
				}
				if ((i % 8) != 0) {
					VERBOSE(("             : %s", buf));
				}
			}
		}
		ctx[ctx_index].opbytes = 0;
#endif

		for (prefix = 0; prefix < MAX_PREFIX; prefix++)
		{
#if defined(USE_CPU_MODRMPREFETCH)
			if ((CPU_EIP + 1) & CPU_PAGE_MASK)
			{
				op = cpu_opcodefetch(CPU_EIP);
#if defined(USE_CPU_EIPMASK)
				CPU_EIP = (CPU_EIP + 1) & CPU_EIPMASK;
#else
				if (CPU_STATSAVE.cpu_inst_default.op_32)
				{
					CPU_EIP = (CPU_EIP + 1);
				}
				else
				{
					CPU_EIP = (CPU_EIP + 1) & 0xffff;
				}
#endif
			}
			else
#endif
			{
#if defined(IA32_CODE_PAIR)
				/* Only ordinary RAM, an existing code-TLB hit or a
				 * verified upper-memory slot. Never retain instruction
				 * contents. Leave the page on any unhandled operation. */
				UINT32 ip = CPU_EIP, addr = CS_BASE + ip;
				UINT32 mask = CPU_STATSAVE.cpu_inst_default.op_32 ? 0xffffffffU : 0xffff;
				UINT32 limit = CPU_STAT_PM && CPU_STAT_CS_LIMIT < mask ?
				               CPU_STAT_CS_LIMIT : mask;
				const UINT8 *src = NULL;
				if (ip < limit) {
					if (CPU_STAT_PM && CPU_STAT_PAGING)
						src = fetch_page(addr, 2, CPU_PAGE_READ_CODE | CPU_STAT_USER_MODE);
					else
						src = addr < CPU_MEMREADMAX - 1 ? mem + addr : upper_code(addr, 2);
				}
				if (src) {
					/* PREV_EIP already identifies the instruction.
					 * Plain table handlers (including x87) do not need
					 * a page loop. ip < limit guarantees no IP wrap. */
					op = *src;
					if (ia32_pairs[op] == PAIR_OTHER && !insttable_info[op]) {
						CPU_EIP = ip + 1;
						(*insttable_1byte[CPU_INST_OP32][op])();
						goto next_instruction;
					}
					/* The full data span must fit inside this 4 KiB
					 * code mapping and CS. page is relative to CS and
					 * can wrap when its start lies below the segment. */
					UINT32 page = ip - (addr & CPU_PAGE_MASK);
					const UINT8 *host = src - (addr & CPU_PAGE_MASK);
					UINT32 next;
					UINT pair, second, kind;
fast_pair:
					pair = LOADINTELWORD(src);
					second = pair >> 8;
					op = pair & 0xff;
					kind = ia32_pairs[op];
					if (__builtin_expect(kind == PAIR_BINARY, 1)) {
						if (second >= 0xc0) {
							register_binary(op, second);
							next = (ip + 2) & mask;
							goto next_pair;
						}
						/* Up to opcode, ModR/M, SIB and disp32. */
						if (__builtin_expect(limit - ip >= 6 && ip - page <= CPU_PAGE_SIZE - 7, 1)) {
							UINT seg;
							UINT len = memory_binary(op, second, src, &seg);
							if (len) {
								if (__builtin_expect(CPU_REMCLOCK <= 0, 0)) CPU_INST_SEGREG_INDEX = seg;
								next = (ip + len) & mask;
								goto next_pair;
							}
						}
					}
					if (kind == PAIR_INCDEC) {
						UINT reg = op & 7;
						CPU_WORKCLOCK(2);
						if (CPU_INST_OP32) {
							if (op & 8) DWORD_DEC(CPU_REGS_DWORD(reg));
							else DWORD_INC(CPU_REGS_DWORD(reg));
						} else {
							if (op & 8) WORD_DEC(CPU_REGS_WORD(reg));
							else WORD_INC(CPU_REGS_WORD(reg));
						}
						next = (ip + 1) & mask;
						goto next_pair;
					}
					if (kind == PAIR_IMM && (op == 0xa9 || second >= 0xc0)) {
						UINT width = op == 0x80 || op == 0x83 ? 1 : CPU_INST_OP32 ? 4 : 2;
						UINT size = (op == 0xa9 ? 1 : 2) + width;
						if (limit - ip >= size - 1 && ip - page <= CPU_PAGE_SIZE - size) {
							const UINT8 *p = src + size - width;
							UINT32 value = width == 1 ? *p :
							               width == 2 ? LOADINTELWORD(p) : LOADINTELDWORD(p);
							if (op == 0xa9) {
								CPU_WORKCLOCK(3);
								register_value(0x85, 0, value);
							} else {
								if (op == 0x83)
									value = CPU_INST_OP32 ? __CBD(value) : __CBW(value);
								CPU_WORKCLOCK(2);
								register_value((second & 0x38) | (op & 1), second & 7, value);
							}
							next = (ip + size) & mask;
							goto next_pair;
						}
					}
					/* Group 3 maps /0 and /1 to TEST. Only register
					 * forms with the full immediate on this page. */
					if (kind == PAIR_MASK && (second & 0xf0) == 0xc0) {
						UINT width = op == 0xf6 ? 1 : CPU_INST_OP32 ? 4 : 2;
						if (limit - ip > width && ip - page <= CPU_PAGE_SIZE - 2 - width) {
							UINT32 value = width == 1 ? src[2] : width == 2 ?
							               LOADINTELWORD(src + 2) : LOADINTELDWORD(src + 2);
							CPU_WORKCLOCK(2);
							register_value(0x84 | (op & 1), second & 7, value);
							next = (ip + 2 + width) & mask;
							goto next_pair;
						}
					}
					if (kind == PAIR_JUMP) {
						int loop = op == 0xe2;
						int taken = loop ? (CPU_INST_AS32 ? CPU_ECX : CPU_CX) != 1
						                 : !!CC_Z != (op & 1);
						next = (ip + 2) & mask;
						if (taken) {
							UINT32 dst = next + __CBD(second);
							CPU_WORKCLOCK((loop ? 8 : 7));
							if (!CPU_INST_OP32) dst &= 0xffff;
							/* Branch faults precede LOOP's decrement. */
							if (dst > CPU_STAT_CS_LIMIT) {
								if (!prefix) CPU_PREV_EIP = ip;
								CPU_EIP = next;
								EXCEPTION(GP_EXCEPTION, 0);
							}
							next = dst;
						} else {
							CPU_WORKCLOCK((loop ? 4 : 2));
						}
						if (loop) {
							if (CPU_INST_AS32) CPU_ECX--;
							else CPU_CX--;
						}
						goto next_pair;
					}
					if (kind == PAIR_TEST) {
						UINT32 tmp = CPU_AL;
						CPU_WORKCLOCK(3);
						BYTE_AND(tmp, second);
						next = (ip + 2) & mask;
						goto next_pair;
					}
					if (kind == PAIR_PREFIX && prefix + 1 < MAX_PREFIX &&
					    ip + 1 < limit && ip - page < CPU_PAGE_SIZE - 2) {
						if (!prefix) CPU_PREV_EIP = ip;
						if (op == 0x66) CPU_INST_OP32 = !CPU_STATSAVE.cpu_inst_default.op_32;
						else if (op == 0x67) CPU_INST_AS32 = !CPU_STATSAVE.cpu_inst_default.as_32;
						else {
							CPU_INST_SEGUSE = 1;
							CPU_INST_SEGREG_INDEX = op < 0x40 ? ((op >> 3) & 3) : op - 0x60;
						}
						prefix++;
						ip++;
						src++;
						goto fast_pair;
					}
					/* Reuse the register-only Group 2 handlers. */
					if (kind == PAIR_SHIFT && second >= 0xc0) {
						UINT i = (second >> 3) & 7;
						if (op & 0x10) {
							CPU_WORKCLOCK(2);
							if (!(op & 1)) insttable_G2Eb[i](reg8_b20[second]);
							else if (CPU_INST_OP32) insttable_G2Ed[i](CPU_REG32_B20(second));
							else insttable_G2Ew[i](CPU_REG16_B20(second));
							next = (ip + 2) & mask;
							goto next_pair;
						}
						if (limit - ip >= 2 && ip - page <= CPU_PAGE_SIZE - 3) {
							UINT count = src[2];
							CPU_WORKCLOCK(5 + (count & 31));
							if (!(op & 1)) insttable_G2EbCL[i](reg8_b20[second], count);
							else if (CPU_INST_OP32) insttable_G2EdCL[i](CPU_REG32_B20(second), count);
							else insttable_G2EwCL[i](CPU_REG16_B20(second), count);
							next = (ip + 3) & mask;
							goto next_pair;
						}
					}
					/* Immediate accumulator forms take two clocks,
					 * except for OR, AND and XOR which take three. */
					if (kind == PAIR_ACC) {
						UINT width = !(op & 1) ? 1 : CPU_INST_OP32 ? 4 : 2;
						if (limit - ip >= width && ip - page < CPU_PAGE_SIZE - width) {
							UINT32 value = width == 1 ? second : width == 2 ?
							               LOADINTELWORD(src + 1) : LOADINTELDWORD(src + 1);
							UINT group = op & 0x38;
							CPU_WORKCLOCK((group == 8 || group == 0x20 || group == 0x30 ? 3 : 2));
							register_value(op & ~4, 0, value);
							next = (ip + 1 + width) & mask;
							goto next_pair;
						}
					}
					if (kind == PAIR_STACK && limit - ip >= 4 && ip - page <= CPU_PAGE_SIZE - 5 &&
					    stack_step(op, src, ip, mask, &next))
						goto next_pair;
					if (kind == PAIR_MOVE_IMM) {
						UINT width = (op & 8) ? (CPU_INST_OP32 ? 4 : 2) : 1;
						if (limit - ip >= width && ip - page < CPU_PAGE_SIZE - width) {
							if (width == 1) *binary_register(0, op & 7) = second;
							else if (width == 2) CPU_REGS_WORD(op & 7) = LOADINTELWORD(src + 1);
							else CPU_REGS_DWORD(op & 7) = LOADINTELDWORD(src + 1);
							CPU_WORKCLOCK(2);
							next = (ip + width + 1) & mask;
							goto next_pair;
						}
					}
					if (kind == PAIR_REL8) {
						next = (ip + 2) & mask;
						if (op != 0xeb && !!CC_C == (op & 1)) {
							CPU_WORKCLOCK(2);
							goto next_pair;
						}
						UINT32 dst = next + __CBD(second);
						if (!CPU_INST_OP32) dst &= 0xffff;
						if (dst > CPU_STAT_CS_LIMIT) goto other_pair;
						next = dst;
						CPU_WORKCLOCK(7);
						goto next_pair;
					}
					goto other_pair;

next_pair:
					/* The local IP is authoritative until we have to
					 * publish the exact instruction boundary. A prefix
					 * already saved the start of its instruction. */
					if (__builtin_expect(CPU_REMCLOCK <= 0, 0)) {
						if (!prefix) CPU_PREV_EIP = ip;
						CPU_EIP = next;
						return;
					}
					if (__builtin_expect(next < limit && next - page < CPU_PAGE_SIZE - 1, 1)) {
						if (prefix) {
							prefix = 0;
							CPU_STATSAVE.cpu_inst = CPU_STATSAVE.cpu_inst_default;
						}
						ip = next;
						src = host + (next - page);
						goto fast_pair;
					}
					CPU_EIP = next;
					goto next_instruction;

other_pair:
					if (!prefix) CPU_PREV_EIP = ip;
					CPU_EIP = ip;
					if (kind == PAIR_STRING && !prefix && CPU_REMCLOCK > 88 &&
					    /* JMPSHORT checks its target even in real mode. */
					    ip <= CPU_STAT_CS_LIMIT && limit - ip >= 2 &&
					    second == (op & 4 ? 0xe1 : 0xe2) &&
					    ip - page <= CPU_PAGE_SIZE - 3 && src[2] == 0xfd)
						string_loop(op, CS_BASE + ip);
					if (kind == PAIR_IN) {
						UINT size = op == 0xe4 ? 2 : 1;
						UINT port = op == 0xe4 ? second : CPU_DX;
						if (!prefix && CPU_REMCLOCK > 22 && (port == 0xa0 || port == 0x60))
							poll_vsync(port, size, ip, CS_BASE + ip, src);
						CPU_WORKCLOCK(12);
						_ADD_EIP(size);
						CPU_AL = cpu_in(port);
						goto next_instruction;
					}
					_ADD_EIP(1);
					if (!insttable_info[op]) {
						(*insttable_1byte[CPU_INST_OP32][op])();
						goto next_instruction;
					}
				} else
#endif
				{
					GET_PCBYTE(op);
				}
			}
#if defined(IA32_INSTRUCTION_TRACE)
			ctx[ctx_index].op[prefix] = op;
			ctx[ctx_index].opbytes++;
#endif

			/* prefix */
			/* Keep the flags of the final opcode for string dispatch. */
			info = insttable_info[op];
			if (info & INST_PREFIX)
			{
#if defined(USE_CPU_INLINEINST)
				// インライン命令群　関数テーブルよりも呼び出しが高速だが、多く置きすぎるとifが増えて逆に遅くなる。なので呼び出し頻度が高い物を優先して配置
				if (!(op & 0x26)) {
					(*insttable_1byte[0][op])();
					continue;
				}
				else {
					if (op == 0x66)
					{
						CPU_INST_OP32 = !CPU_STATSAVE.cpu_inst_default.op_32;
						continue;
					}
					else if (op == 0x26)
					{
						CPU_INST_SEGUSE = 1;
						CPU_INST_SEGREG_INDEX = CPU_ES_INDEX;
						continue;
					}
					else if (op == 0x67)
					{
						CPU_INST_AS32 = !CPU_STATSAVE.cpu_inst_default.as_32;
						continue;
					}
					else if (op == 0x2E)
					{
						CPU_INST_SEGUSE = 1;
						CPU_INST_SEGREG_INDEX = CPU_CS_INDEX;
						continue;
					}
					//else if (op == 0xF3)
					//{
					//	CPU_INST_REPUSE = 0xf3;
					//	continue;
					//}
					else
					{
						(*insttable_1byte[0][op])();
						continue;
					}
				}
#else

				(*insttable_1byte[0][op])();
				continue;
#endif
			}
			break;
		}
		if (prefix == MAX_PREFIX) {
			EXCEPTION(UD_EXCEPTION, 0);
		}

#if defined(IA32_INSTRUCTION_TRACE)
		if (op == 0x0f) {
			BYTE op2;
			op2 = cpu_codefetch(CPU_EIP);
			ctx[ctx_index].op[prefix + 1] = op2;
			ctx[ctx_index].opbytes++;
		}
		ctx_index = (ctx_index + 1) % NELEMENTS(ctx);
#endif
	
		/* normal / rep, but not use */
#if defined(USE_CPU_INLINEINST)
		if (CPU_INST_OP32)
		{
			// インライン命令群　関数テーブルよりも呼び出しが高速だが、多く置きすぎるとifが増えて逆に遅くなる。なので呼び出し頻度が高い物を優先して配置
			if (op == 0x8b)
			{
				UINT32* out;
				UINT32 op2, src;

				PREPART_REG32_EA(op2, src, out, 2, 5);
				*out = src;
				continue;
			}
			else if (op == 0x0f)
			{
				UINT8 repuse = CPU_INST_REPUSE;

				GET_MODRM_PCBYTE(op);
#ifdef USE_SSE
				if (insttable_2byte660F_32[op] && CPU_INST_OP32 == !CPU_STATSAVE.cpu_inst_default.op_32)
				{
					(*insttable_2byte660F_32[op])();
				}
				else if (insttable_2byteF20F_32[op] && repuse == 0xf2)
				{
					(*insttable_2byteF20F_32[op])();
				}
				else if (insttable_2byteF30F_32[op] && repuse == 0xf3)
				{
					(*insttable_2byteF30F_32[op])();
				}
				else
				{
					(*insttable_2byte[1][op])();
				}
#else
				(*insttable_2byte[1][op])();
#endif
				continue;
			}
			else if (op == 0x74)
			{
				if (CC_NZ)
				{
					JMPNOP(2, 1);
				}
				else
				{
					JMPSHORT(7);
				}
				continue;
			}
		}
#endif
		if (!(info & INST_STRING) || !CPU_INST_REPUSE) {
#if defined(DEBUG)
			cpu_debug_rep_cont = 0;
#endif
			/* JZ/JNZ use the same condition and clock macros as
			 * ctrl_trans.c, without an indirect dispatch. */
			if ((op & 0xfe) == 0x74) {
				if (!!CC_Z == (op & 1)) {
					JMPNOP(2, 1);
				} else {
					JMPSHORT(7);
				}
				continue;
			}
			(*insttable_1byte[CPU_INST_OP32][op])();
			continue;
		}

		/* rep */
		CPU_WORKCLOCK(5);
#if defined(DEBUG)
		if (!cpu_debug_rep_cont) {
			cpu_debug_rep_cont = 1;
			cpu_debug_rep_regs = CPU_STATSAVE.cpu_regs;
		}
#endif
		func = insttable_1byte[CPU_INST_OP32][op];
		if ((op == 0xae || (op & 0xfe) == 0xa6) && rep_compare(op, func))
			continue;
		if (!CPU_INST_AS32) {
			if (CPU_CX != 0) {
				if(CPU_CX==1){
					(*func)();
					--CPU_CX;
				}else{
					if (!(info & REP_CHECKZF)) {
						if(insttable_1byte_repfunc[CPU_INST_OP32][op]){
							(*insttable_1byte_repfunc[CPU_INST_OP32][op])(0);
						}else{
							/* rep */
							for (;;) {
								(*func)();
								if (--CPU_CX == 0) {
#if defined(DEBUG)
									cpu_debug_rep_cont = 0;
#endif
									break;
								}
								if (CPU_REMCLOCK <= 0) {
									CPU_EIP = CPU_PREV_EIP;
									break;
								}
							}
						}
					} else if (CPU_INST_REPUSE != 0xf2) {
						if(insttable_1byte_repfunc[CPU_INST_OP32][op]){
							(*insttable_1byte_repfunc[CPU_INST_OP32][op])(1);
						}else{
							/* repe */
							for (;;) {
								(*func)();
								if (--CPU_CX == 0 || CC_NZ) {
#if defined(DEBUG)
									cpu_debug_rep_cont = 0;
#endif
									break;
								}
								if (CPU_REMCLOCK <= 0) {
									CPU_EIP = CPU_PREV_EIP;
									break;
								}
							}
						}
					} else {
						if(insttable_1byte_repfunc[CPU_INST_OP32][op]){
							(*insttable_1byte_repfunc[CPU_INST_OP32][op])(2);
						}else{
							/* repne */
							for (;;) {
								(*func)();
								if (--CPU_CX == 0 || CC_Z) {
#if defined(DEBUG)
									cpu_debug_rep_cont = 0;
#endif
									break;
								}
								if (CPU_REMCLOCK <= 0) {
									CPU_EIP = CPU_PREV_EIP;
									break;
								}
							}
						}
					}
				}
				np2a_finish_rep();
			}
		} else {
			if (CPU_ECX != 0) {
				if(CPU_ECX==1){
					(*func)();
					--CPU_ECX;
				}else{
					if (!(info & REP_CHECKZF)) {
						if(insttable_1byte_repfunc[CPU_INST_OP32][op]){
							(*insttable_1byte_repfunc[CPU_INST_OP32][op])(0);
						}else{
							/* rep */
							for (;;) {
								(*func)();
								if (--CPU_ECX == 0) {
#if defined(DEBUG)
									cpu_debug_rep_cont = 0;
#endif
									break;
								}
								if (CPU_REMCLOCK <= 0) {
									CPU_EIP = CPU_PREV_EIP;
									break;
								}
							}
						}
					} else if (CPU_INST_REPUSE != 0xf2) {
						if(insttable_1byte_repfunc[CPU_INST_OP32][op]){
							(*insttable_1byte_repfunc[CPU_INST_OP32][op])(1);
						}else{
							/* repe */
							for (;;) {
								(*func)();
								if (--CPU_ECX == 0 || CC_NZ) {
#if defined(DEBUG)
									cpu_debug_rep_cont = 0;
#endif
									break;
								}
								if (CPU_REMCLOCK <= 0) {
									CPU_EIP = CPU_PREV_EIP;
									break;
								}
							}
						}
					} else {
						if(insttable_1byte_repfunc[CPU_INST_OP32][op]){
							(*insttable_1byte_repfunc[CPU_INST_OP32][op])(2);
						}else{
							/* repne */
							for (;;) {
								(*func)();
								if (--CPU_ECX == 0 || CC_Z) {
#if defined(DEBUG)
									cpu_debug_rep_cont = 0;
#endif
									break;
								}
								if (CPU_REMCLOCK <= 0) {
									CPU_EIP = CPU_PREV_EIP;
									break;
								}
							}
						}
					}
				}
				np2a_finish_rep();
			}
		}
#if defined(IA32_CODE_PAIR)
next_instruction:
		;
#endif
	} while (CPU_REMCLOCK > 0);
}
