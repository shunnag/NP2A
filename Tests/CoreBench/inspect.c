/*
 * Linked into each temporary core, never the app. Check the two cores
 * against their respective unoptimised execution paths, not each other.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 */
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <zlib.h>
#include <compiler.h>
#include <cpucore.h>
#include <pccore.h>
#include <sound/sound.h>
#include "np2a_port.h"
#include <io/iocore.h>
#include <vram/vram.h>
#include <vram/dispsync.h>
#include <vram/makegrph.h>
#include <vram/makegrex.h>
#include <vram/sdraw.h>
#include <vram/palettes.h>
#if defined(SUPPORT_CL_GD5430)
#include <wab/cirrus_vga_extern.h>
#endif
#if defined(CPUCORE_IA32)
#include <ia32/cpu.h>
#include <ia32/instructions/string_inst.h>
#include <mem/memegc.h>
#include <sound/beep.h>
#include <cbus/mpu98ii.h>
#include <cbus/smpu98.h>
#include <cbus/pc9861k.h>
#include <nevent.h>
#define probe probe_ia32

/* These probes construct CS directly, bypassing load_cs(). The optional
 * EIP mask lives outside CPU_STATSAVE and is not restored along with it.
 * A stale 16-bit mask would wrap a 32-bit instruction at FFFFh. */
static void set_code_sizes(UINT operand32, UINT address32)
{
	CPU_STATSAVE.cpu_inst_default.op_32 = operand32;
	CPU_STATSAVE.cpu_inst_default.as_32 = address32;
#if defined(USE_CPU_EIPMASK)
	CPU_EIPMASK = operand32 ? 0xffffffffU : 0xffff;
#endif
}

/* Run interleaved 1, 166, 1000 and 6000 ms device timers, beginning
 * part way through a scheduler slice and across a CPU_CLOCK wrap.
 * The two longer durations match the PC-98 ATAPI tray-change timeouts. */
static UINT64 probe_elapsed, probe_expired[4];

static void probe_timeout(NEVENTITEM item)
{
	int id = (int)(item - g_nevent.item) - NEVENT_MUSICGEN;
	if (id < 0 || id > 3 || probe_expired[id] || !(item->flag & NEVENT_SETEVENT)) _Exit(1);
	probe_expired[id] = probe_elapsed - 131;
}

static void probe_timeouts(void)
{
	nevent_allreset();
	CPU_CLOCK = 0xfffff000U;
	CPU_BASECLOCK = NEVENT_MAXCLOCK;
	CPU_REMCLOCK = NEVENT_MAXCLOCK - 131;
	static const int delays[] = {1, 166, 1000, 6000};
	for (int i = 3; i >= 0; --i)
		nevent_setbyms((NEVENTID)(NEVENT_MUSICGEN + i), delays[i], probe_timeout, NEVENT_ABSOLUTE);
	for (int i = 0; g_nevent.readyevents && i < 20000; ++i) {
		if (CPU_BASECLOCK <= 0) break;
		probe_elapsed += CPU_BASECLOCK;
		CPU_REMCLOCK = 0;
		nevent_progress();
	}
	for (int i = 0; i < 4; ++i) printf(" %llu", (unsigned long long)probe_expired[i]);
}

// Read the real device dividers after boot, without starting output to
// a MIDI or serial endpoint. The status read opens the emulated board.
__attribute__((visibility("default"))) void probe_ia32_rates(void)
{
	printf("%u %u %u %u %u %u", pccore.baseclock, pccore.multiple, pccore.realclock,
	       soundcfg.rate, soundcfg.hzbase, soundcfg.clockbase);
	// Cross the 32-bit board clock wrap with one speaker edge at 1 ms
	// and one buffer transfer at 10 ms. Check the clock actually consumed.
	UINT32 start = 0xfffff000U;
	CPU_BASECLOCK = CPU_REMCLOCK = 0;
	CPU_CLOCK = soundcfg.lastclock = start;
	beep_eventinit();
	g_beep.buz = 1;
	CPU_CLOCK += pccore.realclock / 1000;
	beep_lheventset(1);
	printf(" %u", g_beep.events == 1 ? g_beep.event[0].clock : 0);
	CPU_CLOCK = start + pccore.realclock / 100;
	sound_sync();
	printf(" %u", (UINT32)(soundcfg.lastclock - start));
	mpu98.enable = 1;
	mpu98.flag2 = smpu98.flag2 = 0;
	mpu98.tempo = smpu98.tempo = 100;
	mpu98.reltempo = smpu98.reltempo = 64;
	mpu98.inttimebase = smpu98.inttimebase = 5;
	mpu98ii_changeclock();
	smpu98_changeclock();
	printf(" %d %d %u %u", mpu98.stepclock, smpu98.stepclock, mpu98.xferclock, smpu98.xferclock);
	np2cfg.pc9861sw[0] = 0xe7;
	pc9861k.en = 1;
	pc9861k_bind();
	(void)iocore_inp8(0xb0);
	printf(" %u %d", pc9861k.ch1.speed, pc9861k.ch1.clk);
	_NEVENTITEM event = {.flag = NEVENT_SETEVENT};
	pit.ch[2].flag = 0;
	rs232cfifo.vfast = 0x81;
	g_nevent.item[NEVENT_RS232C].clock = 0;
	rs232ctimer(&event);
	printf(" %d", g_nevent.item[NEVENT_RS232C].clock);
	CPU_STAT_PM = CPU_STAT_VM86 = CPU_STAT_PAGING = 0;
	CPU_CS = 0x6000;
	segdesc_init(CPU_CS_INDEX, CPU_CS, &CPU_CS_DESC);
	set_code_sizes(0, 0);
	CPU_EIP = 0;
	CPU_BASECLOCK = CPU_REMCLOCK = NEVENT_MAXCLOCK;
	CPU_MSR_TSC = (UINT64)1 << 40;
	np2cfg.consttsc = 1;
	mem[0x60000] = 0x0f;
	mem[0x60001] = 0x31;
	exec_1step();
	printf(" %llu", (unsigned long long)(CPU_MSR_TSC - (((UINT64)CPU_EDX << 32) | CPU_EAX)));
	probe_timeouts();
	// Change the multiplier through the guest port with a long timer live.
	nevent_setbyms(NEVENT_CDWAIT, 6000, NULL, NEVENT_ABSOLUTE);
	iocore_out8(0x7ed, 20);
	for (const char *p = "changeclockmul"; *p; ++p) iocore_out8(0x7ef, *p);
	printf(" %u %d", pccore.multiple, g_nevent.item[NEVENT_CDWAIT].clock);
	putchar('\n');
}
#else
#include <i286c.h>
#define probe probe_i286
#endif

static uLong digest(const void *data, unsigned bytes)
{
	return crc32(0, data, bytes);
}

static uLong video_memory(void)
{
	uLong crc = digest(mem + VRAM_B, 3 * 32768);
	crc = crc32(crc, mem + VRAM_E, 32768);
	crc = crc32(crc, mem + VRAM1_B, 3 * 32768);
	crc = crc32(crc, mem + VRAM1_E, 32768);
#if defined(SUPPORT_PC9821)
	crc = crc32(crc, vramex, 0x80000);
#endif
	return crc;
}

static void report_frame(void)
{
#if defined(CPUCORE_IA32)
	I386STAT state = CPU_STATSAVE;
	/* The real-mode descriptor loader leaves this reserved word undefined. */
	for (int i = 0; i < CPU_SEGREG_NUM; i++) state.cpu_stat.sreg[i].u.seg.d_pad = 0;
#else
	I286STAT state = i286core.s;
#endif
	printf("%08lx %08lx %08lx %08lx %08lx %08lx %u\n",
	       digest(&state, sizeof(state)), digest(mem, 0xa4000), video_memory(),
	       digest(vramupdate, sizeof(vramupdate)), digest(tramupdate, sizeof(tramupdate)),
	       digest(renewal_line, sizeof(renewal_line)), (unsigned)CPU_TYPE);
}

/* Reproducible inputs with no dependence on the guest's rand() stream. */
static UINT32 seed = 31123691;
static UINT random_word(void)
{
	seed ^= seed << 13;
	seed ^= seed >> 17;
	seed ^= seed << 5;
	return seed;
}

#define PICK(a) (a)[random_word() % (sizeof(a) / sizeof((a)[0]))]

#if !defined(CPUCORE_IA32)
/* The random data below includes the IVT. A 286 word at offset ffff
 * faults and can have time left in its slice. Provide a real vector,
 * a private stack and an inert JMP loop outside all string spans. */
#define GP_SEG 0x8800U
#define GP_FRAME ((GP_SEG << 4) + 0x400 - 6)
static void word_fault_target(void)
{
	if (CPU_TYPE == CPUTYPE_V30) return;
	STOREINTELDWORD(mem + 13 * 4, GP_SEG << 16);
	mem[GP_SEG << 4] = 0xeb;
	mem[(GP_SEG << 4) + 1] = 0xfe;
	I286_SS = GP_SEG;
	SS_BASE = SS_FIX = GP_SEG << 4;
	I286_SP = 0x400;
	memset(mem + GP_FRAME, 0x5a, 6);
}
#endif

