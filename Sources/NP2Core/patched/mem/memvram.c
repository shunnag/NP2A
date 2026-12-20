#include	<compiler.h>
#include	<cpucore.h>
#include	<pccore.h>
#include	<io/iocore.h>
#include	<mem/memvram.h>
#include	<vram/vram.h>


/* MOVS/STOS in the C interpreters. A zero return leaves all state
 * unchanged. CPU code checks address size, direction and descriptors,
 * and owns the instruction pointer and the string registers. */
#if defined(NP2_MEMORY_ASM)
#define memp_rep_window(addr, write) FALSE
#else
BOOL MEMCALL memp_rep_window(UINT32 addr, BOOL write);
#endif

static void rep_fill(UINT8 *dst, UINT32 bytes, UINT width, UINT32 value) {
	if (width == 1) {
		memset(dst, (UINT8)value, bytes);
		return;
	}
#if defined(__APPLE__) && defined(BYTESEX_LITTLE)
	/* The pattern starts at dst even for an unaligned guest address. */
	if (width == 2) value = (UINT16)value * 0x10001U;
	memset_pattern4(dst, &value, bytes);
#else
	UINT32 i;
	for (i = 0; i < bytes; i += width) {
		if (width == 2) {
			STOREINTELWORD(dst + i, (UINT16)value);
		} else {
			STOREINTELDWORD(dst + i, value);
		}
	}
#endif
}

#if defined(__aarch64__) && defined(__clang__) && defined(BYTESEX_LITTLE)
/* Unprefixed STOS / LOOP and SCAS / LOOPE. Both interpreters charge
 * three or seven clocks for the string instruction and eight for the
 * taken loop. Only complete non-final iterations in forward, ordinary
 * RAM can be coalesced. The caller bounds n by CX and the index size. */
UINT32 MEMCALL mem_string_loop(UINT32 pc, UINT32 addr, UINT32 n,
                               UINT width, UINT32 value, BOOL scan)
{
	UINT cycles = (scan ? 7 : 3) + 8;
	UINT32 budget, bytes, room;
	if ((CPU_FLAG & D_FLAG) || addr >= I286_MEMWRITEMAX || CPU_REMCLOCK <= 0) return 0;
	budget = ((UINT32)CPU_REMCLOCK - 1) / cycles;
	if (n > budget) n = budget;
	/* Leave a complete element in RAM. Its SCAS will always execute
	 * before a device callback, exception or time slice boundary. */
	room = (I286_MEMWRITEMAX - addr) / width;
	if (n < 8 || room <= 8) return 0;
	if (n >= room) n = room - 1;
	bytes = n * width;
	if (scan) {
		/* Stop before the first chunk that might contain a mismatch.
		 * The deciding comparison sets all the flags normally. */
		UINT32 word = width == 4 ? value : width == 2 ?
		              (UINT16)value * 0x10001U : (UINT8)value * 0x1010101U;
		UINT64 pattern = word | ((UINT64)word << 32);
		UINT32 i = 0;
		while (i <= bytes - 8) {
			UINT64 data;
			memcpy(&data, mem + addr + i, 8);
			if (data != pattern) break;
			i += 8;
		}
		n = i / width;
	} else {
		/* A store may change the next loop or the opcode itself. */
		if (pc < addr + bytes && (pc >= addr || addr - pc < 3)) return 0;
		if (width == 1 && addr <= 0x457 && addr + bytes > 0x457) return 0;
		rep_fill(mem + addr, bytes, width, value);
	}
	CPU_REMCLOCK -= n * cycles;
	return n;
}
#endif

/* A MOVS into its own unread source repeats the first distance
 * bytes in transfer order. Once one whole element fits in that
 * distance, every subsequent byte was written exactly one period
 * earlier. Double the completed portion without overlapping memcpy.
 * The caller has checked that the entire span is ordinary RAM. */
