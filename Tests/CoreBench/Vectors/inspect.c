/*
 * Only linked into temporary test cores. Enter the normal instruction
 * loop with a short budget so the actual optimised dispatcher runs.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <compiler.h>
#include <cpucore.h>
#include <pccore.h>
#include <io/iocore.h>
#if defined(CPUCORE_IA32)
#include <ia32/cpu.h>
#else
#include <i286c.h>
#endif

/* The external rigs return fixed data on the input bus. Install
 * a test port for every immediate address and verify each read. */
static UINT port_value, port_number, port_reads;

static UINT IOINPCALL input_byte(UINT port)
{
	port_number = port;
	++port_reads;
	return port_value;
}

#if !defined(CPUCORE_IA32)
/* Read what guest software sees, including the reserved bits. Run
 * PUSHF on a private stack, then restore both the CPU and the word
 * before inspecting any changes made by the original instruction. */
static UINT16 guest_flags(int v30)
{
	I286STAT saved = i286core.s;
	UINT16 word = LOADINTELWORD(mem + 0x10000);
	I286_SS = 0x1000;
	SS_FIX = SS_BASE = 0x10000;
	I286_SP = 2;
	if (v30) {
		/* V30 has a private opcode table. Dispatch its actual PUSHF
		 * with the existing overflow latch and no pending trap. */
		UINT8 byte = mem[0x10010];
		mem[0x10010] = 0x9c;
		I286_CS = 0x1001;
		CS_BASE = 0x10010;
		I286_IP = I286_TRAP = I286_PREFIX = 0;
		I286_REMCLOCK = 1;
		v30c();
		mem[0x10010] = byte;
	} else {
		i286op[0x9c]();
	}
	UINT16 flags = LOADINTELWORD(mem + 0x10000);
	STOREINTELWORD(mem + 0x10000, word);
	i286core.s = saved;
	return flags;
}
#endif

static void load_registers(const uint32_t *r)
{
	CPU_EAX = r[0];
	CPU_EBX = r[1];
	CPU_ECX = r[2];
	CPU_EDX = r[3];
	CPU_ESI = r[4];
	CPU_EDI = r[5];
	CPU_EBP = r[6];
	CPU_ESP = r[7];
	CPU_EIP = r[8];
	CPU_CS = r[10];
	CPU_DS = r[11];
	CPU_ES = r[12];
	CPU_SS = r[13];
	CS_BASE = CPU_CS << 4;
	DS_BASE = CPU_DS << 4;
	ES_BASE = CPU_ES << 4;
	SS_BASE = CPU_SS << 4;
#if defined(CPUCORE_IA32)
	CPU_STAT_PM = CPU_STAT_PAGING = CPU_STAT_SS32 = 0;
	CPU_STATSAVE.cpu_inst_default.op_32 = 0;
	CPU_STATSAVE.cpu_inst_default.as_32 = 0;
	CPU_FS = r[14];
	CPU_GS = r[15];
	FS_BASE = CPU_FS << 4;
	GS_BASE = CPU_GS << 4;
	CPU_EFLAG = 2 | (r[9] & 0x4d5);
	CPU_OV = r[9] & 0x800;
	CPU_TRAP = 0;
#else
	DS_FIX = DS_BASE;
	SS_FIX = SS_BASE;
	I286_FLAG = 2 | (r[9] & 0x4d5);
	I286_OV = r[9] & 0x800;
	I286_TRAP = I286_PREFIX = 0;
#endif
}