static void transfers(int n, int overlap)
{
	static const UINT targets[] = {
		0x30000, 0x30001, 0x40001, 0x21000, 0x9ff00, 0xa0000, 0xa1f00, 0xa2000,
		0xa8000, 0xb0000, 0xb8000, 0xe0000, 0x450, 0x457, 0xa8007, 0xb7fd1,
		0x6fff1, 0xa8000, 0x33000, 0xb8000, 0xa8000, 0xa1011, 0xb8007
	};
	static const UINT counts[] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 17, 31, 128, 511, 1200, 327, 257};
	for (int i = 0; i < 0xa0000; i++) mem[i] = (UINT8)random_word();
	for (int i = 0; i < n; i++) {
		UINT target = PICK(targets);
		int reverse = !(random_word() % 3);
		int video_source = !(random_word() % 4);
		vramop.operate = random_word() & 31;
		if (video_source && i % 3) vramop.operate &= 0x11;
#if defined(SUPPORT_PC9821)
		if (i % 5 == 0 && (target == VRAM_B || target == VRAM_R)) {
			vramop.operate |= 1 << VOPBIT_VGA;
			vramop.mio1[0] = random_word() & 15;
			vramop.mio1[2] = random_word() & 15;
		}
#endif
		memm_vram(vramop.operate);
		grcg.modereg = ((vramop.operate << 4) & 0xc0) | (random_word() & 15);
		for (int j = 0; j < 4; j++) grcg.tile[j].w = (random_word() & 255) * 257;
		MEMWAIT_TRAM = random_word() % 8;
		MEMWAIT_VRAM = random_word() % 12;
		MEMWAIT_GRCG = random_word() % 21;
		gdcs.grphdisp = random_word() % 4;
		gdcs.textdisp = random_word() % 4;
		memset(tramupdate, random_word() % 4, sizeof(tramupdate));
		memset(vramupdate, random_word() % 4, sizeof(vramupdate));
		UINT value = random_word();
		UINT off = reverse && i % 4 ? 0x4000 : (random_word() % 8 == 0 && target < 0x90000) ? 0xfff0 : 0;
		UINT src = (random_word() % 4 || target >= 0x90000) ? 0x30000 : target - 3;
		if (video_source) src = i % 2 ? VRAM_B : VRAM_R;
		UINT si = off + (random_word() & 7);
		UINT di = off + (random_word() & 7);
		UINT count = PICK(counts);
		CPU_REMCLOCK = random_word() % 4 ? (int)(random_word() % 2400) - 10 : (int)(random_word() % 50) - 4;
		UINT move = random_word() % 2;
		if (overlap) {
			/* Include exact aliasing, sub-element overlap and distances
			 * that split a word. Refresh the data for each trial. */
			UINT distance = random_word() % (i % 3 ? 13 : 257);
			target = src = 0x30000;
			si = 0x5000 + (random_word() & 15);
			di = reverse ? si - distance : si + distance;
			move = 1;
			CPU_REMCLOCK = 1 + random_word() % 7000;
			for (int j = 0x3800; j < 0x6800; j += 4) {
				UINT32 pattern = random_word();
				memcpy(mem + src + j, &pattern, sizeof(pattern));
			}
		}
		ES_BASE = target;
#if defined(CPUCORE_IA32)
		static void (*const ops[2][3])(int) = {
			{STOSB_YbAL_rep, STOSW_YwAX_rep, STOSD_YdEAX_rep},
			{MOVSB_XbYb_rep, MOVSW_XwYw_rep, MOVSD_XdYd_rep}
		};
		UINT size = random_word() % 3;
		CPU_STAT_PM = CPU_STAT_PAGING = 0;
		CPU_INST_AS32 = random_word() % 2;
		CPU_ECX = count | (CPU_INST_AS32 ? 0 : 0x85360000);
		CPU_EDI = di | (CPU_INST_AS32 ? 0 : 0x414a0000);
		CPU_ESI = si | (CPU_INST_AS32 ? 0 : 0x55660000);
		CPU_EAX = value;
		CPU_FLAG = reverse ? D_FLAG : 2;
		CPU_INST_SEGUSE = random_word() % 2;
		CPU_INST_SEGREG_INDEX = CPU_FS_INDEX;
		DS_BASE = src;
		FS_BASE = src + 2;
		CPU_PREV_EIP = 0xfff1;
		CPU_EIP = 0xfff4;
		ops[move][size](0);
#else
		static void (*const ops[2][2])(void) = {
			{i286c_rep_stosb, i286c_rep_stosw},
			{i286c_rep_movsb, i286c_rep_movsw}
		};
		I286_CX = count;
		I286_DI = di;
		I286_SI = si;
		I286_AX = value;
		I286_FLAG = reverse ? D_FLAG : 2;
		DS_FIX = src;
		UINT word = random_word() & 1;
		if (CPU_TYPE == CPUTYPE_V30) {
			/* Go through the V30 prefix tables as well as checking
			 * the common handlers directly on the 80286. Keep the
			 * instruction bytes outside every transfer range. */
			CS_BASE = 0x18000;
			DS_BASE = src;
			I286_IP = I286_TRAP = I286_PREFIX = 0;
			mem[CS_BASE] = 0xf3;
			mem[CS_BASE + 1] = (move ? 0xa4 : 0xaa) + word;
			mem[CS_BASE + 2] = 0xeb;
			mem[CS_BASE + 3] = 0xfe;
			v30c();
		} else {
			word_fault_target();
			I286_IP = 0xfff4;
			I286_PREFIX = 2;
			ops[move][word]();
		}
#endif
		printf("%s %d %d %d %d ", overlap ? "overlap" : "transfer", i, CPU_REMCLOCK,
		       gdcs.grphdisp, gdcs.textdisp);
		report_frame();
	}
}

/* Exercise the real decoder and repeat prefixes. A jump to itself uses
 * up any leftover budget without changing the comparison flags. */
static void comparisons(int n)
{
	for (int i = 0; i < n; i++) {
		static const UINT counts[] = {0, 1, 2, 8, 15, 16, 17, 35, 64, 127, 1025, 2049};
		UINT count = PICK(counts);
		UINT reverse = random_word() % 3 == 0;
		UINT scan = random_word() & 1;
		UINT value = random_word() & 255;
		UINT width = scan ? 1 : 1 + (random_word() & 1);
		UINT offset = (i % 9 == 0 ? 0xfff0 : i % 9 == 1 ? 0 : 0x5000) + (random_word() & 7);
		UINT mask = 0xffff;
		UINT flags = 2 | (reverse ? D_FLAG : 0) | ((random_word() & 1) ? Z_FLAG : 0);
		UINT8 *ip = mem + 0x80000;
		CS_BASE = 0x80000;
		DS_BASE = 0x30000;
		ES_BASE = 0x50000;
		CPU_REMCLOCK = (int)(random_word() % (i % 5 ? 1800 : 110)) - 8;
#if defined(CPUCORE_IA32)
		CPU_STAT_PM = CPU_STAT_PAGING = 0;
		set_code_sizes(0, 0);
		CPU_EIP = 0;
		CPU_FLAG = flags;
		CPU_AL = value ^ 255;
		if (width == 2 && (random_word() & 1)) {
			width = 4;
			*ip++ = 0x66;
		}
		if (random_word() & 1) {
			*ip++ = 0x67;
			mask = 0xffffffffU;
			if (offset < 0x4000) offset += 0x4000;
		}
		CPU_ECX = count | (0x77110000 & ~mask);
		CPU_ESI = offset | (0x82280000 & ~mask);
		CPU_EDI = offset | (0x55000000 & ~mask);
#else
		word_fault_target();
		I286_IP = I286_TRAP = I286_PREFIX = 0;
		I286_FLAG = flags;
		I286_AX = value ^ 255;
		I286_CX = count;
		I286_DI = I286_SI = offset;
		DS_FIX = DS_BASE;
#endif
		memset(mem + DS_BASE, value, 0x13000);
		memset(mem + ES_BASE, value, 0x13000);
		if (count && i % 4) {
			UINT distance = (random_word() % count) * width;
			UINT where = (reverse ? offset - distance : offset + distance) & mask;
			mem[ES_BASE + where + (random_word() % width)] ^= 255;
		}
		*ip++ = scan ? 0xf2 : 0xf3;
		*ip++ = scan ? 0xae : (width == 1 ? 0xa6 : 0xa7);
		*ip++ = 0xeb;
		*ip = 0xfe;
#if defined(CPUCORE_IA32)
		exec_allstep();
#else
		if (CPU_TYPE == CPUTYPE_V30) v30c();
		else i286c();
#endif
		printf("compare %d %d ", i, CPU_REMCLOCK);
		report_frame();
	}
}

/* One instruction with a one-cycle budget. Both opcode counts (25
 * and 19) are coprime to 256. A 12,800-case run covers all ModR/M
 * bytes, including register aliases and AH..BH, with and without
 * the IA-32 operand-size prefix. Branches use that byte as a displacement. */
static void integer_instructions(int n, int byte_operands)
{
	static const UINT8 words[] = {
		0x01, 0x03, 0x09, 0x0b, 0x11, 0x13, 0x19, 0x1b,
		0x21, 0x23, 0x29, 0x2b, 0x31, 0x33, 0x39, 0x3b,
		0x81, 0x83, 0x85, 0x87, 0x89, 0x8b, 0x74, 0x75, 0xe2
	};
	static const UINT8 bytes[] = {
		0x00, 0x02, 0x08, 0x0a, 0x10, 0x12, 0x18, 0x1a,
		0x20, 0x22, 0x28, 0x2a, 0x30, 0x32, 0x38, 0x3a,
		0x84, 0x88, 0x8a
	};
	for (int i = 0; i < 0x60000; i++) mem[i] = (UINT8)random_word();
#if !defined(CPUCORE_IA32)
	UINT32 saved_mask = CPU_ADRSMASK;
	for (int i = 0; i < 0x10000; i++) mem[0x100000 + i] = (UINT8)~mem[i];
#endif
	for (int i = 0; i < n; i++) {
		UINT8 *ip = mem + 0x70000;
		UINT flags = (random_word() & 0x8d5) | 2;
		CS_BASE = 0x6f000; /* below the optional BMS window, with room for branches */
		DS_BASE = 0x10000;
		ES_BASE = 0x30000;
		SS_BASE = 0x50000;
		CPU_REMCLOCK = 1;
#if defined(CPUCORE_IA32)
		CPU_STAT_PM = CPU_STAT_PAGING = 0;
		set_code_sizes(0, 0);
		CPU_EIP = 0x1000;
		CPU_FLAG = flags;
		for (int r = 0; r < 8; r++) CPU_REGS_DWORD(r) = random_word();
		if (i & 256) *ip++ = 0x66;
#else
		I286_IP = 0x1000;
		if (i >= 6400) {
			/* FFFF:800F crosses a 32 KiB slot after the opcode. With
			 * A20 closed the same instruction must come from low RAM. */
			CPU_ADRSMASK = i % 5 ? 0xffffff : 0xfffff;
			CS_BASE = DS_BASE = SS_BASE = ES_BASE = 0xffff0;
			I286_IP = i % 11 ? 0x800d + i % 7 : 0xffff;
			if (!byte_operands && i % 13 == 1) I286_IP = 0xfffe;
			ip = mem + ((CS_BASE + I286_IP) & CPU_ADRSMASK);
		}
		I286_TRAP = I286_PREFIX = 0;
		I286_FLAG = flags;
		DS_FIX = DS_BASE;
		SS_FIX = SS_BASE;
		I286_AX = random_word();
		I286_CX = random_word();
		I286_DX = random_word();
		I286_BX = random_word();
		I286_SP = random_word();
		I286_BP = random_word();
		I286_SI = random_word();
		I286_DI = random_word();
#endif
		/* Exercise every unprefixed 16-bit register form before
		 * adding segment overrides to later passes on both CPUs. */
		if (i >= 6400 && i % 3 == 0) *ip++ = 0x26;
		*ip++ = byte_operands ? bytes[i % sizeof(bytes)] : words[i % sizeof(words)];
		*ip++ = (UINT8)((UINT)i * 197);
		for (int j = 0; j < 6; j++) *ip++ = (UINT8)random_word();
#if defined(CPUCORE_IA32)
		exec_allstep();
#else
		if (I286_IP == 0xffff) {
			/* The ModR/M byte is at FFFF:0000 in the current ITF bank.
			 * The adjacent physical byte would move AX/AL to itself. */
			UINT32 address = (CS_BASE + I286_IP) & CPU_ADRSMASK;
			mem[address] = byte_operands ? 0x88 : 0x89;
			mem[address + 1] = 0xc0;
			mem[0xffff0 + (CPU_ITFBANK ? VRAM_STEP : 0)] = 0xc8;
		} else if (I286_IP == 0xfffe) {
			/* Group 1 uses a ModR/M at FFFFh and an immediate at
			 * 0000h. Make a contiguous word read observably wrong. */
			UINT32 address = (CS_BASE + I286_IP) & CPU_ADRSMASK;
			mem[address] = 0x83;
			mem[address + 1] = 0xc0 | (i & 0x3f);
			mem[address + 2] = 0x7f;
			mem[0xffff0 + (CPU_ITFBANK ? VRAM_STEP : 0)] = 0x80;
		}
		if (CPU_TYPE == CPUTYPE_V30) v30c();
		else i286c();
#endif
		printf("integer%d %d %d ", byte_operands, i, CPU_REMCLOCK);
#if !defined(CPUCORE_IA32)
		if (i >= 6400) printf("%08lx ", digest(mem + 0x100000, 0x10000));
#endif
		report_frame();
	}
#if !defined(CPUCORE_IA32)
	CPU_ADRSMASK = saved_mask;
#endif
}