static void rep_repeat(UINT8 *dst, const UINT8 *src, UINT32 bytes,
                       UINT32 period, BOOL reverse) {
	UINT32 n = period;

	if (period == 1) {
		memset(dst, src[reverse ? bytes - 1 : 0], bytes);
		return;
	}
	if (reverse) {
		memcpy(dst + bytes - n, src + bytes - n, n);
	} else {
		memcpy(dst, src, n);
	}
	while (n < bytes) {
		UINT32 chunk = (bytes - n < n) ? bytes - n : n;
		if (reverse) {
			memcpy(dst + bytes - n - chunk, dst + bytes - chunk, chunk);
		} else {
			memcpy(dst + n, dst, chunk);
		}
		n += chunk;
	}
}

/* The scalar GRCG writes apply each tile byte independently to enabled
 * planes. A TDW ignores the CPU data, RMW uses it as a per-bit mask. */
static void rep_grcg(UINT8 *base, const UINT8 *src, UINT32 bytes,
                     UINT width, UINT32 value) {
	static const UINT32 planes[] = { VRAM_B, VRAM_R, VRAM_G, VRAM_E };
	UINT8 pattern[8];
	UINT plane, i;

	if (!src) {
		for (i = 0; i < 8; i++) {
			pattern[i] = (UINT8)(value >> (8 * (i % width)));
		}
	}
	for (plane = 0; plane < 4; plane++) {
		UINT8 *p = base + planes[plane];
		UINT8 tile = grcg.tile[plane].b[0];
		if (grcg.modereg & (1 << plane)) {
			continue;
		}
		if (!(vramop.operate & (1 << VOPBIT_GRCG))) {
			memset(p, tile, bytes);
			continue;
		}
		for (i = 0; i + 8 <= bytes; i += 8) {
			UINT64 old, mask;
			memcpy(&old, p + i, 8);
			memcpy(&mask, src ? src + i : pattern, 8);
			old = (old & ~mask) | ((tile * 0x0101010101010101ULL) & mask);
			memcpy(p + i, &old, 8);
		}
		for (; i < bytes; i++) {
			UINT8 mask = src ? src[i] : pattern[i % 8];
			p[i] = (p[i] & ~mask) | (tile & mask);
		}
	}
}

#if defined(CPUCORE_IA32)
UINT8 * MEMCALL cpu_rep_page(UINT32 addr, int write);

#if defined(NP2A_REP_PAGES)
/* The first mapping is already warm. Extend it only while each 4 KiB
 * translation has the same permissions and the backing RAM continues
 * at exactly the next byte. No page walk or change to A/D bits. */
static UINT32 rep_span(UINT32 addr, int write, const UINT8 *first, UINT32 bytes) {
	UINT32 n = CPU_PAGE_SIZE - (addr & CPU_PAGE_MASK);
	while (n < bytes) {
		if (addr + n < addr ||
		    (uintptr_t)cpu_rep_page(addr + n, write) != (uintptr_t)first + n)
			return n;
		n += CPU_PAGE_SIZE;
	}
	return bytes;
}
#endif
#endif

static inline void rep_mark(UINT8 *flags, UINT32 count, UINT page) {
	UINT64 bits = 0x0101010101010101ULL << page;
	while (count >= 32) {
		UINT64 groups[4];
		memcpy(groups, flags, 32);
		for (int i = 0; i < 4; i++) groups[i] |= bits;
		memcpy(flags, groups, 32);
		count -= 32;
		flags += 32;
	}
	while (count >= 8) {
		UINT64 group;
		memcpy(&group, flags, 8);
		group |= bits;
		memcpy(flags, &group, 8);
		count -= 8;
		flags += 8;
	}
	while (count) {
		*flags++ |= 1 << page;
		count--;
	}
}

/* Skip a proven prefix of ordinary RAM in instruction order. A NULL
 * source means REPNE SCASB. For CMPS an unequal span gives no mismatch
 * position. Retry with smaller spans, leaving the tail to the CPU.
 * After a failed first test, all the remaining halves together
 * cover fewer than n elements. Backward probes stay inside the span. */
UINT32 MEMCALL mem_rep_match(const UINT8 *dst, const UINT8 *src,
                            UINT32 n, UINT width, UINT8 key, BOOL reverse) {
	UINT32 done = 0, step = n;
	if (!src && !reverse) {
		const UINT8 *p = memchr(dst, key, n);
		return p ? (UINT32)(p - dst) : n;
	}
	while (step >= 8) {
		SINT32 off = reverse ? -(SINT32)((done + step - 1) * width)
		                     : (SINT32)(done * width);
		if (src ? !memcmp(dst + off, src + off, step * width)
		        : !memchr(dst + off, key, step)) {
			done += step;
			if (done == n) break;
		}
		step /= 2;
	}
	return done;
}