#if defined(CPUCORE_IA32)
__attribute__((visibility("default"))) int vectors_ia32(void)
{
#else
__attribute__((visibility("default"))) int vectors_i286(int v30, int full_flags)
{
	if ((CPU_TYPE == CPUTYPE_V30) != v30) return 1;
#endif
	for (UINT port = 0; port < 256; ++port)
		if (iocore_attachinp(port, input_byte) != SUCCESS) return 1;
	/* Sixteen registers followed by the initial cycle budget, repeat
	 * flag, RAM list sizes and optional input request (1:port:byte). */
#if !defined(CPUCORE_IA32) && defined(NP2A_VECTOR_I286_RAM)
	extern int vectors_i286_ram(int v30);
	if (!full_flags || vectors_i286_ram(v30)) return 1;
	static UINT8 expected[0x110000];
#else
	static UINT8 expected[0xa0000];
#endif
	uint32_t r[21];
	while (fread(r, sizeof(r), 1, stdin) == 1) {
		memset(mem, 0, sizeof(expected));
		memset(expected, 0, sizeof(expected));
		port_reads = 0;
		port_value = r[20] & 255;
		load_registers(r);
#if !defined(CPUCORE_IA32)
		/* In the V30 FLAGS recordings IF varies and TF starts clear. */
		if (v30 && full_flags) I286_FLAG = (UINT16)(r[9] & ~O_FLAG);
#endif
		for (uint32_t i = 0; i < r[18]; i++) {
			uint32_t data;
			if (!fread(&data, sizeof(data), 1, stdin) || (data >> 8) >= sizeof(expected)) return 1;
			mem[data >> 8] = expected[data >> 8] = (UINT8)data;
		}
		for (uint32_t i = 0; i < r[19]; i++) {
			uint32_t data;
			if (!fread(&data, sizeof(data), 1, stdin) || (data >> 8) >= sizeof(expected)) return 1;
			expected[data >> 8] = (UINT8)data;
		}

		/* Resume a suspended REP one element at a time. An ordinary
		 * branch back to itself must still run exactly once. */
		uint32_t clocks = 0;
		unsigned restarts = 0;
		do {
			int budget = restarts ? 1 : (int)r[16];
			CPU_REMCLOCK = budget;
#if defined(CPUCORE_IA32)
			CPU_EXEC();
#else
			if (v30 && r[17] == 2) {
				/* Observe MOV SS before the next instruction in its
				 * interrupt shadow. The debugger takes OF from FLAGS. */
				I286_FLAG |= I286_OV ? O_FLAG : 0;
				v30c_step();
			} else if (v30) {
				v30c();
				if (full_flags && r[20]) {
					/* External-event inputs encode a NOP count and a
					 * vector. One NOP has already run in the core. */
					unsigned nops = r[20] >> 8;
					REG8 vector = (REG8)r[20];
					if (!nops || nops > 3 || (vector != 2 && vector != 0xff)) return 1;
					for (unsigned i = 1; i < nops; ++i) {
						clocks += budget - CPU_REMCLOCK;
						CPU_REMCLOCK = budget;
						v30c();
					}
					i286c_interrupt(vector);
				}
			} else i286c();
#endif
			clocks += budget - CPU_REMCLOCK;
			if (++restarts > 65537) return 1;
		} while (r[17] == 1 && CPU_EIP == r[8]);

		if (port_reads != (r[20] >> 16) ||
		    (port_reads && port_number != ((r[20] >> 8) & 255))) {
			fprintf(stderr, "Unexpected port read at IP %x\n", r[8]);
			return 1;
		}

#if defined(CPUCORE_IA32)
		UINT overflow = CPU_OV;
#else
		UINT overflow = I286_OV;
#endif
		UINT flags = (CPU_FLAG & 0x4d5) | (overflow ? 0x800 : 0);
#if !defined(CPUCORE_IA32)
		if (full_flags) flags = guest_flags(v30);
#endif
		uint32_t result[] = {
			CPU_EAX, CPU_EBX, CPU_ECX, CPU_EDX, CPU_ESI, CPU_EDI, CPU_EBP, CPU_ESP,
			CPU_EIP, flags,
#if !defined(CPUCORE_IA32)
			CPU_CS, CPU_DS, CPU_ES, CPU_SS,
#endif
			clocks
		};
		size_t values = sizeof(result);
#if !defined(CPUCORE_IA32)
		if (!full_flags) {
			result[10] = clocks;
			values = 11 * sizeof(uint32_t);
		}
#endif
		if (!fwrite(result, values, 1, stdout)) return 1;
		/* Compare the entire conventional RAM window, including addresses
		 * where the recording did not expect any write. Return every
		 * discrepancy so a shared mismatch cannot mask a new one. */
		if (memcmp(mem, expected, sizeof(expected))) {
			for (uint32_t addr = 0; addr < sizeof(expected); addr++) {
				if (mem[addr] == expected[addr]) continue;
				uint32_t diff = (addr << 8) | mem[addr];
				if (!fwrite(&diff, sizeof(diff), 1, stdout)) return 1;
			}
		}
		const uint32_t end = UINT32_MAX;
		if (!fwrite(&end, sizeof(end), 1, stdout)) return 1;
	}
	return ferror(stdin) || !feof(stdin);
}