/* Change the ITF bank and A20 between reads. Put distinct bytes in
 * the high memory area, its low aliases and each ROM bank. Include
 * the last byte of each 32 KiB dispatch window in both read widths. */
static void upper_memory(int n)
{
	static const UINT32 edges[] = {0xf8000, 0x100000, 0x108000, 0x110000};
#if defined(SUPPORT_CL_GD5430)
	UINT32 window = np2clvga.VRAMWindowAddr2;
#endif
	for (UINT i = 0; i < 0x10000; i++) mem[i] = (UINT8)random_word();
	for (UINT i = 0xf0000; i < 0x110000; i++) mem[i] = (UINT8)random_word();
	for (UINT i = 0xf0000; i < 0x100000; i++) mem[i + VRAM_STEP] = (UINT8)random_word();
	for (int i = 0; i < n; i++) {
		UINT32 edge = PICK(edges);
		UINT32 addr = i % 3 ? edge + random_word() % 7 - 4 : 0xf0000 + random_word() % 0x20000;
		UINT32 value = random_word();
		CPU_ADRSMASK = i & 1 ? 0xffffff : 0xfffff;
		CPU_ITFBANK = (i >> 1) & 1;
		memm_arch((i >> 2) & 1);
#if defined(SUPPORT_CL_GD5430)
		/* Force an overlapping window as well as the usual layout. */
		np2clvga.VRAMWindowAddr2 = i & 8 ? addr & 0xffff0000 : window;
#endif
#if defined(CPUCORE_IA32)
		CPU_STAT_PM = CPU_STAT_PAGING = 0;
		CS_BASE = addr & ~0xfff;
		UINT a = cpu_codefetch(addr & 0xfff);
		UINT b = cpu_codefetch_w(addr & 0xfff);
		UINT c = cpu_codefetch_d(addr & 0xfff);
		if (i % 3 == 0) memp_write8_fast(addr, (UINT8)value);
		if (i % 3 == 1) memp_write16_fast(addr, (UINT16)value);
		if (i % 3 == 2) memp_write32_fast(addr, value);
		UINT x = memp_read8_fast(addr);
		UINT y = memp_read16_fast(addr);
		UINT z = memp_read32_fast(addr);
#else
		UINT a = memp_read8(addr);
		UINT b = memp_read16(addr);
		UINT c = memp_read32(addr);
		if (i % 3 == 0) memp_write8(addr, (UINT8)value);
		if (i % 3 == 1) memp_write16(addr, (UINT16)value);
		if (i % 3 == 2) memp_write32(addr, value);
		UINT x = memp_read8(addr);
		UINT y = memp_read16(addr);
		UINT z = memp_read32(addr);
#endif
		printf("upper %d %x %x %x %x %x %x %x %d\n", i, addr, a, b, c, x, y, z, CPU_REMCLOCK);
	}
#if defined(SUPPORT_CL_GD5430)
	np2clvga.VRAMWindowAddr2 = window;
#endif
}

static void palettes(int n, int extended)
{
	static UINT8 src[SURFACE_WIDTH * 12], overlay[sizeof(src)];
	static UINT32 dst[(SURFACE_WIDTH + 64) * 12];
	static const int widths[] = {16, 32, 320, 480, 640, 624, 80, 72, 152, 400, 512, 8, 800, 1024};
#if defined(SUPPORT_VIDEOFILTER)
	static UINT32 filtered[sizeof(src)];
	BOOL enabled = bVFEnable, importing = bVFImport;
	for (size_t j = 0; j < sizeof(src); j++) filtered[j] = (UINT32)j * 0x7654321u;
#endif
	for (int i = 0; i < n; i++) {
		_SDRAW input = {0};
		for (int k = 0; k < NP2PAL_MAX; k++) {
			np2_pal32[k].d = random_word();
			np2_pal16[k] = (UINT16)(np2_pal32[k].d >> 8);
		}
		if (!extended && (i & 1)) {
			/* Normal text rows are solid across all graphics colours.
			 * Occasionally change just the final entry of one row. */
			for (int k = NP2PAL_TEXT2; k < NP2PAL_TEXT2 + 8 * 16; k += 16) {
				for (int j = 1; j < 16; j++) {
					np2_pal32[k+j] = np2_pal32[k];
					np2_pal16[k+j] = np2_pal16[k];
				}
			}
			if (i % 5 == 0) {
				int last = NP2PAL_TEXT2 + 16 * (1 + i % 8) - 1;
				np2_pal32[last].d ^= 0x80000000U;
				np2_pal16[last] ^= 1;
			}
		}
		input.width = PICK(widths);
		int padding = random_word() % 64;
		UINT mode = random_word() % (extended ? 4 : 12);
		if (!extended && i % 5 == 0) mode = 3;
		for (size_t j = 0; j < sizeof(src); j++) {
			src[j] = (mode & 3) == 1 ? (random_word() % 9) * 16 : random_word() % (extended ? 256 : 16);
			overlay[j] = (i % 3 == 0 || (i % 3 == 1 && j % 33)) ? 0 : (random_word() % 9) * 16;
		}
		input.y = random_word() % 3;
		int end = input.y + 2 + random_word() % 8;
		input.src = src;
		input.src2 = overlay;
		input.dst = (UINT8 *)dst;
		for (int j = 0; j < 12; j++) input.dirty[j] = random_word() % 3;
#if defined(SUPPORT_VIDEOFILTER)
		bVFEnable = (i % 11 == 0);
		bVFImport = i & 1;
		input.vfDest = bVFEnable ? filtered : NULL;
		input.vfW = SURFACE_WIDTH;
#endif
		/* One scene, two palette depths. Check untouched rows and
		 * padding as well as all source and destination advances. */
		printf("palette%d %d %d %u", extended, i, input.width, mode);
		for (int bytes = 2; bytes <= 4; bytes += 2) {
			SCRNSURF surface = {0};
			_SDRAW s = input;
			surface.bpp = bytes * 8;
			surface.width = s.width;
			surface.xalign = s.xalign = (s.width <= 512 && i % 7 == 1) ? 2 * bytes : bytes;
			s.xbytes = s.width * s.xalign;
			s.yalign = s.xbytes + bytes * padding;
			const SDRAWFN *table = sdraw_getproctbl(&surface);
#if defined(SUPPORT_PC9821)
			if (extended) table = sdraw_getproctblex(&surface);
#endif
			memset(dst, 0x95, sizeof(dst));
			table[mode](&s, end);
			printf(" %d %td %td %td %08lx %08lx", s.y, s.src - src, s.src2 - overlay,
			       s.dst - input.dst, digest(dst, sizeof(dst)), digest(s.dirty, sizeof(s.dirty)));
		}
		putchar('\n');
	}
#if defined(SUPPORT_VIDEOFILTER)
	bVFEnable = enabled;
	bVFImport = importing;
#endif
}

static void planes(int n)
{
	/* Full and partial rows, including scroll offsets that wrap mid-row. */
	for (int i = 0; i < n; i++) {
		int page = random_word() & 1;
		int redraw = random_word() & 1;
		dsync.grph_vbp = 0;
		dsync.grphvad = 0;
		dsync.grphymax = 1 + random_word() % 16;
		gdc.mode1 = random_word() & 0x10;
		gdc.s.para[GDC_CSRFORM] = random_word() % 3;
		gdc.s.para[GDC_PITCH] = random_word() % 128;
		UINT start = random_word() & 1 ? random_word() & 0x3fff : 0x3fff - random_word() % 40;
		STOREINTELWORD(gdc.s.para + GDC_SCROLL, start);
		STOREINTELWORD(gdc.s.para + GDC_SCROLL + 2, 16 << 4);
		memset(renewal_line, 0, sizeof(renewal_line));
		memset(np2_vram[page], 0xb7, 16 * SURFACE_WIDTH);
		for (UINT j = 0; j < 4096; j++) {
			UINT index = (2 * start + j) & 0x7fff;
			UINT offset = index + page * VRAM_STEP;
			mem[VRAM_B + offset] = (UINT8)random_word();
			mem[VRAM_R + offset] = (UINT8)random_word();
			mem[VRAM_G + offset] = (UINT8)random_word();
			mem[VRAM_E + offset] = (UINT8)random_word();
			vramupdate[index] = i % 3 == 0 ? 3 : (i % 3 == 1 ? random_word() % 4 : 0);
		}
		makegrph(page, redraw);
		printf("planes %d %08lx %08lx %08lx\n", i, digest(np2_vram[page], 16 * SURFACE_WIDTH),
		       digest(renewal_line, sizeof(renewal_line)), digest(vramupdate, sizeof(vramupdate)));
	}
}