#if defined(NP2A_EGC_FILL) && defined(CPUCORE_IA32) && !defined(NP2_MEMORY_ASM) && defined(BYTESEX_LITTLE)
#include <mem/memegc.h>
BOOL MEMCALL memp_rep_egc(UINT32 addr);

/* For aligned, unshifted CPU data with one complete 16-bit line per
 * word, egc_writeword returns the shift engine to precisely this state.
 * The last word of each STOS also leaves the same private egc_src and
 * egc_data. Perform the first element on the real latches. Only then
 * repeat the data/dirty effects on distinct words of the same bank. */
static UINT32 rep_egc(UINT32 dst, UINT32 count, UINT width, UINT32 value, BOOL reverse) {
	static const UINT32 planes[] = { VRAM_B, VRAM_R, VRAM_G, VRAM_E };
	UINT32 off = LOW15(dst), room, cycles, budget, bytes, i, plane;
	UINT wait = MEMWAIT_GRCG;
	UINT16 mask;
	UINT8 *base;
	if ((width != 2 && width != 4) || (dst & 1) || wait > 255 ||
	    (egc.ope & 0x1800) || (egc.ope & 0x0300) == 0x0200 ||
	    egc.sft || egc.leng != 15 || egc.remain != 16 || egc.func ||
	    egc.stack || egc.srcbit || egc.dstbit ||
	    egc.inptr != egc.buf || egc.outptr != egc.buf || !memp_rep_egc(dst)) return 0;
	if (off > 0x8000 - width) return 0;
	room = reverse ? off / width + 1 : (0x8000 - off) / width;
	cycles = 3 + wait * (width / 2);
	budget = 1 + ((UINT32)CPU_REMCLOCK - 1) / cycles;
	if (count > room) count = room;
	if (count > budget) count = budget;
	if (count < 4) return 0;

	egc_writeword(dst, (REG16)value);
	if (width == 4) egc_writeword(dst + 2, (REG16)(value >> 16));
	mask = egc.mask2.w;
	bytes = (count - 1) * width;
	off = reverse ? off - bytes : off + width;
	base = mem + off + (gdcs.access ? VRAM_STEP : 0);
	for (i = 0; i < bytes; ++i) vramupdate[off + i] |= gdcs.access ? 2 : 1;
	for (plane = 0; mask && plane < 4; ++plane) {
		UINT8 *out = base + planes[plane];
		if (egc.access & (1 << plane)) continue;
		if (mask == 0xffff) {
			rep_fill(out, bytes, width, value);
		} else {
			UINT32 pattern = width == 2 ? (UINT16)value * 0x10001u : value;
			UINT32 bits = mask * 0x10001u;
			for (i = 0; i + 4 <= bytes; i += 4) {
				UINT32 old;
				memcpy(&old, out + i, 4);
				old = (old & ~bits) | (pattern & bits);
				memcpy(out + i, &old, 4);
			}
			if (i < bytes) {
				UINT16 old;
				memcpy(&old, out + i, 2);
				old = (UINT16)((old & ~mask) | (value & mask));
				memcpy(out + i, &old, 2);
			}
		}
	}
	CPU_REMCLOCK -= count * cycles;
	return count;
}
#endif

/* Bound the transfer before doing any work. The scalar loop tests
 * the clock after each element, so its final element may overrun it. */
