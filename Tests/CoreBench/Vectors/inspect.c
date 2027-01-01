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
static UINT16 guest_flags(void)
{
	I286STAT saved = i286core.s;
	UINT16 word = LOADINTELWORD(mem + 0x10000);
	I286_SS = 0x1000;
	SS_FIX = SS_BASE = 0x10000;
	I286_SP = 2;
	i286op[0x9c]();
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

#if defined(CPUCORE_IA32) && defined(NP2A_VECTOR_RAM)
/* While replaying an isolated instruction, reads see the open bus and
 * writes are absorbed. Track count, DX, width and direction, including
 * any premature access before the first failing INS or OUTS element. */
static unsigned fault_active, io_kind, io_port, io_count, io_data;
int vectors_io(unsigned port, unsigned kind, unsigned data)
{
	if (!fault_active) return 0;
	if (port != io_port || (io_kind && kind != io_kind)) io_kind = 15;
	else io_kind = kind;
	io_count++;
	if (kind & 8) io_data = (io_data ^ data) * 16777619u;
	return 1;
}

/* Stop after the first fault has pushed its real-mode frame. The
 * normal board loop can already be executing the handler on return.
 * Match the Darwin jump-buffer API of the pinned exception.c. */
static uint32_t fault_step(void)
{
	CPU_IDTR_BASE = 0;
	CPU_IDTR_LIMIT = 0x3ff;
	CPU_STAT_EXCEPTION_COUNTER_CLEAR();
	CPU_STATSAVE.cpu_stat.backout_sp = 0;
	for (unsigned i = 0; i < 6; i++) CPU_STAT_SREG(i).u.seg.limit = 0xffff;
	switch (_setjmp(exec_1step_jmpbuf)) {
	case 0:
		exec_1step();
		return 256; /* ordinary return, including an explicit INT */
	case 1:
		return CPU_STAT_PREV_EXCEPTION;
	default:
		return 257; /* triple fault or CPU panic */
	}
}
#endif

#if defined(CPUCORE_IA32)
__attribute__((visibility("default"))) int vectors_ia32(int extended)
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
	extern int vectors_i286_ram(void);
	if (!full_flags || vectors_i286_ram()) return 1;
	static UINT8 expected[0x110000];
#elif defined(CPUCORE_IA32) && defined(NP2A_VECTOR_RAM)
	extern int vectors_ram_bus(void);
	if (!extended || vectors_ram_bus()) return 1;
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
#if defined(CPUCORE_IA32) && defined(NP2A_VECTOR_RAM)
		fault_active = extended == 2;
		io_count = io_kind = 0;
		io_port = r[20] & 65535;
		io_data = 2166136261u;
		if (fault_active) {
			CPU_STAT_HLT = 0;
			CPU_EFLAG |= r[9] & I_FLAG;
			CPU_CR0 = (CPU_CR0 & ~CPU_CR0_TS) | ((r[20] & 0x10000) ? CPU_CR0_TS : 0);
		}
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
#if defined(NP2A_VECTOR_RAM)
			if (extended == 2) {
				clocks = fault_step(); /* vector replaces cycle count */
				/* The injected HLT can follow a second execution of
				 * a branch into itself. Only allow the two recorded
				 * instruction forms, and at most one extra step. */
				if (clocks == 256 && CPU_CS == r[10] &&
				    (((r[20] & 0x20000) && CPU_EIP == r[8]) ||
				     ((r[20] & 0x40000) && CPU_EIP == r[8] + 1))) {
					clocks = fault_step();
					break;
				}
				/* The rig appends a HLT. When the tested instruction
				 * ends at FFFF, the subsequent fetch itself faults.
				 * Only perform that fetch with a proven out-of-limit
				 * EIP, never execute a sentinel or a branch target. */
				if (clocks == 256 && CPU_CS == r[10] && CPU_EIP == 0x10000 &&
				    CPU_STAT_CS_LIMIT == 0xffff) {
					clocks = fault_step();
					break;
				}
				if (clocks != 256 || CPU_CS != r[10]) break;
				/* A repeated string can make progress before the
				 * fault. Resume only if still at this instruction. */
				/* A missed fault on a long string must be reported
				 * without executing billions of excess iterations. */
				if (++restarts > 65536) break;
				continue;
			}
#endif
			CPU_EXEC();
#else
			if (v30) v30c();
			else i286c();
#endif
			clocks += budget - CPU_REMCLOCK;
			if (++restarts > 65537) return 1;
		} while (r[17] && CPU_EIP == r[8]);

#if defined(CPUCORE_IA32) && defined(NP2A_VECTOR_RAM)
		if (fault_active) r[20] = 0;
#endif
		if (port_reads != (r[20] >> 16) ||
		    (port_reads && port_number != ((r[20] >> 8) & 255))) {
			fprintf(stderr, "Unexpected port read at IP %x\n", r[8]);
			return 1;
		}

#if defined(CPUCORE_IA32)
		UINT overflow = CPU_OV;
#else
		UINT overflow = I286_OV;
		const int extended = full_flags;
#endif
		UINT flags = (CPU_FLAG & 0x4d5) | (overflow ? 0x800 : 0);
#if !defined(CPUCORE_IA32)
		if (full_flags) flags = guest_flags();
#endif
		uint32_t result[] = {
			CPU_EAX, CPU_EBX, CPU_ECX, CPU_EDX, CPU_ESI, CPU_EDI, CPU_EBP, CPU_ESP,
			CPU_EIP, flags,
#if defined(CPUCORE_IA32)
			CPU_CS, CPU_DS, CPU_ES, CPU_SS, CPU_FS, CPU_GS,
#else
			CPU_CS, CPU_DS, CPU_ES, CPU_SS,
#endif
			clocks
		};
		size_t values = sizeof(result);
		if (!extended) {
			result[10] = clocks;
			values = 11 * sizeof(uint32_t);
		}
#if defined(CPUCORE_IA32) && defined(NP2A_VECTOR_RAM)
		if (fault_active) result[9] |= CPU_FLAG & I_FLAG;
#endif
		if (!fwrite(result, values, 1, stdout)) return 1;
#if defined(CPUCORE_IA32) && defined(NP2A_VECTOR_RAM)
		if (fault_active) {
			uint32_t io[] = {
				(io_count << 4) | io_kind, io_data,
				!!CPU_STAT_HLT | ((CPU_CR0 & CPU_CR0_TS) ? 2u : 0u)
			};
			fault_active = 0;
			if (!fwrite(&io, sizeof(io), 1, stdout)) return 1;
		}
#endif
		/* Compare the entire selected RAM window, including addresses
		 * where the recording did not expect any write. Return every
		 * discrepancy so a shared mismatch cannot mask a new one. */
		if (memcmp(mem, expected, sizeof(expected))) {
			enum { page = 4096 };
			_Static_assert(sizeof(expected) % page == 0, "use whole pages");
			for (uint32_t pos = 0; pos < sizeof(expected); pos += page) {
				if (!memcmp(mem + pos, expected + pos, page)) continue;
				for (uint32_t addr = pos; addr < pos + page; addr++) {
					if (mem[addr] == expected[addr]) continue;
					uint32_t diff = (addr << 8) | mem[addr];
					if (!fwrite(&diff, sizeof(diff), 1, stdout)) return 1;
				}
			}
		}
		const uint32_t end = UINT32_MAX;
		if (!fwrite(&end, sizeof(end), 1, stdout)) return 1;
	}
	return ferror(stdin) || !feof(stdin);
}