#if defined(SUPPORT_PC9821)
static void packed(int n)
{
	for (UINT j = 0; j < 0x80000; j++) vramex[j] = (UINT8)random_word();
	for (int i = 0; i < n; i++) {
		int page = random_word() & 1;
		gdc.analog = random_word() & 4;
		gdc.clock = random_word() & 0x80;
		gdc.s.para[GDC_PITCH] = random_word() & 255;
		dsync.grph_vbp = random_word() & 3;
		dsync.grphvad = dsync.grph_vbp * SURFACE_WIDTH;
		dsync.grphymax = 4 + random_word() % 13;
		for (UINT j = 0; j < 8; j += 4) {
			UINT start = (random_word() & 1) ? random_word() : (0x4000 * (1 + (i & 1))) - random_word() % 64;
			UINT count = (random_word() % 16) << 4;
			STOREINTELWORD(gdc.s.para + GDC_SCROLL + j, start);
			STOREINTELWORD(gdc.s.para + GDC_SCROLL + j + 2, count);
		}
		memset(renewal_line, random_word() & 3, sizeof(renewal_line));
		for (int p = 0; p < 2; p++) memset(np2_vram[p], 0x4e, SURFACE_WIDTH * 16);
		for (UINT j = 0; j < 0x8000; j++)
			vramupdate[j] = (i % 4 == 0) ? 0 : (i % 4 == 1) ? 3 : random_word() & 3;
		makegrphex(page, random_word() & 1);
		printf("packed %d %08lx %08lx %08lx %08lx\n", i, digest(np2_vram[0], 16 * SURFACE_WIDTH),
		       digest(np2_vram[1], 16 * SURFACE_WIDTH), digest(renewal_line, sizeof(renewal_line)),
		       digest(vramupdate, sizeof(vramupdate)));
	}
}
#endif

/* Keep a separate, compact FIFO for the PCM mixer. The real stream may
 * be filled in several pieces, truncated at capacity or padded on lock. */
struct pcm_test {
	SINT32 *queue;
	UINT capacity, used, sequence, recorded;
};

static void SOUNDCALL test_voice(void *handle, SINT32 *pcm, UINT frames)
{
	struct pcm_test *t = handle;
	if (sound_isrecording()) t->recorded += frames;
	for (UINT i = 0; i < frames; i++) {
		SINT32 l = (SINT32)(++t->sequence & 0x1ffff) - 0x10000;
		SINT32 r = 7 - l;
		pcm[2 * i] += l;
		pcm[2 * i + 1] += r;
		if (t->used < t->capacity) {
			t->queue[2 * t->used] = l;
			t->queue[2 * t->used + 1] = r;
			t->used++;
		}
	}
}

#if defined(CPUCORE_IA32)
/* Compare short runs against the regular one-instruction interpreter.
 * Vary the budget at every instruction boundary, including a write
 * to the next opcode and a branch back across a 4 KiB boundary. */
static void instruction_runs(int n, int address_test)
{
	static const UINT8 binary[] = {
		0x00, 0x01, 0x02, 0x03, 0x08, 0x09, 0x0a, 0x0b,
		0x10, 0x11, 0x12, 0x13, 0x18, 0x19, 0x1a, 0x1b,
		0x20, 0x21, 0x22, 0x23, 0x28, 0x29, 0x2a, 0x2b,
		0x30, 0x31, 0x32, 0x33, 0x38, 0x39, 0x3a, 0x3b,
		0x84, 0x85, 0x88, 0x89, 0x8a, 0x8b
	};
	static const UINT8 group1[] = {0x80, 0x81, 0x83};
	static UINT8 backup[0x30000];
	I386STAT saved = CPU_STATSAVE;
	for (int i = 0; i < n; ++i) {
		UINT8 code[48], *p = code;
		int wide = (i >> 3) & 1;
		UINT ip = i % 11 ? 0x1000 - (i & 15) : 0xfff0 + (i & 15);
		UINT mask = wide ? 0xffffffffU : 0xffff;
		CPU_STATSAVE = saved;
		CPU_STAT_PM = CPU_STAT_PAGING = CPU_TRAP = 0;
		set_code_sizes(wide, wide);
		CPU_STAT_CS_LIMIT = mask;
		CS_BASE = 0x70000;
		DS_BASE = 0x10000;
		ES_BASE = 0x20000;
		SS_BASE = 0x30000;
		CPU_EIP = ip;
		CPU_FLAG = (random_word() & 0x8d5) | 2;
		CPU_REMCLOCK = 1 + (i % 56);
		for (UINT j = 0; j < 8; ++j)
			CPU_REGS_DWORD(j) = address_test ? 0x100 + (random_word() & 0xfff) : random_word();
		if (address_test) {
			/* 32-bit ModR/M with all SIB values and both displacement
			 * sizes. The smallest base exceeds a negative disp8. */
			UINT mode = (i / 256) % 3, base = (i % 5) ? 4 : random_word() & 7;
			UINT reg = random_word() & 7;
			if (!wide) *p++ = 0x67;
			if (i % 7 == 0) *p++ = 0x26;
			if (i % 13 == 1) *p++ = 0x66;
			*p++ = PICK(binary);
			*p++ = (UINT8)((mode << 6) | (reg << 3) | base);
			if (base == 4) {
				*p++ = (UINT8)i;
				base = i & 7;
			}
			if (mode == 1) *p++ = (UINT8)random_word();
			else if (mode == 2 || base == 5) {
				UINT32 disp = random_word() & 0x1fff;
				STOREINTELDWORD(p, disp);
				p += 4;
			}
		} else if (i % 7 == 0) {
			/* MOV [disp],AL changes INC AX/EAX into DEC AX/EAX. */
			UINT size = wide ? 6 : 4;
			DS_BASE = CS_BASE;
			CPU_AL = 0x48;
			*p++ = 0x88;
			*p++ = wide ? 0x05 : 0x06;
			if (wide) {
				STOREINTELDWORD(p, ip + size);
			} else {
				STOREINTELWORD(p, (UINT16)(ip + size));
			}
			p += size - 2;
			*p++ = 0x40;
		} else if (i % 5 == 3) {
			/* F6/F7 /0 and /1 are both TEST in this core. Include
			 * NOT and NEG to check the boundary of that group. */
			if (i & 2) *p++ = 0x66;
			UINT group = (i >> 4) & 3;
			*p++ = 0xf6 | (i & 1);
			*p++ = 0xc0 | (group << 3) | (random_word() & 7);
			UINT len = (i & 1) ? ((wide ^ !!(i & 2)) ? 4 : 2) : 1;
			if (group < 2)
				for (UINT j = 0; j < len; ++j) *p++ = (UINT8)random_word();
		} else {
			if (i & 2) *p++ = 0x66;
			UINT op = PICK(group1);
			UINT word = (wide ^ !!(i & 2)) ? 4 : 2;
			if (i % 5 == 1) op = 0x04 | (random_word() & 0x39);
			if (i % 5 == 2) op = 0xc0 | (random_word() & 0x11);
			*p++ = (UINT8)op;
			if (op >= 0x80) *p++ = 0xc0 | (random_word() & 0x3f);
			UINT len = op >= 0xd0 ? 0 : op == 0x81 || (op < 0x40 && (op & 1)) ? word : 1;
			for (UINT j = 0; j < len; ++j) *p++ = (UINT8)random_word();
		}
		UINT8 *loop = p;
		*p++ = 0x40 + (i & 15);
		*p++ = PICK(binary);
		*p++ = 0xc0 | (random_word() & 0x3f);
		*p++ = 0xa9;
		for (int j = 0; j < (wide ? 4 : 2); ++j) *p++ = (UINT8)random_word();
		*p++ = i % 3 == 0 ? 0xe2 : 0x74 + (i & 1);
		*p = (UINT8)(loop - p - 1);
		++p;
		*p++ = 0xeb;
		*p++ = 0xfe;
		for (UINT j = 0; j < (UINT)(p - code); ++j) {
			/* Multi-byte fetches crossing FFFFh read contiguous bytes. */
			mem[CS_BASE + ip + j] = code[j];
			mem[CS_BASE + ((ip + j) & mask)] = code[j];
		}
		I386STAT start = CPU_STATSAVE;
		memcpy(backup, mem + 0x10000, sizeof(backup));
		do { exec_1step(); } while (CPU_REMCLOCK > 0);
		I386STAT expected = CPU_STATSAVE;
		uLong data = digest(mem + 0x10000, sizeof(backup));
		uLong text = digest(mem + CS_BASE, 0x10040);
		CPU_STATSAVE = start;
		memcpy(mem + 0x10000, backup, sizeof(backup));
		if (!address_test && i % 7 == 0)
			mem[CS_BASE + ((ip + (wide ? 6 : 4)) & mask)] = 0x40;
		exec_allstep();
		if (memcmp(&expected, &CPU_STATSAVE, sizeof(expected)) ||
		    digest(mem + 0x10000, sizeof(backup)) != data ||
		    digest(mem + CS_BASE, 0x10040) != text) {
			fprintf(stderr, "Instruction run %d/%d diverged at %x, EIP %x/%x clocks %d/%d\n",
			        address_test, i, ip, expected.cpu_regs.eip.d, CPU_EIP,
			        expected.remainclock, CPU_REMCLOCK);
			_Exit(1);
		}
		printf("runs%d %d %x %d %08lx %08lx\n", address_test, i, CPU_EIP, CPU_REMCLOCK, data, text);
	}
	CPU_STATSAVE = saved;
}

/* Scalar reads, writes and read-modify-writes near device boundaries.
 * The reference build checks the memory dispatch, bank, dirty flags
 * and per-access wait costs independently of the REP scenarios. */