UINT32 MEMCALL mem_rep_write(UINT32 dst, UINT32 src, UINT32 count,
                             UINT width, UINT32 value, BOOL move) {
	const UINT8 *source = NULL;
	UINT8 *out;
	UINT32 bytes, budget, period = 0;
	UINT page, offset, wait;
	BOOL reverse = (CPU_FLAG & D_FLAG) != 0;
#if defined(CPUCORE_IA32)
	UINT cycles = move ? 5 : 3;
	/* Without paging, consult the physical map for extended RAM.
	 * Every page in a transfer must be checked separately. */
	BOOL by_page = CPU_STAT_PM && (CPU_STAT_PAGING || dst >= USE_HIMEM ||
	                                (move && src >= USE_HIMEM));
#else
	UINT cycles = move ? 4 : 3;
	const BOOL by_page = FALSE;
#endif
	if (count < 4 || CPU_REMCLOCK <= 0 || (by_page && reverse)) return 0;

	if (!by_page && move && src >= I286_MEMWRITEMAX) {
		if (!memp_rep_window(src, FALSE)) return 0;
		wait = MEMWAIT_VRAM;
		if (wait > 255) return 0;
		cycles += width == 4 ? 2 * wait : wait;
	}
	if (!by_page && dst >= I286_MEMWRITEMAX) {
		if (!memp_rep_window(dst, TRUE)) {
#if defined(NP2A_EGC_FILL) && defined(CPUCORE_IA32) && !defined(NP2_MEMORY_ASM) && defined(BYTESEX_LITTLE)
			if (!move && (vramop.operate & (1 << VOPBIT_EGC)))
				return rep_egc(dst, count, width, value, reverse);
#endif
			return 0;
		}
		if (dst < 0xa2000) {
			wait = MEMWAIT_TRAM;
		} else if (dst < VRAM_B) {
			return 0;
		} else if (vramop.operate & (1 << VOPBIT_VGA)) {
			wait = 0;  /* packed pixels in memvga.c */
		} else {
			wait = (vramop.operate & (2 << VOPBIT_GRCG)) ? MEMWAIT_GRCG : MEMWAIT_VRAM;
		}
		if (wait > 255) return 0;
		/* The 32-bit VRAM handlers issue two word writes. */
		cycles += width == 4 ? 2 * wait : wait;
	}
	budget = 1 + ((UINT32)CPU_REMCLOCK - 1) / cycles;
	if (count > budget) count = budget;
#if defined(CPUCORE_IA32)
	if (by_page) {
#if defined(NP2A_REP_PAGES)
		/* Bound the probes and byte arithmetic even for ECX = -1. */
		if (count > 65536 / width) count = 65536 / width;
#else
		UINT size = CPU_PAGE_SIZE - (dst & CPU_PAGE_MASK);
		if (move && size > CPU_PAGE_SIZE - (src & CPU_PAGE_MASK))
			size = CPU_PAGE_SIZE - (src & CPU_PAGE_MASK);
		if (count > size / width) count = size / width;
#endif
	}
#endif
	if (count < 4 || count > I286_MEMWRITEMAX / width) return 0;
	bytes = count * width;
	if (reverse) {
		/* Rebase descending spans on their lowest byte, without
		 * crossing a window whose waits or mapping may differ. */
		UINT32 back = bytes - width;
		if (dst < back || (dst >= I286_MEMWRITEMAX && LOW15(dst) < back)) return 0;
		dst -= back;
		if (move) {
			if (src < back || (src >= I286_MEMWRITEMAX && LOW15(src) < back)) return 0;
			src -= back;
		}
	}

#if defined(CPUCORE_IA32)
	if (by_page) {
		out = cpu_rep_page(dst, TRUE);
		if (!out) return 0;
		if (move) {
			/* Even disjoint linear pages can alias in host memory.
			 * A forward copy into its source repeats its own data. */
			source = cpu_rep_page(src, FALSE);
			if (!source) return 0;
		}
#if defined(NP2A_REP_PAGES)
		bytes = rep_span(dst, TRUE, out, bytes);
		if (move) bytes = rep_span(src, FALSE, source, bytes);
		/* Never split a word or DWORD. A crossing not covered by
		 * both ranges must return to the ordinary instruction. */
		count = bytes / width;
		if (count < 4) return 0;
		bytes = count * width;
#endif
		if (move) {
			if ((uintptr_t)out > (uintptr_t)source &&
			    (uintptr_t)out - (uintptr_t)source < bytes) {
				period = (UINT32)((uintptr_t)out - (uintptr_t)source);
				if (period < width) return 0;
			}
		}
	} else
#endif
	{
		if (move) {
			if (src < I286_MEMWRITEMAX) {
				if (src > I286_MEMWRITEMAX - bytes) return 0;
				source = mem + src;
			} else {
				if (bytes > 0x8000 - LOW15(src)) return 0;
				source = mem + src + (vramop.operate & 1) * VRAM_STEP;
			}
			/* Both screen operands, if present, have the same page.
			 * Check aliases before changing any dirty flags. */
			if (reverse ? (src > dst && src - dst < bytes)
			            : (dst > src && dst - src < bytes)) {
				if (src >= I286_MEMWRITEMAX || dst >= I286_MEMWRITEMAX) return 0;
				period = reverse ? src - dst : dst - src;
				/* A sub-element overlap must read a whole word
				 * or dword before overwriting any part of it. */
				if (period < width) return 0;
			}
		}
		if (dst < I286_MEMWRITEMAX) {
			if (dst > I286_MEMWRITEMAX - bytes) return 0;
#if defined(CPUCORE_IA32)
			/* memp_write8_fast discards writes to this BIOS work byte. */
			if (width == 1 && dst <= 0x457 && dst + bytes > 0x457) return 0;
#endif
			out = mem + dst;
		} else if (dst < VRAM_B) {
			/* Only character cells. Attribute bytes, switches and font
			 * windows keep their address-specific scalar side effects. */
			if (dst < 0xa0000 || bytes > 0xa2000 - dst) return 0;
			rep_mark(tramupdate + (dst - 0xa0000) / 2, (bytes + (dst & 1) + 1) / 2, 0);
			gdcs.textdisp |= 1;
			out = mem + dst;
		} else {
			offset = LOW15(dst);
			if (bytes > 0x8000 - offset) return 0;
#if defined(CPUCORE_IA32) && defined(SUPPORT_PC9821)
			if (vramop.operate & (1 << VOPBIT_VGA)) {
				UINT bank = vramop.mio1[dst < VRAM_R ? 0 : 2] & 15;
				UINT address = (bank << 15) + offset;
				page = bank >> 3;
				rep_mark(vramupdate + LOW15(address >> 3), (bytes + (address & 7) + 7) / 8, page);
				out = vramex + address;
			} else
#endif
			{
				page = vramop.operate & 1;
				rep_mark(vramupdate + offset, bytes, page);
				if (vramop.operate & (2 << VOPBIT_GRCG)) {
					rep_grcg(mem + page * VRAM_STEP + offset, source, bytes, width, value);
					out = NULL;
				} else {
					out = mem + dst + page * VRAM_STEP;
				}
			}
			gdcs.grphdisp |= 1 << page;
		}
	}

	if (period) {
		rep_repeat(out, source, bytes, period, reverse);
	} else if (out && source) {
		memmove(out, source, bytes);
	} else if (out) {
		rep_fill(out, bytes, width, value);
	}
	CPU_REMCLOCK -= count * cycles;
	return count;
}

// ---- macros

#define	VRAMRD8(p, a) {												\
	CPU_REMCLOCK -= MEMWAIT_VRAM;									\
	return(mem[(a) + ((p) * VRAM_STEP)]);							\
}

#define VRAMRD16(p, a) {											\
	CPU_REMCLOCK -= MEMWAIT_VRAM;									\
	return(LOADINTELWORD(mem + (a) + ((p) * VRAM_STEP)));			\
}

#define VRAMWR8(p, a, v) {											\
	CPU_REMCLOCK -= MEMWAIT_VRAM;									\
	mem[(a) + ((p) * VRAM_STEP)] = (UINT8)(v);						\
	vramupdate[LOW15(a)] |= (1 << (p));								\
	gdcs.grphdisp |= (1 << (p));									\
}

#define VRAMWR16(p, a, v) {											\
	CPU_REMCLOCK -= MEMWAIT_VRAM;									\
	STOREINTELWORD(mem + (a) + ((p) * VRAM_STEP), (v));				\
	vramupdate[LOW15(a)] |= (1 << (p));								\
	vramupdate[LOW15((a) + 1)] |= (1 << (p));						\
	gdcs.grphdisp |= (1 << (p));									\
}


#define RMWWR8(p, a, v) {											\
	REG8	mask;													\
	UINT8	*vram;													\
	CPU_REMCLOCK -= MEMWAIT_GRCG;									\
	mask = ~value;													\
	(a) = LOW15((a));												\
	vramupdate[(a)] |= (1 << (p));									\
	gdcs.grphdisp |= (1 << (p));									\
	vram = mem + (a) + ((p) * VRAM_STEP);							\
	if (!(grcg.modereg & 1)) {										\
		vram[VRAM_B] &= mask;										\
		vram[VRAM_B] |= ((v) & grcg.tile[0].b[0]);					\
	}																\
	if (!(grcg.modereg & 2)) {										\
		vram[VRAM_R] &= mask;										\
		vram[VRAM_R] |= ((v) & grcg.tile[1].b[0]);					\
	}																\
	if (!(grcg.modereg & 4)) {										\
		vram[VRAM_G] &= mask;										\
		vram[VRAM_G] |= ((v) & grcg.tile[2].b[0]);					\
	}																\
	if (!(grcg.modereg & 8)) {										\
		vram[VRAM_E] &= mask;										\
		vram[VRAM_E] |= ((v) & grcg.tile[3].b[0]);					\
	}																\
}