static void device_operands(int n)
{
	static const UINT bases[] = {0, 0x98000, 0xa0000, VRAM_B, VRAM_R, VRAM_G, VRAM_E,
	                             VRAM_B, VRAM_R, VRAM_G, VRAM_E, 0x100000, 0x108000};
	static const UINT8 ops[] = {0x01, 0x03, 0x11, 0x13, 0x19, 0x21, 0x2b, 0x31, 0x39,
	                            0x3b, 0x85, 0x89, 0x8b, 0x89, 0x8b};
	static const UINT8 prefixes[] = {0x26, 0x36, 0x3e, 0x64, 0x65};
	I386STAT saved = CPU_STATSAVE;
#if defined(SUPPORT_CL_GD5430)
	UINT32 window = np2clvga.VRAMWindowAddr2;
#endif
	for (int i = 0; i < n; ++i) {
		UINT base = PICK(bases);
		UINT index = base == 0 ? 0x457 : i % 3 ? random_word() & 0x7fff : 0x7ffc + (i & 3);
		UINT8 *ip = mem + 0x70000;
		CPU_STAT_PM = CPU_STAT_PAGING = CPU_TRAP = 0;
		set_code_sizes(0, 0);
		CPU_ADRSMASK = i % 5 ? 0xffffff : 0xfffff;
		CPU_STAT_CS_LIMIT = 0xffff;
		CS_BASE = 0x70000;
		CPU_EIP = 0;
		*ip++ = PICK(prefixes);
		UINT seg = ip[-1] >= 0x60 ? ip[-1] - 0x60 : (ip[-1] >> 3) & 3;
		CPU_STAT_SREGBASE(seg) = base;
		if (i & 2) *ip++ = 0x66;
		if (i % 13 == 1) {
			*ip++ = 0xf6 | (i & 1);
			*ip++ = 0x05 | (random_word() & 8); /* TEST [DI], imm */
			for (UINT j = 0; j < 4; ++j) *ip++ = (UINT8)random_word();
		} else {
			*ip++ = PICK(ops) ^ (i & 1);
			*ip++ = 0x05 | (random_word() & 0x38); /* [DI] */
		}
		for (UINT j = 0; j < 8; ++j) CPU_REGS_DWORD(j) = random_word();
		CPU_DI = index;
		CPU_REMCLOCK = 1;
		CPU_FLAG = (random_word() & 0x8d5) | 2;
		vramop.operate = i % 5 ? random_word() & 1 : random_word() & 31;
		memm_vram(vramop.operate);
		MEMWAIT_TRAM = random_word() % 8;
		MEMWAIT_VRAM = random_word() % 12;
		MEMWAIT_GRCG = random_word() % 21;
		gdcs.grphdisp = 0;
		memset(vramupdate, 0, sizeof(vramupdate));
#if defined(SUPPORT_CL_GD5430)
		np2clvga.VRAMWindowAddr2 = i % 7 ? window : base & 0xffff0000;
#endif
		exec_allstep();
		printf("bus %d %x %d %d %08lx ", i, base + index, CPU_REMCLOCK, gdcs.grphdisp,
		       digest(mem + 0x100000, 0x10000));
		report_frame();
	}
#if defined(SUPPORT_CL_GD5430)
	np2clvga.VRAMWindowAddr2 = window;
#endif
	CPU_STATSAVE = saved;
}

typedef I386STAT ProbeState;
#else
typedef I286STAT ProbeState;

/* Compute the operand independently of the effective address tables.
 * Exercise the 24 memory forms with each override, load/store and
 * byte/word width. Keep data faults separate from instruction fetch. */
static void addresses16(int n)
{
	static const UINT32 segments[] = {0x20000, 0x60000, 0x40000, 0x10000};
	static const UINT16 start[] = {0x2000, 0x7ffd, 0x7ffe, 0x7fff, 0xfffc, 0xfffd, 0xfffe, 0xffff};
	static const UINT16 pattern[] = {0xffff, 0x0080, 0x007f, 0xfffe, 0x8000, 0, 0xff80, 0x7fff};
	I286STAT saved = CPU_STATSAVE;
	word_fault_target();
	for (int i = 0; i < n; ++i) {
		UINT rm = i % 8, mod = (i / 8) % 3, prefix = (i / 24) % 5;
		UINT form = (i / 120) % 4, word = form & 1, load = form & 2;
		UINT16 ip = PICK(start), disp = i < 3840 ? pattern[i / 480] : random_word();
		CPU_STATSAVE = saved;
		I286_MSW = I286_TRAP = I286_PREFIX = I286_OV = 0;
		I286_FLAG = 2;
		CPU_ADRSMASK = 0xffffff;
		I286_ES = (ES_BASE = segments[0]) >> 4;
		I286_CS = (CS_BASE = segments[1]) >> 4;
		I286_SS = (SS_FIX = SS_BASE = segments[2]) >> 4;
		I286_DS = (DS_FIX = DS_BASE = segments[3]) >> 4;
		I286_IP = ip;
		UINT16 restart = ip;
		I286_SP = 0x7000;
		I286_DX = random_word();
		I286_BP = random_word();
		I286_BX = random_word();
		I286_DI = random_word();
		I286_SI = random_word();
		UINT offset[] = {I286_BX + I286_SI, I286_BX + I286_DI,
		                 I286_BP + I286_SI, I286_BP + I286_DI,
		                 I286_SI, I286_DI, mod ? I286_BP : 0, I286_BX};
		UINT stack = rm == 2 || rm == 3 || (rm == 6 && mod);
		UINT32 segment = prefix ? segments[prefix - 1] : stack ? SS_BASE : DS_BASE;
		UINT length = mod ? mod : rm == 6 ? 2 : 0;
		UINT16 delta = length == 1 ? (SINT8)disp : length ? disp : 0;
		UINT32 address = segment + (UINT16)(offset[rm] + delta);
		STOREINTELWORD(mem + address, (UINT16)~I286_DX);
		if (prefix) mem[CS_BASE + ip++] = (UINT8)(0x26 + 8 * (prefix - 1));
		mem[CS_BASE + ip++] = (UINT8)(0x88 + form);
		mem[CS_BASE + ip++] = (UINT8)((mod << 6) | 0x10 | rm);
		if (length == 1) mem[CS_BASE + ip] = (UINT8)disp;
		if (length == 2) {
			STOREINTELWORD(mem + CS_BASE + ip, disp);
		}
		ip += length;
		/* Include a possible alias between the instruction and CS data. */
		UINT mask = word ? 0xffff : 0xff;
		UINT original = LOADINTELWORD(mem + address);
		UINT change = (original ^ I286_DX) & mask;
		UINT old_dx = I286_DX;
		UINT dx = old_dx ^ (load ? change : 0);
		UINT data = original ^ (load ? 0 : change);
		CPU_REMCLOCK = 1;
		if (CPU_TYPE == CPUTYPE_V30) v30c();
		else i286c();
		if (word && CPU_TYPE != CPUTYPE_V30 && address - segment == 0xffff) {
			if (I286_CS != GP_SEG || I286_IP != 0 || I286_SP != 0x6ffa ||
			    LOADINTELWORD(mem + SS_BASE + I286_SP) != restart ||
			    LOADINTELWORD(mem + SS_BASE + I286_SP + 2) != 0x6000 ||
			    LOADINTELWORD(mem + SS_BASE + I286_SP + 4) != 2 ||
			    I286_DX != old_dx || LOADINTELWORD(mem + address) != original ||
			    DS_FIX != DS_BASE || SS_FIX != SS_BASE || I286_PREFIX ||
			    CPU_REMCLOCK != (load ? -24 : -22)) {
				fprintf(stderr, "16-bit fault %d, mod %u r/m %u override %u at %x\n",
				        i, mod, rm, prefix, address);
				_Exit(1);
			}
			printf("ea16-gp %d %x %x %x %x\n", i, address, restart, I286_DX, original);
			continue;
		}
		if (I286_IP != ip || I286_DX != dx || LOADINTELWORD(mem + address) != data ||
		    DS_FIX != DS_BASE || SS_FIX != SS_BASE || I286_PREFIX ||
		    CPU_REMCLOCK != (load ? -4 : -2)) {
			fprintf(stderr, "16-bit operand %d, mod %u r/m %u override %u at %x\n",
			        i, mod, rm, prefix, address);
			_Exit(1);
		}
		printf("ea16 %d %x %x %x %x\n", i, address, ip, dx, data);
	}
	CPU_STATSAVE = saved;
}

/* The one-step entry points store OF in the flag register. The main
 * loop keeps it separately between instructions. Compare its value. */
static void normalize_overflow(void)
{
	I286_OV = !!I286_OV;
	I286_FLAG &= ~O_FLAG;
}
#endif

/* Compare the whole CPU and the complete operand segment, including
 * the contiguous bytes beyond FFFFh used by unaligned word accesses.
 * The single-step decoder never takes the interpreter's run path. */
static void check_steps(const char *name, int i, UINT32 base)
{
	static UINT8 initial[0x10010];
	ProbeState start = CPU_STATSAVE;
#if !defined(CPUCORE_IA32)
	UINT8 stack[6], frame[6];
	memcpy(stack, mem + GP_FRAME, sizeof stack);
#endif
	memcpy(initial, mem + base, sizeof(initial));
#if defined(CPUCORE_IA32)
	do { exec_1step(); } while (CPU_REMCLOCK > 0);
#else
	do {
		if (CPU_TYPE == CPUTYPE_V30) v30c_step();
		else i286c_step();
	} while (CPU_REMCLOCK > 0);
	normalize_overflow();
	memcpy(frame, mem + GP_FRAME, sizeof frame);
	memcpy(mem + GP_FRAME, stack, sizeof stack);
#endif
	UINT32 ip = CPU_EIP;
	ProbeState expected = CPU_STATSAVE;
	uLong data = digest(mem + base, sizeof(initial));
	CPU_STATSAVE = start;
	memcpy(mem + base, initial, sizeof(initial));
#if defined(CPUCORE_IA32)
	exec_allstep();
#else
	if (CPU_TYPE == CPUTYPE_V30) v30c();
	else i286c();
	normalize_overflow();
#endif
	if (memcmp(&expected, &CPU_STATSAVE, sizeof(expected)) ||
#if !defined(CPUCORE_IA32)
	    memcmp(mem + GP_FRAME, frame, sizeof frame) ||
#endif
	    data != digest(mem + base, sizeof(initial))) {
		fprintf(stderr, "%s %d diverged, EIP %x/%x clocks %d/%d\n",
		        name, i, ip, CPU_EIP, expected.remainclock, CPU_REMCLOCK);
		_Exit(1);
	}
#if !defined(CPUCORE_IA32)
	if (CPU_TYPE != CPUTYPE_V30) data = crc32(data, frame, sizeof frame);
#endif
	printf("%s %d %x %d %08lx\n", name, i, CPU_EIP, CPU_REMCLOCK, data);
}