#define RMWWR16(p, a, v) {											\
	UINT8	*vram;													\
	CPU_REMCLOCK -= MEMWAIT_GRCG;									\
	(a) = LOW15((a));												\
	vramupdate[(a) + 0] |= (1 << (p));								\
	vramupdate[(a) + 1] |= (1 << (p));								\
	gdcs.grphdisp |= (1 << (p));									\
	vram = mem + (a) + ((p) * VRAM_STEP);							\
	if (!(grcg.modereg & 1)) {										\
		UINT8 tmp;													\
		tmp = (UINT8)(v);											\
		vram[VRAM_B + 0] &= (~tmp);									\
		vram[VRAM_B + 0] |= (tmp & grcg.tile[0].b[0]);				\
		tmp = (UINT8)((v) >> 8);									\
		vram[VRAM_B + 1] &= (~tmp);									\
		vram[VRAM_B + 1] |= (tmp & grcg.tile[0].b[0]);				\
	}																\
	if (!(grcg.modereg & 2)) {										\
		UINT8 tmp;													\
		tmp = (UINT8)(v);											\
		vram[VRAM_R + 0] &= (~tmp);									\
		vram[VRAM_R + 0] |= (tmp & grcg.tile[1].b[0]);				\
		tmp = (UINT8)((v) >> 8);									\
		vram[VRAM_R + 1] &= (~tmp);									\
		vram[VRAM_R + 1] |= (tmp & grcg.tile[1].b[0]);				\
	}																\
	if (!(grcg.modereg & 4)) {										\
		UINT8 tmp;													\
		tmp = (UINT8)(v);											\
		vram[VRAM_G + 0] &= (~tmp);									\
		vram[VRAM_G + 0] |= (tmp & grcg.tile[2].b[0]);				\
		tmp = (UINT8)((v) >> 8);									\
		vram[VRAM_G + 1] &= (~tmp);									\
		vram[VRAM_G + 1] |= (tmp & grcg.tile[2].b[0]);				\
	}																\
	if (!(grcg.modereg & 8)) {										\
		UINT8 tmp;													\
		tmp = (UINT8)(v);											\
		vram[VRAM_E + 0] &= (~tmp);									\
		vram[VRAM_E + 0] |= (tmp & grcg.tile[3].b[0]);				\
		tmp = (UINT8)((v) >> 8);									\
		vram[VRAM_E + 1] &= (~tmp);									\
		vram[VRAM_E + 1] |= (tmp & grcg.tile[3].b[0]);				\
	}																\
}