static void string_loops(int n)
{
	ProbeState saved = CPU_STATSAVE;
	for (int i = 0; i < n; ++i) {
		UINT scan = i & 1;
#if defined(CPUCORE_IA32)
		UINT addr32 = (i >> 1) & 1, wide = (i >> 2) & 1;
#else
		UINT addr32 = 0, wide = 0;
#endif
		UINT width = i & 8 ? 1 : wide ? 4 : 2;
		UINT overlap = i % 29 == 0;
		UINT32 ip = 0x4200;
		/* Exercise page and dispatch boundaries, including LOOP's
		 * displacement on the far side of a 16-bit IP wrap. */
		if (i % 7 == 0) ip = 0xffd + i % 3;
		if (i % 11 == 0) ip = 0x7ffd + i % 3;
		if (i % 13 == 0) ip = 0xfffd + i % 3;
		CPU_STATSAVE = saved;
#if defined(CPUCORE_IA32)
		CPU_STAT_PM = CPU_STAT_PAGING = CPU_TRAP = 0;
		set_code_sizes(wide, addr32);
		CPU_STAT_CS_LIMIT = wide ? 0xffffffffU : 0xffff;
#else
		I286_MSW = I286_TRAP = I286_PREFIX = I286_OV = 0;
#endif
		CPU_ADRSMASK = 0xffffff;
		ES_BASE = i % 13 ? 0x20000 : 0;
		UINT rom = !overlap && ip < 0x8000 && i % 5 == 2;
		CPU_ITFBANK = (i >> 3) & 1;
		CS_BASE = overlap ? ES_BASE : rom ? 0xf8000 : 0x60000;
		/* NOP can enter the BIOS via the visible CS, including after
		 * a self-modifying STOS at offset FFFFh. Match the cached base. */
		CPU_CS = (UINT16)(CS_BASE >> 4);
		CPU_ES = (UINT16)(ES_BASE >> 4);
		CPU_EIP = ip;
		CPU_FLAG = (random_word() & 0xd5) | 2 | (i % 5 ? 0 : D_FLAG);
		CPU_REMCLOCK = i < 512 ? i + 1 : 1 + random_word() % 3200;
		CPU_ECX = i % 17 ? 16 + random_word() % 320 : i % 3;
		CPU_EDI = !ES_BASE ? 0x450 : !addr32 && i % 3 == 0 ? 0xffd0 + (i & 31) : 0x1800 + (i & 7);
		CPU_EAX = random_word();
		if (scan) {
			UINT equal = (i % 3 == 1) ? 330 : random_word() % 129;
			UINT32 value = CPU_EAX;
			for (UINT j = 0, di = CPU_EDI; j <= equal; ++j, di += width) {
				if (j == equal) value ^= 1;
				memcpy(mem + ES_BASE + (addr32 ? di : di & 0xffff), &value, width);
			}
		}
		if (overlap) {
			/* Overwrite the loop with NOPs. The following iteration
			 * must observe the modified opcode, even in a long slice. */
			CPU_EDI = ip;
			CPU_EAX = wide ? 0x90909090U : 0x9090;
			CPU_FLAG &= ~D_FLAG;
			width = 1;
			scan = 0;
		}
		UINT8 code[] = {(scan ? 0xae : 0xaa) + (width != 1), scan ? 0xe1 : 0xe2, 0xfd, 0xeb, 0xfe};
		for (UINT j = 0; j < sizeof(code); ++j) {
			UINT32 addr = CS_BASE + ((ip + j) & (wide ? 0xffffffffU : 0xffff));
			if (rom && addr < 0x100000 && CPU_ITFBANK) addr += VRAM_STEP;
			mem[addr] = code[j];
		}
#if !defined(CPUCORE_IA32)
		word_fault_target();
#endif
		check_steps("strings", i, ES_BASE);
	}
	CPU_STATSAVE = saved;
}

#if defined(CPUCORE_IA32)
/* In real mode the decoder can fetch past a cached CS limit, but a
 * taken short branch still checks the target. The fault must be raised
 * on the first LOOP, after exactly one string operation. */
static void short_loop_limit(int scan)
{
	I386STAT saved = CPU_STATSAVE;
	CPU_STAT_PM = CPU_STAT_PAGING = CPU_STAT_SS32 = CPU_TRAP = 0;
	set_code_sizes(0, 0);
	CPU_IDTR_LIMIT = 0x3ff;
	CPU_IDTR_BASE = 0;
	CPU_CS = 0x6000;
	CS_BASE = 0x60000;
	CPU_SS = 0x3000;
	SS_BASE = 0x30000;
	CPU_ES = 0x2000;
	ES_BASE = 0x20000;
	CPU_ESP = 0x4000;
	CPU_DI = 0x2200;
	CPU_CX = 48;
	CPU_AL = 0x3d;
	CPU_FLAG = 2;
	CPU_STAT_CS_LIMIT = 0x11ff;
	CPU_EIP = 0x1200;
	CPU_REMCLOCK = 1024;
	UINT8 code[] = {scan ? 0xae : 0xaa, scan ? 0xe1 : 0xe2, 0xfd, 0xeb, 0xfe};
	memcpy(mem + CS_BASE + CPU_EIP, code, sizeof(code));
	memset(mem + ES_BASE + CPU_DI, scan ? 0x3d : 0, 48);
	if (sigsetjmp(exec_1step_jmpbuf, 0) == 0) {
		exec_allstep();
		fprintf(stderr, "No fault on real-mode LOOP past the code limit\n");
		_Exit(1);
	}
	if (CPU_STAT_PREV_EXCEPTION != 13 || CPU_DI != 0x2201 || CPU_CX != 48 ||
	    mem[0x22200] != 0x3d || mem[0x22201] != (scan ? 0x3d : 0)) {
		fprintf(stderr, "Wrong fault boundary on real-mode LOOP, scan=%d vector=%u DI=%x CX=%x\n",
		        scan, (unsigned)CPU_STAT_PREV_EXCEPTION, CPU_DI, CPU_CX);
		_Exit(1);
	}
	CPU_STATSAVE = saved;
}

static void stack_runs(int n)
{
	I386STAT saved = CPU_STATSAVE;
	for (int i = 0; i < n; ++i) {
		UINT wide = i & 1, alternate = !!(i & 2);
		UINT width = wide ^ alternate ? 4 : 2;
		CPU_STATSAVE = saved;
		CPU_STAT_PM = CPU_STAT_PAGING = CPU_TRAP = 0;
		CPU_STAT_SS32 = !!(i & 4);
		set_code_sizes(wide, wide);
		CPU_STAT_CS_LIMIT = wide ? 0xffffffffU : 0xffff;
		CPU_ADRSMASK = 0xffffff;
		CS_BASE = 0x70000;
		SS_BASE = 0x30000;
		CPU_CS = 0x7000;
		CPU_SS = 0x3000;
		CPU_EIP = i % 3 ? 0x1800 : 0xff0 + (i & 15);
		CPU_FLAG = (random_word() & 0x8d5) | 2;
		CPU_REMCLOCK = 1 + random_word() % 108;
		for (UINT j = 0; j < 8; ++j) CPU_REGS_DWORD(j) = random_word();
		if (CPU_STAT_SS32) CPU_ESP = 0x2000 + (i & 63);
		else CPU_SP = i & 31;
		UINT8 *p = mem + CS_BASE + CPU_EIP;
		*p++ = 0xb8 + (i & 3);
		UINT32 value = random_word();
		memcpy(p, &value, wide ? 4 : 2);
		p += wide ? 4 : 2;
		*p++ = 0x50 + (i % 8);
		if (alternate) *p++ = 0x66;
		*p++ = 0xe8;
		UINT8 *disp = p;
		p += width;
		*p++ = 0x40;
		*p++ = 0x58 + (i % 8);
		*p++ = i % 3 ? 0x70 + ((i / 8) & 15) : 0xe0 + ((i / 8) & 3);
		*p++ = 1;
		*p++ = 0x4b;
		*p++ = 0xeb;
		*p++ = 0xfe;
		value = (UINT32)(p - disp - width);
		memcpy(disp, &value, width);
		*p++ = 6 + ((i / 16) & 3) * 8;
		*p++ = 0x5b;
		if (i & 8) {
			/* Adjust the return address past the one-byte INC. */
			if (alternate) *p++ = 0x66;
			*p++ = 0x5a;
			if (alternate) *p++ = 0x66;
			*p++ = 0x42;
			if (alternate) *p++ = 0x66;
			*p++ = 0x52;
		}
		if (alternate) *p++ = 0x66;
		*p++ = i & 16 ? 0xc2 : 0xc3;
		*p++ = (UINT8)(random_word() & 31);
		*p = 0;
		check_steps("stack", i, SS_BASE);
	}
	CPU_STATSAVE = saved;
}

static UINT poll_reads;
static REG8 IOINPCALL changing_status(UINT port)
{
	return port ^ (++poll_reads * 9);
}

/* Use single stepping as an independent oracle for slice boundaries.
 * In particular the slice may end just after IN, when AL must include
 * horizontal sync and the flags still come from the preceding TEST. */