#define TDWWR8(p, a, v) {											\
	UINT8	*vram;													\
	CPU_REMCLOCK -= MEMWAIT_GRCG;									\
	(a) = LOW15(a);													\
	vramupdate[(a)] |= (1 << (p));									\
	gdcs.grphdisp |= (1 << (p));									\
	vram = mem + (a) + ((p) * VRAM_STEP);							\
	if (!(grcg.modereg & 1)) {										\
		vram[VRAM_B] = grcg.tile[0].b[0];							\
	}																\
	if (!(grcg.modereg & 2)) {										\
		vram[VRAM_R] = grcg.tile[1].b[0];							\
	}																\
	if (!(grcg.modereg & 4)) {										\
		vram[VRAM_G] = grcg.tile[2].b[0];							\
	}																\
	if (!(grcg.modereg & 8)) {										\
		vram[VRAM_E] = grcg.tile[3].b[0];							\
	}																\
	(void)(v);														\
}

#define TDWWR16(p, a, v) {											\
	UINT8	*vram;													\
	CPU_REMCLOCK -= MEMWAIT_GRCG;									\
	(a) = LOW15(a);													\
	vramupdate[(a) + 0] |= (1 << (p));								\
	vramupdate[(a) + 1] |= (1 << (p));								\
	gdcs.grphdisp |= (1 << (p));									\
	vram = mem + (a) + ((p) * VRAM_STEP);							\
	if (!(grcg.modereg & 1)) {										\
		vram[VRAM_B + 0] = grcg.tile[0].b[0];						\
		vram[VRAM_B + 1] = grcg.tile[0].b[0];						\
	}																\
	if (!(grcg.modereg & 2)) {										\
		vram[VRAM_R + 0] = grcg.tile[1].b[0];						\
		vram[VRAM_R + 1] = grcg.tile[1].b[0];						\
	}																\
	if (!(grcg.modereg & 4)) {										\
		vram[VRAM_G + 0] = grcg.tile[2].b[0];						\
		vram[VRAM_G + 1] = grcg.tile[2].b[0];						\
	}																\
	if (!(grcg.modereg & 8)) {										\
		vram[VRAM_E + 0] = grcg.tile[3].b[0];						\
		vram[VRAM_E + 1] = grcg.tile[3].b[0];						\
	}																\
	(void)(v);														\
}


#define TCRRD8(p, a) {												\
const UINT8	*vram;													\
	REG8	ret;													\
	CPU_REMCLOCK -= MEMWAIT_GRCG;									\
	vram = mem + LOW15(a) + ((p) * VRAM_STEP);						\
	ret = 0;														\
	if (!(grcg.modereg & 1)) {										\
		ret |= vram[VRAM_B] ^ grcg.tile[0].b[0];					\
	}																\
	if (!(grcg.modereg & 2)) {										\
		ret |= vram[VRAM_R] ^ grcg.tile[1].b[0];					\
	}																\
	if (!(grcg.modereg & 4)) {										\
		ret |= vram[VRAM_G] ^ grcg.tile[2].b[0];					\
	}																\
	if (!(grcg.modereg & 8)) {										\
		ret |= vram[VRAM_E] ^ grcg.tile[3].b[0];					\
	}																\
	return(ret ^ 0xff);												\
}

#define TCRRD16(p, a) {												\
const UINT8	*vram;													\
	REG16	ret;													\
	CPU_REMCLOCK -= MEMWAIT_GRCG;									\
	ret = 0;														\
	vram = mem + LOW15(a) + ((p) * VRAM_STEP);						\
	if (!(grcg.modereg & 1)) {										\
		ret |= LOADINTELWORD(vram + VRAM_B) ^ grcg.tile[0].w;		\
	}																\
	if (!(grcg.modereg & 2)) {										\
		ret |= LOADINTELWORD(vram + VRAM_R) ^ grcg.tile[1].w;		\
	}																\
	if (!(grcg.modereg & 4)) {										\
		ret |= LOADINTELWORD(vram + VRAM_G) ^ grcg.tile[2].w;		\
	}																\
	if (!(grcg.modereg & 8)) {										\
		ret |= LOADINTELWORD(vram + VRAM_E) ^ grcg.tile[3].w;		\
	}																\
	return((UINT16)(~ret));											\
}





// ---- functions

REG8 MEMCALL memvram0_rd8(UINT32 address)	VRAMRD8(0, address)
REG8 MEMCALL memvram1_rd8(UINT32 address)	VRAMRD8(1, address)
REG16 MEMCALL memvram0_rd16(UINT32 address)	VRAMRD16(0, address)
REG16 MEMCALL memvram1_rd16(UINT32 address)	VRAMRD16(1, address)
/* The plain VRAM handlers map consecutive bytes. Keep the two word
 * waits and assemble a dword without promoting the high half to int. */
UINT32 MEMCALL memvram0_rd32(UINT32 address){
	CPU_REMCLOCK -= 2 * MEMWAIT_VRAM;
	return LOADINTELDWORD(mem + address);
}
UINT32 MEMCALL memvram1_rd32(UINT32 address){
	CPU_REMCLOCK -= 2 * MEMWAIT_VRAM;
	return LOADINTELDWORD(mem + address + VRAM_STEP);
}
void MEMCALL memvram0_wr8(UINT32 address, REG8 value)
											VRAMWR8(0, address, value)
void MEMCALL memvram1_wr8(UINT32 address, REG8 value)
											VRAMWR8(1, address, value)
void MEMCALL memvram0_wr16(UINT32 address, REG16 value)
											VRAMWR16(0, address, value)
void MEMCALL memvram1_wr16(UINT32 address, REG16 value)
											VRAMWR16(1, address, value)
void MEMCALL memvram0_wr32(UINT32 address, UINT32 value){
	memvram0_wr16(address, (REG16)value);
	memvram0_wr16(address+2, (REG16)(value >> 16));
}
void MEMCALL memvram1_wr32(UINT32 address, UINT32 value){
	memvram1_wr16(address, (REG16)value);
	memvram1_wr16(address+2, (REG16)(value >> 16));
}

REG8 MEMCALL memtcr0_rd8(UINT32 address)	TCRRD8(0, address)
REG8 MEMCALL memtcr1_rd8(UINT32 address)	TCRRD8(1, address)
REG16 MEMCALL memtcr0_rd16(UINT32 address)	TCRRD16(0, address)
REG16 MEMCALL memtcr1_rd16(UINT32 address)	TCRRD16(1, address)
UINT32 MEMCALL memtcr0_rd32(UINT32 address){
	UINT32 r = (UINT32)memtcr0_rd16(address);
	r |= (UINT32)memtcr0_rd16(address+2) << 16;
	return r;
}
UINT32 MEMCALL memtcr1_rd32(UINT32 address){
	UINT32 r = (UINT32)memtcr1_rd16(address);
	r |= (UINT32)memtcr1_rd16(address+2) << 16;
	return r;
}

void MEMCALL memrmw0_wr8(UINT32 address, REG8 value)
											RMWWR8(0, address, value)
void MEMCALL memrmw1_wr8(UINT32 address, REG8 value)
											RMWWR8(1, address, value)
void MEMCALL memrmw0_wr16(UINT32 address, REG16 value)
											RMWWR16(0, address, value)
void MEMCALL memrmw1_wr16(UINT32 address, REG16 value)
											RMWWR16(1, address, value)
void MEMCALL memrmw0_wr32(UINT32 address, UINT32 value){
	memrmw0_wr16(address, (REG16)value);
	memrmw0_wr16(address+2, (REG16)(value >> 16));
}
void MEMCALL memrmw1_wr32(UINT32 address, UINT32 value){
	memrmw1_wr16(address, (REG16)value);
	memrmw1_wr16(address+2, (REG16)(value >> 16));
}

void MEMCALL memtdw0_wr8(UINT32 address, REG8 value)
											TDWWR8(0, address, value)
void MEMCALL memtdw1_wr8(UINT32 address, REG8 value)
											TDWWR8(1, address, value)
void MEMCALL memtdw0_wr16(UINT32 address, REG16 value)
											TDWWR16(0, address, value)
void MEMCALL memtdw1_wr16(UINT32 address, REG16 value)
											TDWWR16(1, address, value)
void MEMCALL memtdw0_wr32(UINT32 address, UINT32 value){
	memtdw0_wr16(address, (REG16)value);
	memtdw0_wr16(address+2, (REG16)(value >> 16));
}
void MEMCALL memtdw1_wr32(UINT32 address, UINT32 value){
	memtdw1_wr16(address, (REG16)value);
	memtdw1_wr16(address+2, (REG16)(value >> 16));
}