static void polling(int n)
{
	_GDC original = gdc;
	_NEVENT events = g_nevent;
	I386STAT start = CPU_STATSAVE;
	for (int i = 0; i < n; ++i) {
		UINT port = i & 1 ? 0x60 : 0xa0;
		UINT dx = (i >> 1) & 1;
		UINT taken = (i >> 2) & 1;
		UINT size = dx ? 5 : 6;
		UINT ip = (i % 11 == 7) ? 0xfffb + random_word() % 5 : 0x1200;
		UINT8 code[] = {0xe4, (UINT8)port, (i & 8) ? 0x24 : 0xa8,
		                i % 13 == 5 ? 0x40 : 0x20, (UINT8)(0x74 + taken),
		                (UINT8)-size, 0xeb, 0xfe};
		if (dx) code[1] = 0xec;
		CPU_STATSAVE = start;
		UINT rom = ip == 0x1200 && i % 3 == 1;
		UINT base = rom ? 0xf8000 : 0x60000;
		UINT page = rom && CPU_ITFBANK ? VRAM_STEP : 0;
		for (UINT j = 0; j < size + 2; ++j)
			mem[base + page + ((ip + j) & 0xffff)] = code[j + dx];
		CPU_STAT_PM = CPU_STAT_PAGING = CPU_TRAP = 0;
		set_code_sizes(0, 0);
		CPU_STAT_CS_LIMIT = 0xffff;
		CS_BASE = base;
		CPU_CS = (UINT16)(base >> 4);
		CPU_EIP = ip;
		CPU_EAX = random_word();
		CPU_DX = port;
		CPU_FLAG = (random_word() & 0x8d5) | 2;
		CPU_BASECLOCK = 4096;
		CPU_REMCLOCK = 1 + (i < 512 ? (UINT)i : random_word() % 4000);
		g_nevent.readyevents = i % 29 != 13;
		g_nevent.level[0] = NEVENT_FLAMES;
		g_nevent.item[NEVENT_FLAMES].clock = i % 3 ? 4096 : random_word() % 5000;
		gdc = original;
		gdc.rasterclock = 17 + random_word() % 400;
		gdc.hsyncclock = gdc.rasterclock / 3;
		gdc.vsync = (taken ^ (i % 7 == 1)) << 5;
		gdc.s_drawing = (i & 16) ? 8 : 0;
		GDCDATA channel = port == 0x60 ? &gdc.m : &gdc.s;
		channel->cnt = i % 17 == 0;
		channel->rcv = 0;
		channel->fifo[0] = 0;
		channel->snd = i & 32 ? 1 : 0;
		/* A replacement handler can change on every read. */
		if (i == n * 7 / 8) {
			IOINP replacement = changing_status;
			iocore_attachsysinpex(0x60, 0xff, &replacement, 1);
			iocore_attachsysinpex(0xa0, 0xff, &replacement, 1);
		}
		I386STAT init = CPU_STATSAVE;
		_GDC input = gdc;
		poll_reads = 0;
		do { exec_1step(); } while (CPU_REMCLOCK > 0);
		I386STAT expected = CPU_STATSAVE;
		_GDC output = gdc;
		UINT reads = poll_reads;
		CPU_STATSAVE = init;
		gdc = input;
		poll_reads = 0;
		exec_allstep();
		if ((i >= n * 7 / 8 && !reads) ||
		    memcmp(&expected, &CPU_STATSAVE, sizeof(expected)) ||
		    memcmp(&output, &gdc, sizeof(gdc)) || poll_reads != reads) {
			fprintf(stderr, "GDC polling diverged at %d, EIP %x/%x AL %x/%x clocks %d/%d reads %u/%u\n",
			        i, expected.cpu_regs.eip.d, CPU_EIP, expected.cpu_regs.reg[0].b.l,
			        CPU_AL, expected.remainclock, CPU_REMCLOCK, reads, poll_reads);
			_Exit(1);
		}
		printf("poll %d %08x %02x %04x %d %u\n", i, CPU_EIP, CPU_AL, REAL_FLAGREG, CPU_REMCLOCK, poll_reads);
	}
	CPU_STATSAVE = start;
	gdc = original;
	g_nevent = events;
	gdc_bind();
}
#endif

static uLong recording_digest(const char *path, UINT frames)
{
	FILE *file = fopen(path, "rb");
	UINT8 block[4096];
	size_t n, bytes = 0;
	uLong crc = 0;
	if (!file) _Exit(1);
	while ((n = fread(block, 1, sizeof(block), file)) != 0) {
		crc = crc32(crc, block, (uInt)n);
		bytes += n;
	}
	int ok = feof(file) && bytes == 44 + frames * 4;
	fclose(file);
	if (!ok) {
		fprintf(stderr, "Unexpected WAV length %zu for %u frames\n", bytes, frames);
		_Exit(1);
	}
	return crc;
}

static void pcm_queue(int n)
{
	struct pcm_test t = {0};
	/* Match the host block size and reserve at the actual test rate. */
	t.capacity = np2a_sound_liveness_frames() / 2;
	UINT chunk = t.capacity - soundcfg.rate * SOUNDRESERVE / 1000;
	t.queue = calloc(t.capacity, 2 * sizeof(SINT32));
	char path[] = "pcm-XXXXXX";
	int fd = mkstemp(path);
	if (fd < 0 || close(fd) || !t.queue || !chunk || chunk > t.capacity) _Exit(1);
	for (int i = 0; i < n; i++) {
		if (!(i % 37)) {
			sound_reset();
			sound_streamregist(&t, test_voice);
			t.used = 0;
		}
		if (!(i % 64)) {
			if (sound_recstart(path) != SUCCESS) _Exit(1);
			t.recorded = 0;
		}
		const UINT lengths[] = {0, 1, chunk - 1, chunk, chunk + 1, 512, 513,
		                        random_word() % 1260, t.capacity, t.capacity + 3};
		/* One emulated clock per sample for exact fill lengths. */
		soundcfg.minclock = soundcfg.clockbase = soundcfg.hzbase = 1;
		for (UINT j = 0; j <= (UINT)i % 3; j++) {
			soundcfg.lastclock = CPU_CLOCK + CPU_BASECLOCK - CPU_REMCLOCK - PICK(lengths);
			sound_sync();
		}
		const SINT32 *block = sound_pcmlock();
		/* Recording repeats the last available frame, or pads with zero.
		 * Otherwise the mixer calls test_voice for the missing frames. */
		if (sound_isrecording()) {
			while (t.used < chunk) {
				for (UINT k = 0; k < 2; k++)
					t.queue[2 * t.used + k] = t.used ? t.queue[2 * (t.used - 1) + k] : 0;
				t.used++;
			}
		}
		UINT size = chunk * 2 * sizeof(*block);
		if (!block || t.used < chunk || memcmp(block, t.queue, size)) {
			fprintf(stderr, "PCM queue differs at block %d\n", i);
			_Exit(1);
		}
		uLong pcm = digest(block, size), wav = 0;
		sound_pcmunlock(block);
		t.used -= chunk;
		memmove(t.queue, t.queue + 2 * chunk, t.used * 2 * sizeof(*block));
		if (sound_isrecording() && (i % 64 == 8 || i + 1 == n)) {
			sound_recstop();
			wav = recording_digest(path, t.recorded);
		}
		printf("pcm %d %u %u %08lx %08lx\n", i, t.sequence, t.used, pcm, wav);
	}
	sound_reset();
	free(t.queue);
	unlink(path);
}

#if defined(CPUCORE_IA32)
/* Ignore implementation-defined segment padding in the register digest. */
static void clean_reserved(I386STAT *s)
{
	for (int j = 0; j < CPU_SEGREG_NUM; ++j) s->cpu_stat.sreg[j].u.seg.d_pad = 0;
}

/* Compare the CPU, the full planar image, dirty map, EGC shifter and
 * a subsequent source-only ROP against the ordinary PC-98 bus. Exercise
 * ambiguous map and shifter states as well as long, eligible fills. */
__attribute__((visibility("default"))) void probe_ia32_egc(int samples)
{
	static const unsigned planes[] = {VRAM_B, VRAM_R, VRAM_G, VRAM_E};
	I386STAT saved = CPU_STATSAVE;
	if (sigsetjmp(exec_1step_jmpbuf, 0)) {
		fprintf(stderr, "Unexpected EGC exception at %04x:%08x\n", CPU_CS, CPU_EIP);
		_Exit(1);
	}
	for (int i = 0; i < samples; ++i) {
		CPU_STATSAVE = saved;
		CPU_STAT_PM = CPU_STAT_PAGING = CPU_STAT_SS32 = CPU_TRAP = 0;
		set_code_sizes(0, 0);
		CPU_STAT_CS_LIMIT = 0xffff;
		CPU_CS = 0x6000;
		CS_BASE = 0x60000;
		CPU_EIP = 0x700;
		unsigned reverse = (i >> 1) & 1, dword = i & 1, wide = (i >> 2) & 1;
		unsigned variant = (i / 8) % 16;
		unsigned off = random_word() & 0x7fe;
		off += reverse ? 0x6000 : 0x800;
		unsigned target = PICK(planes);
		if (variant == 8) off |= 1;
		if (variant == 9) {
			target = VRAM_R;
			off = reverse ? 0x8000 + (off & 30) : 0x7fe0 + (off & 30);
		}
		CPU_ES = target >> 4;
		ES_BASE = target;
		CPU_FLAG = 2 | (reverse ? D_FLAG : 0);
		CPU_ECX = (wide ? 0 : 0x11110000) | (variant == 10 ? (i / 128) % 7 : 32 + random_word() % 1024);
		CPU_EDI = (wide ? 0 : 0x49da0000) | off;
		CPU_EAX = random_word();
		CPU_REMCLOCK = variant == 11 ? 1 + random_word() % 40 : 100 + random_word() % 24000;
		UINT8 *code = mem + CS_BASE + CPU_EIP;
		if (wide) *code++ = 0x67;
		if (dword) *code++ = 0x66;
		*code++ = (i & 0x80) ? 0xf2 : 0xf3;
		*code++ = 0xab;
		*code++ = 0xeb;
		*code = 0xfe;
		egc_reset(NULL);
		egc.access = random_word() & 15;
		egc.mask.w = variant < 3 ? 0xffff : variant == 3 ? 0 : random_word();
		if (variant == 4) egc.ope = 0x200;   /* pattern capture */
		if (variant == 5) egc.sft = 0x1000;  /* reverse shift */
		if (variant == 6) egc.leng = 31;
		if (variant == 7) egc.ope = 0x1000;
		if (variant == 12) egc.sft = 0x42;
		egcshift();
		gdcs.access = (i >> 8) & 1;
		gdcs.grphdisp = random_word() & 3;
		vramop.operate = ((i & 0x80) ? 10 : 14) | gdcs.access;
		memm_vram(variant == 13 ? gdcs.access : vramop.operate);
		MEMWAIT_VRAM = random_word() % 8;
		MEMWAIT_GRCG = random_word() % 32;
		memset(vramupdate, random_word() & 3, sizeof(vramupdate));
		if (variant == 14) egc_writebyte(VRAM_R, (REG8)random_word());
		exec_allstep();
		I386STAT state = CPU_STATSAVE;
		clean_reserved(&state);
		_EGC latch = egc;
		latch.inptr = latch.outptr = NULL;
		uLong crc = digest(mem + VRAM_B, 3 * 32768);
		crc = crc32(crc, mem + VRAM_E, 32768);
		crc = crc32(crc, mem + VRAM1_B, 3 * 32768);
		crc = crc32(crc, mem + VRAM1_E, 32768);
		printf("egc-fill %d %x %d %08lx %08lx %08lx %08lx %u %td %td", i, CPU_EIP, CPU_REMCLOCK,
		       digest(&state, sizeof(state)), crc, digest(vramupdate, sizeof(vramupdate)),
		       digest(&latch, sizeof(latch)), gdcs.grphdisp, egc.inptr - egc.buf, egc.outptr - egc.buf);
		egc.ope = 0x08f0; /* copy the hidden source, without shifting in new data */
		egc.access = 0;
		egc.mask.w = egc.srcmask.w = 0xffff;
		egc_writeword(VRAM_B, 0);
		for (int p = 0; p < 4; ++p) {
			UINT16 value;
			memcpy(&value, mem + planes[p] + (gdcs.access ? VRAM_STEP : 0), 2);
			printf(" %04x", value);
		}
		putchar('\n');
	}
	CPU_STATSAVE = saved;
}

static void flat_paging(unsigned path)
{
	CPU_STAT_PM = CPU_STAT_SS32 = 1;
	CPU_STAT_PAGING = path != 0;
	CPU_STAT_WP = path == 3 ? 16 : 0;
	CPU_TRAP = CPU_STAT_VM86 = 0;
	CPU_CR0 = 1 | (path ? 0x80000000u : 0) | (path == 3 ? 0x10000 : 0);
	CPU_STAT_PDE_BASE = CPU_CR3 = 0x40000;
	CPU_CR4 = 0;
	set_code_sizes(1, 1);
	CPU_STAT_CS_LIMIT = 0xffffffffu;
	CPU_CS = 8;
	CPU_SS = CPU_DS = 16;
	CPU_STAT_CPL = path == 1 ? 3 : 0;
	CPU_STAT_USER_MODE = path == 1 ? CPU_PAGE_USER_MODE : 0;
	CPU_ADRSMASK = 0xffffff;
	CS_BASE = SS_BASE = DS_BASE = 0;
	for (unsigned j = 1; j <= 3; ++j) {
		descriptor_t *d = &CPU_STAT_SREG(j);
		d->valid = 1;
		d->flag = CPU_DESC_FLAG_READABLE | CPU_DESC_FLAG_WRITABLE | CPU_DESC_FLAG_WHOLEADR;
		d->u.seg.limit = 0xffffffffu;
	}
	for (unsigned j = 0; j < 5; ++j) {
		/* Supervisor writes to a read-only mapping are allowed at WP=0. */
		UINT32 pte = (0x60000 + (j % 4) * 4096) | (path == 2 ? 0x61 : 0x67);
		memcpy(mem + 0x41180 + j * 4, &pte, 4);
	}
	tlb_update_access_flags();
	tlb_flush_all();
}

/* A reference that reads a complete element before any byte of
 * its write, even when different linear mappings overlap. Compare
 * bytes, clock, restart IP and remaining count independently of the
 * reference and optimised builds, then compare their CPU and page-table state. */
__attribute__((visibility("default"))) void probe_ia32_reppages(int samples)
{
	I386STAT saved = CPU_STATSAVE;
	static UINT8 initial[65536], expected[65536];
	for (unsigned j = 0; j < sizeof(initial); j++) initial[j] = random_word();
	UINT32 pde = 0x41067;
	memcpy(mem + 0x40000, &pde, 4);
	if (sigsetjmp(exec_1step_jmpbuf, 0)) {
		fprintf(stderr, "Unexpected REP fault at %04x:%08x, CR2=%08x\n", CPU_CS, CPU_EIP, CPU_CR2);
		_Exit(1);
	}
	for (int i = 0; i < samples; ++i) {
		CPU_STATSAVE = saved;
		unsigned path = 1 + i % 3, width = 1u << (i / 3 % 3);
		int move = (i / 9) & 1, short_index = (i / 18) & 1;
		flat_paging(path);
		CPU_ES = 24;
		CPU_ES_DESC = CPU_DS_DESC;
		DS_BASE = 0x10000;
		ES_BASE = 0x18000;
		CPU_EIP = 0x60000;
		CPU_EFLAG = (random_word() & 0xd5) | 2;
		CPU_EAX = random_word();
		unsigned mapping[16];
		unsigned layout = i / 36 % 6;
		for (unsigned j = 0; j < 16; ++j) {
			unsigned slot = j;
			if (layout == 1 || layout == 3) slot &= 7;
			if (layout == 2 || layout == 3) slot ^= (j & 4) ? 3 : 0;
			if (layout == 4 && j >= 8) slot = (j + 1) & 7;
			if (layout == 5) slot = random_word() & 15;
			mapping[j] = slot << 12;
			UINT32 pte = (0x10000 + mapping[j]) | (path == 2 ? 1 : 7);
			memcpy(mem + 0x41040 + j * 4, &pte, 4);
		}
		memcpy(mem + 0x10000, initial, sizeof(initial));
		memcpy(expected, initial, sizeof(expected));
		unsigned warm = i % 7 < 4 ? 0xffff : random_word();
		for (unsigned j = 0; j < 16; ++j) {
			if (!(warm & (1u << j))) continue;
			if (j < 8) (void)cpu_vmemoryread(CPU_DS_INDEX, j << 12);
			else cpu_vmemorywrite(CPU_ES_INDEX, (j - 8) << 12, initial[mapping[j]]);
		}
		unsigned si = 0x1ff8 + (random_word() & 15);
		unsigned di = si + (random_word() & 31) - 15;
		unsigned count = 1 + random_word() % (0x5f00 / width);
		unsigned cost = move ? 5 : 3;
		int clock = 5 + (int)(cost * count);
		if (i % 5 == 1) clock = 1 + random_word() % clock;
		/* Never enter an unrelated instruction after the last transfer. */
		if (i % 5 == 2) clock = 1 + random_word() % (clock < 17 ? clock : 17);
		if (i % 5 == 3 && !short_index) count = UINT32_MAX;
		unsigned done = clock <= 5 ? 1 : 1 + (clock - 6) / cost;
		if (done > count) done = count;
		for (unsigned k = 0; k < done * width; k += width) {
			UINT32 v = CPU_EAX;
			if (move) {
				for (unsigned b = 0; b < width; ++b) {
					unsigned off = si + k + b;
					((UINT8 *)&v)[b] = expected[mapping[off >> 12] + (off & 4095)];
				}
			}
			for (unsigned b = 0; b < width; ++b) {
				unsigned off = di + k + b;
				expected[mapping[8 + (off >> 12)] + (off & 4095)] = ((UINT8 *)&v)[b];
			}
		}
		UINT8 *p = mem + 0x60000;
		if (short_index) *p++ = 0x67;
		if (width == 2) *p++ = 0x66;
		*p++ = i & 1 ? 0xf3 : 0xf2;
		*p++ = (move ? 0xa4 : 0xaa) + (width != 1);
		UINT32 high = short_index ? 0x91340000 : 0;
		CPU_ESI = high | si;
		CPU_EDI = high | di;
		CPU_ECX = high | count;
		CPU_REMCLOCK = clock;
		exec_allstep();
		if (CPU_EIP != (count == done ? (UINT32)(p - mem) : 0x60000) ||
		    CPU_REMCLOCK != clock - 5 - (int)(cost * done) ||
		    CPU_ESI != high + si + (move ? done * width : 0) ||
		    CPU_EDI != high + di + done * width || CPU_ECX != high + count - done ||
		    memcmp(expected, mem + 0x10000, sizeof(expected))) {
			fprintf(stderr, "REP %d width=%u move=%d done=%u/%u EIP=%x CX=%x SI=%x DI=%x clock=%d\n",
			        i, width, move, done, count, CPU_EIP, CPU_ECX, CPU_ESI, CPU_EDI, CPU_REMCLOCK);
			_Exit(1);
		}
		I386STAT actual = CPU_STATSAVE;
		clean_reserved(&actual);
		printf("rep-pages %d %x %d %08lx %08lx %08lx\n", i, CPU_EIP, CPU_REMCLOCK,
		       digest(&actual, sizeof(actual)), digest(mem + 0x10000, sizeof(initial)), digest(mem + 0x41040, 64));
	}
	CPU_STATSAVE = saved;
	tlb_update_access_flags();
	tlb_flush_all();
}
#endif

__attribute__((visibility("default"))) void probe(int samples)
{
	if (samples > 0) {
#if defined(CPUCORE_IA32)
		short_loop_limit(0);
		short_loop_limit(1);
		/* These tests enter the decoder directly, outside ia32().
		 * Never let a bad test jump back into a stale exception frame. */
		if (sigsetjmp(exec_1step_jmpbuf, 0)) {
			fprintf(stderr, "Unexpected guest exception in CPU probe at %04x:%08x\n", CPU_CS, CPU_EIP);
			_Exit(1);
		}
#endif
		transfers(samples, 0);
		/* The two PC-9801 CPUs share exactly the same renderer. */
#if !defined(CPUCORE_IA32)
		if (CPU_TYPE != CPUTYPE_V30)
#endif
		{
			palettes(samples, 0);
			planes(samples);
		}
#if defined(SUPPORT_PC9821)
		palettes(samples, 1);
		packed(samples);
#endif
		transfers(samples, 1);
		comparisons(samples);
		integer_instructions(samples, 0);
		integer_instructions(samples, 1);
		upper_memory(samples);
		pcm_queue(samples);
		string_loops(samples);
#if defined(CPUCORE_IA32)
		instruction_runs(samples, 0);
		instruction_runs(samples, 1);
		stack_runs(samples);
		device_operands(samples);
		polling(samples);
#else
		addresses16(samples);
#endif
	} else if (!samples) {
		report_frame();
	} else {
		printf("memory %08lx %08lx\n", digest(mem, 0x200000), digest(CPU_EXTMEM, CPU_EXTMEMSIZE));
	}
}
