#include	<compiler.h>
#include	<cpucore.h>
#include	<i286c/i286c.h>
#include	<i286c/v30patch.h>
#include	<pccore.h>
#include	<io/iocore.h>
#include	<mem/dmax86.h>
#include	<i286c/i286c.mcr>
#if defined(ENABLE_TRAP)
#include "trap/steptrap.h"
#endif
#if defined(SUPPORT_ASYNC_CPU)
#include <timing.h>
#include <nevent.h>
#include	<sound/sound.h>
#include	<sound/beep.h>
#include	<sound/fmboard.h>
#include	<sound/soundrom.h>
#include	<cbus/mpu98ii.h>
#endif



	I286CORE	i286core;

/* Format the native V30 or real-mode 286 word at the guest boundary. */
UINT16 i286c_visible_flags(UINT16 value) {

	return (UINT16)((value & 0x0fd5) | ((CPU_TYPE & CPUTYPE_V30) ? 0xf002 : 2));
}

const UINT8 iflags[512] = {					// Z_FLAG, S_FLAG, P_FLAG
			0x44, 0x00, 0x00, 0x04, 0x00, 0x04, 0x04, 0x00,
			0x00, 0x04, 0x04, 0x00, 0x04, 0x00, 0x00, 0x04,
			0x00, 0x04, 0x04, 0x00, 0x04, 0x00, 0x00, 0x04,
			0x04, 0x00, 0x00, 0x04, 0x00, 0x04, 0x04, 0x00,
			0x00, 0x04, 0x04, 0x00, 0x04, 0x00, 0x00, 0x04,
			0x04, 0x00, 0x00, 0x04, 0x00, 0x04, 0x04, 0x00,
			0x04, 0x00, 0x00, 0x04, 0x00, 0x04, 0x04, 0x00,
			0x00, 0x04, 0x04, 0x00, 0x04, 0x00, 0x00, 0x04,
			0x00, 0x04, 0x04, 0x00, 0x04, 0x00, 0x00, 0x04,
			0x04, 0x00, 0x00, 0x04, 0x00, 0x04, 0x04, 0x00,
			0x04, 0x00, 0x00, 0x04, 0x00, 0x04, 0x04, 0x00,
			0x00, 0x04, 0x04, 0x00, 0x04, 0x00, 0x00, 0x04,
			0x04, 0x00, 0x00, 0x04, 0x00, 0x04, 0x04, 0x00,
			0x00, 0x04, 0x04, 0x00, 0x04, 0x00, 0x00, 0x04,
			0x00, 0x04, 0x04, 0x00, 0x04, 0x00, 0x00, 0x04,
			0x04, 0x00, 0x00, 0x04, 0x00, 0x04, 0x04, 0x00,
			0x80, 0x84, 0x84, 0x80, 0x84, 0x80, 0x80, 0x84,
			0x84, 0x80, 0x80, 0x84, 0x80, 0x84, 0x84, 0x80,
			0x84, 0x80, 0x80, 0x84, 0x80, 0x84, 0x84, 0x80,
			0x80, 0x84, 0x84, 0x80, 0x84, 0x80, 0x80, 0x84,
			0x84, 0x80, 0x80, 0x84, 0x80, 0x84, 0x84, 0x80,
			0x80, 0x84, 0x84, 0x80, 0x84, 0x80, 0x80, 0x84,
			0x80, 0x84, 0x84, 0x80, 0x84, 0x80, 0x80, 0x84,
			0x84, 0x80, 0x80, 0x84, 0x80, 0x84, 0x84, 0x80,
			0x84, 0x80, 0x80, 0x84, 0x80, 0x84, 0x84, 0x80,
			0x80, 0x84, 0x84, 0x80, 0x84, 0x80, 0x80, 0x84,
			0x80, 0x84, 0x84, 0x80, 0x84, 0x80, 0x80, 0x84,
			0x84, 0x80, 0x80, 0x84, 0x80, 0x84, 0x84, 0x80,
			0x80, 0x84, 0x84, 0x80, 0x84, 0x80, 0x80, 0x84,
			0x84, 0x80, 0x80, 0x84, 0x80, 0x84, 0x84, 0x80,
			0x84, 0x80, 0x80, 0x84, 0x80, 0x84, 0x84, 0x80,
			0x80, 0x84, 0x84, 0x80, 0x84, 0x80, 0x80, 0x84,
			0x45, 0x01, 0x01, 0x05, 0x01, 0x05, 0x05, 0x01,
			0x01, 0x05, 0x05, 0x01, 0x05, 0x01, 0x01, 0x05,
			0x01, 0x05, 0x05, 0x01, 0x05, 0x01, 0x01, 0x05,
			0x05, 0x01, 0x01, 0x05, 0x01, 0x05, 0x05, 0x01,
			0x01, 0x05, 0x05, 0x01, 0x05, 0x01, 0x01, 0x05,
			0x05, 0x01, 0x01, 0x05, 0x01, 0x05, 0x05, 0x01,
			0x05, 0x01, 0x01, 0x05, 0x01, 0x05, 0x05, 0x01,
			0x01, 0x05, 0x05, 0x01, 0x05, 0x01, 0x01, 0x05,
			0x01, 0x05, 0x05, 0x01, 0x05, 0x01, 0x01, 0x05,
			0x05, 0x01, 0x01, 0x05, 0x01, 0x05, 0x05, 0x01,
			0x05, 0x01, 0x01, 0x05, 0x01, 0x05, 0x05, 0x01,
			0x01, 0x05, 0x05, 0x01, 0x05, 0x01, 0x01, 0x05,
			0x05, 0x01, 0x01, 0x05, 0x01, 0x05, 0x05, 0x01,
			0x01, 0x05, 0x05, 0x01, 0x05, 0x01, 0x01, 0x05,
			0x01, 0x05, 0x05, 0x01, 0x05, 0x01, 0x01, 0x05,
			0x05, 0x01, 0x01, 0x05, 0x01, 0x05, 0x05, 0x01,
			0x81, 0x85, 0x85, 0x81, 0x85, 0x81, 0x81, 0x85,
			0x85, 0x81, 0x81, 0x85, 0x81, 0x85, 0x85, 0x81,
			0x85, 0x81, 0x81, 0x85, 0x81, 0x85, 0x85, 0x81,
			0x81, 0x85, 0x85, 0x81, 0x85, 0x81, 0x81, 0x85,
			0x85, 0x81, 0x81, 0x85, 0x81, 0x85, 0x85, 0x81,
			0x81, 0x85, 0x85, 0x81, 0x85, 0x81, 0x81, 0x85,
			0x81, 0x85, 0x85, 0x81, 0x85, 0x81, 0x81, 0x85,
			0x85, 0x81, 0x81, 0x85, 0x81, 0x85, 0x85, 0x81,
			0x85, 0x81, 0x81, 0x85, 0x81, 0x85, 0x85, 0x81,
			0x81, 0x85, 0x85, 0x81, 0x85, 0x81, 0x81, 0x85,
			0x81, 0x85, 0x85, 0x81, 0x85, 0x81, 0x81, 0x85,
			0x85, 0x81, 0x81, 0x85, 0x81, 0x85, 0x85, 0x81,
			0x81, 0x85, 0x85, 0x81, 0x85, 0x81, 0x81, 0x85,
			0x85, 0x81, 0x81, 0x85, 0x81, 0x85, 0x85, 0x81,
			0x85, 0x81, 0x81, 0x85, 0x81, 0x85, 0x85, 0x81,
			0x81, 0x85, 0x85, 0x81, 0x85, 0x81, 0x81, 0x85};


// ----

#if !defined(MEMOPTIMIZE)
	UINT8	_szpflag16[0x10000];
#endif

#if !defined(MEMOPTIMIZE) || (MEMOPTIMIZE < 2)
	UINT8	*_reg8_b53[256];
	UINT8	*_reg8_b20[256];
#endif
#if !defined(MEMOPTIMIZE) || (MEMOPTIMIZE < 2)
	UINT16	*_reg16_b53[256];
	UINT16	*_reg16_b20[256];
#endif

const I286OP *i286c_run_table(const I286OP *source);
static const I286OP *i286_run = i286op;

void i286c_initialize(void) {

#if !defined(MEMOPTIMIZE) || (MEMOPTIMIZE < 2)
	UINT	i;
#endif
	i286_run = i286c_run_table(i286op);

#if !defined(MEMOPTIMIZE) || (MEMOPTIMIZE < 2)
	for (i=0; i<0x100; i++) {
		int pos;
#if defined(BYTESEX_LITTLE)
		pos = ((i & 0x20)?1:0);
#else
		pos = ((i & 0x20)?0:1);
#endif
		pos += ((i >> 3) & 3) * 2;
		_reg8_b53[i] = ((UINT8 *)&I286_REG) + pos;
#if defined(BYTESEX_LITTLE)
		pos = ((i & 0x4)?1:0);
#else
		pos = ((i & 0x4)?0:1);
#endif
		pos += (i & 3) * 2;
		_reg8_b20[i] = ((UINT8 *)&I286_REG) + pos;
#if !defined(MEMOPTIMIZE) || (MEMOPTIMIZE < 2)
		_reg16_b53[i] = ((UINT16 *)&I286_REG) + ((i >> 3) & 7);
		_reg16_b20[i] = ((UINT16 *)&I286_REG) + (i & 7);
#endif
	}
#endif

#if !defined(MEMOPTIMIZE)
	for (i=0; i<0x10000; i++) {
		REG8 f;
		UINT bit;
		f = P_FLAG;
		for (bit=0x80; bit; bit>>=1) {
			if (i & bit) {
				f ^= P_FLAG;
			}
		}
		if (!i) {
			f |= Z_FLAG;
		}
		if (i & 0x8000) {
			f |= S_FLAG;
		}
		_szpflag16[i] = f;
	}
#endif
#if !defined(MEMOPTIMIZE) || (MEMOPTIMIZE < 2)
	i286cea_initialize();
#endif
	/* A later DIP switch reset or state load can select V30 even
	 * when this instance initially booted as an i286. */
	v30cinit();
	ZeroMemory(&i286core, sizeof(i286core));
}

void i286c_deinitialize(void) {

	if (CPU_EXTMEM) {
		_MFREE(CPU_EXTMEM);
		CPU_EXTMEM = NULL;
		CPU_EXTMEMSIZE = 0;
	}
}

static void i286c_initreg(void) {

	I286_CS = 0xf000;
	CS_BASE = 0xf0000;
	I286_IP = 0xfff0;
	I286_ADRSMASK = 0xfffff;
}

void i286c_reset(void) {
	/* pccore_set selected the CPU before calling CPU_RESET. */
	UINT8 type = CPU_TYPE;
	ZeroMemory(&i286core.s, sizeof(i286core.s));
	CPU_TYPE = type;
#if defined(VAEG_FIX)
	if (type == CPUTYPE_V30) {
		v30c_initreg();
		return;
	}
#endif
	i286c_initreg();
}

void i286c_shut(void) {

	ZeroMemory(&i286core.s, offsetof(I286STAT, cpu_type));
	i286c_initreg();
}

void i286c_setextsize(UINT32 size) {

	if (CPU_EXTMEMSIZE != size) {
		UINT8 *extmem;
		extmem = CPU_EXTMEM;
		if (extmem != NULL) {
			_MFREE(extmem);
			extmem = NULL;
		}
		if (size != 0) {
			extmem = (size <= (UINT32)(~0) - 16) ? (UINT8 *)_MALLOC(size + 16, "EXTMEM") : NULL;
		}
		if (extmem != NULL) {
			CPU_EXTMEM = extmem;
			CPU_EXTMEMSIZE = size;
			CPU_EXTMEMBASE = CPU_EXTMEM - 0x100000;
			CPU_EXTLIMIT16 = MIN(size + 0x100000, 0xf00000);
#if defined(CPU_EXTLIMIT)
			CPU_EXTLIMIT = size + 0x100000;
#endif
		}
		else {
			CPU_EXTMEM = NULL;
			CPU_EXTMEMSIZE = 0;
			CPU_EXTMEMBASE = NULL;
			CPU_EXTLIMIT16 = 0;
#if defined(CPU_EXTLIMIT)
			CPU_EXTLIMIT = 0;
#endif
		}
	}
	i286core.e.ems[0] = mem + 0xc0000;
	i286core.e.ems[1] = mem + 0xc4000;
	i286core.e.ems[2] = mem + 0xc8000;
	i286core.e.ems[3] = mem + 0xcc000;
}

void i286c_setemm(UINT frame, UINT32 addr) {

	UINT8	*ptr;

	frame &= 3;
	if (addr < USE_HIMEM) {
		ptr = mem + addr;
	}
	else if ((addr - 0x100000 + 0x4000) <= CPU_EXTMEMSIZE) {
		ptr = CPU_EXTMEM + (addr - 0x100000);
	}
	else {
		ptr = mem + 0xc0000 + (frame << 14);
	}
	i286core.e.ems[frame] = ptr;
}


/* This decision belongs to the instruction being dispatched, not
 * to the TF value that POPF or IRET installs for its successor. It
 * never spans a dispatch or enters a saved state. */
static UINT8 step_due;
static void i286c_traced_op(void);

void i286c_inhibit_step(void) {

	step_due = 0;
}

void CPUCALL i286c_intnum(UINT vect, REG16 IP) {

const UINT8	*ptr;

	if (vect < 0x10) TRACEOUT(("i286c_intnum - %.2x", vect));
	REGPUSH0(i286c_visible_flags(REAL_FLAGREG))
	REGPUSH0(I286_CS)
	REGPUSH0(IP)

	I286_FLAG &= ~(T_FLAG | I_FLAG);
	I286_TRAP = 0;
	step_due = 0;

	ptr = mem + (vect * 4);
	I286_IP = LOADINTELWORD(ptr+0);				// real mode!
	I286_CS = LOADINTELWORD(ptr+2);				// real mode!
	CS_BASE = I286_CS << 4;
	I286_WORKCLOCK(20);
}

void CPUCALL i286c_interrupt(REG8 vect) {

	UINT	op;
const UINT8	*ptr;

	op = i286_memoryread(I286_IP + CS_BASE);
	if (op == 0xf4) {							// hlt
		I286_IP++;
	}
	REGPUSH0(i286c_visible_flags(REAL_FLAGREG))
	REGPUSH0(I286_CS)
	REGPUSH0(I286_IP)

	I286_FLAG &= ~(T_FLAG | I_FLAG);
	I286_TRAP = 0;
	step_due = 0;

	ptr = mem + (vect * 4);
	I286_IP = LOADINTELWORD(ptr + 0);			// real mode!
	I286_CS = LOADINTELWORD(ptr + 2);			// real mode!
	CS_BASE = I286_CS << 4;
	I286_WORKCLOCK(20);
}

#if defined(__aarch64__) && defined(__clang__) && !defined(NP2_MEMORY_ASM)
REG8 i286c_upper_read8(UINT32 addr);
#else
#define i286c_upper_read8 memp_read8
#endif

/* Inline the direct part of memp_read8 for opcode and operand fetch.
 * Keep the argument single-evaluation (it can be a decoded address). */
static inline REG8 i286_read_byte(UINT32 addr) {
	if (addr < I286_MEMREADMAX) {
		return mem[addr];
	}
	return i286c_upper_read8(addr);
}
#undef i286_memoryread
#define i286_memoryread(a) i286_read_byte(a)

#if defined(__aarch64__) && defined(__clang__) && defined(BYTESEX_LITTLE) && \
    !defined(DEBUG) && !defined(ENABLE_TRAP)
#define I286_REGISTER_PAIR
#if !defined(NP2_MEMORY_ASM)
BOOL i286c_hma_enabled(void);
#endif

static inline BOOL i286c_ram_pair(UINT32 addr) {
	if (addr < I286_MEMREADMAX - 1) return TRUE;
#if !defined(NP2_MEMORY_ASM)
	return addr >= 0x100000 && addr < USE_HIMEM &&
	       ((addr + 1) & 0x7fff) && i286c_hma_enabled();
#else
	return FALSE;
#endif
}

static inline UINT i286c_byte_index(UINT reg) {
	/* AL/CL/DL/BL are even bytes, AH/CH/DH/BH the neighbouring odd bytes. */
	return ((reg & 3) << 1) + (reg >> 2);
}

/* These register forms have no data bus cycles. Read both operands
 * before writing either alias. Use the flags and clocks of i286c_mn.c. */
static inline void i286c_binary(UINT op, UINT modrm) {
	UINT8 *regs = (UINT8 *)&I286_REG;
	UINT di = modrm & 7;
	UINT si = (modrm >> 3) & 7;
	if (op & 2) {
		di = (modrm >> 3) & 7;
		si = modrm & 7;
	}
	UINT dst, src, res;
	I286_WORKCLOCK(2);
	if (op & 1) {
		UINT8 *out = regs + di * 2;
		UINT8 *in = regs + si * 2;
		dst = LOADINTELWORD(out);
		src = LOADINTELWORD(in);
		switch (op & 0xfc) {
		case 0x00: ADDWORD(res, dst, src); break;
		case 0x08: ORWORD(dst, src); res = dst; break;
		case 0x10: ADCWORD(res, dst, src); break;
		case 0x18: SBBWORD(res, dst, src); break;
		case 0x20: ANDWORD(dst, src); res = dst; break;
		case 0x28: SUBWORD(res, dst, src); break;
		case 0x30: XORWORD(dst, src); res = dst; break;
		case 0x84: ANDWORD(dst, src); return; /* TEST */
		case 0x88: res = src; break; /* MOV */
		default:   SUBWORD(res, dst, src); return; /* CMP */
		}
		STOREINTELWORD(out, res);
	} else {
		UINT8 *out = regs + i286c_byte_index(di);
		UINT8 *in = regs + i286c_byte_index(si);
		dst = *out;
		src = *in;
		switch (op & 0xfc) {
		case 0x00: ADDBYTE(res, dst, src); break;
		case 0x08: ORBYTE(dst, src); res = dst; break;
		case 0x10: ADCBYTE(res, dst, src); break;
		case 0x18: SBBBYTE(res, dst, src); break;
		case 0x20: ANDBYTE(dst, src); res = dst; break;
		case 0x28: SUBBYTE(res, dst, src); break;
		case 0x30: XORBYTE(dst, src); res = dst; break;
		case 0x84: ANDBYTE(dst, src); return; /* TEST */
		case 0x88: res = src; break; /* MOV */
		default:   SUBBYTE(res, dst, src); return; /* CMP */
		}
		*out = (UINT8)res;
	}
}
#endif

/* Enter only with no single-step trap or DMA. Keep the supplied table
 * for all prefix handlers and CPU-specific operations. */
void i286c_dispatch(const I286OP *table);
void i286c_dispatch(const I286OP *table) {
	UINT opcode;
#if defined(I286_REGISTER_PAIR)
	/* Carry IP and CS base across register operations. Reload both after
	 * every branch or table call, including prefixes and interrupts. */
	UINT16 ip = I286_IP;
	UINT32 base = CS_BASE;
#endif
	do {
#if defined(ENABLE_TRAP)
		steptrap(CPU_CS, CPU_IP);
#endif
#if defined(I286_REGISTER_PAIR)
		/* Read both bytes only in ordinary RAM, without wrapping IP. */
		UINT32 addr = base + ip;
		if (__builtin_expect(i286c_ram_pair(addr) && ip != 0xffff, 1)) {
			UINT pair = LOADINTELWORD(mem + addr);
			UINT modrm = pair >> 8;
			opcode = pair & 0xff;
			/* ADD through CMP, then MOV and TEST. Register operands only. */
			if (modrm >= 0xc0 && ((opcode & 0xc4) == 0 ||
			    (opcode & 0xfc) == 0x88 || (opcode & 0xfe) == 0x84)) {
				ip += 2;
				I286_IP = ip;
				i286c_binary(opcode, modrm);
				continue;
			}
			I286_IP = ip + 1;
		} else
#endif
		{
			GET_PCBYTE(opcode);
		}
#if defined(I286_REGISTER_PAIR)
		/* _hlt consumes the time slice and waits at the same IP. */
		if (opcode == 0xf4) {
			I286_IP--;
			I286_REMCLOCK = -1;
			return;
		}
#endif
		/* Both CPUs use the same i286c_mn.c handlers here. */
		if (opcode == 0xe2) {
			I286_CX--;
			if (!I286_CX) JMPNOP(4) else JMPSHORT(8)
		} else if ((opcode & 0xfe) == 0x74) {
			if (!!(I286_FLAGL & Z_FLAG) == (opcode & 1)) JMPNOP(3)
			else JMPSHORT(7)
		} else {
			table[opcode]();
		}
#if defined(I286_REGISTER_PAIR)
		ip = I286_IP;
		base = CS_BASE;
#endif
	} while (I286_REMCLOCK > 0);
}

void i286c(void) {

	UINT	opcode;

	if (I286_TRAP) {
		do {
#if defined(ENABLE_TRAP)
			steptrap(CPU_CS, CPU_IP);
#endif
			i286c_traced_op();
			dmax86();
		} while(I286_REMCLOCK > 0);
	}
	else if (dmac.working) {
		do {
#if defined(ENABLE_TRAP)
			steptrap(CPU_CS, CPU_IP);
#endif
			GET_PCBYTE(opcode);
			i286op[opcode]();
			dmax86();
		} while(I286_REMCLOCK > 0);
	}
//#if defined(SUPPORT_ASYNC_CPU)
//	else if(np2cfg.asynccpu){
//		int firstflag = 1;
//		UINT timing;
//		UINT lcflag = 0;
//		SINT32 oldremclock = CPU_REMCLOCK;
//		static int remclock_mul = 1000;
//		int remclockb = 0;
//		int remclkcnt = 0x100;
//		int repflag = 0;
//		static int latecount = 0;
//		static int latecount2 = 0;
//		static int hltflag = 0;
//#define LATECOUNTER_THRESHOLD	6
//#define LATECOUNTER_THRESHOLDM	6
//		int realclock = 0;
//
//		if(latecount2==0){
//			if(latecount > 0){
//				//latecount--;
//			}else if (latecount < 0){
//				latecount++;
//			}
//		}
//		latecount2 = (latecount2+1) & 0x1fff;
//
//		do {
//#if defined(ENABLE_TRAP)
//			steptrap(CPU_CS, CPU_IP);
//#endif
//			GET_PCBYTE(opcode);
//			i286op[opcode]();
//			
//			// 非同期CPU処理
//			realclock = 0;
//			if(CPU_REMCLOCK >= 0 && !realclock && (remclkcnt > 0x7)){
//				remclkcnt = 0;
//				firstflag = 0;
//				timing = timing_getcount_baseclock();
//				if(timing!=0){
//					if(!asynccpu_fastflag && !asynccpu_lateflag){
//						if(remclock_mul < 100000) {
//							latecount++;
//							if(latecount > +LATECOUNTER_THRESHOLD){
//								if(pccore.multiple > 2){
//									if(pccore.multiple > 40){
//										pccore.multiple-=3;
//									}else if(pccore.multiple > 20){
//										pccore.multiple-=2;
//									}else{
//										pccore.multiple-=1;
//									}
//									pccore.realclock = pccore.baseclock * pccore.multiple;
//		
//									sound_changeclock();
//									beep_changeclock();
//									mpu98ii_changeclock();
//									keyboard_changeclock();
//									mouseif_changeclock();
//									gdc_updateclock();
//								}
//
//								latecount = 0;
//							}
//						}
//						asynccpu_lateflag = 1;
//					}
//					CPU_REMCLOCK = 0;
//					break;
//				}else{
//					if(!hltflag && !asynccpu_lateflag && g_nevent.item[NEVENT_FLAMES].proc==screendisp && g_nevent.item[NEVENT_FLAMES].clock <= CPU_BASECLOCK){
//						//CPU_REMCLOCK = 10000;
//						//oldremclock = CPU_REMCLOCK;
//						if(!asynccpu_fastflag){
//							latecount--;
//							if(latecount < -LATECOUNTER_THRESHOLDM){
//								if(pccore.multiple < np2cfg.multiple){
//									pccore.multiple+=1;
//									pccore.realclock = pccore.baseclock * pccore.multiple;
//		
//									sound_changeclock();
//									beep_changeclock();
//									mpu98ii_changeclock();
//									keyboard_changeclock();
//									mouseif_changeclock();
//									gdc_updateclock();
//
//									latecount = 0;
//								}
//							}
//							asynccpu_fastflag = 1;
//						}
//					}
//					firstflag = 1;
//				}
//			}
//			remclkcnt++;
//		} while(I286_REMCLOCK > 0);
//	}
//#endif
	else {
		i286c_dispatch(i286_run);
	}
}

#if defined(I286_REGISTER_PAIR) && !defined(SUPPORT_MULTITHREAD) && !defined(SUPPORT_ASYNC_CPU)
#define I286_PLAIN_LOOP
#if !defined(NP2_MEMORY_ASM)
const UINT8 *i286c_loop_code(UINT32 address);
#endif
UINT32 MEMCALL mem_string_loop(UINT32 pc, UINT32 addr, UINT32 n,
                               UINT width, UINT32 value, BOOL scan);

/* Called only for the first opcode in normal execution. In particular
 * segment overrides, REP, single stepping and DMA use the original
 * tables. The opcode fetch has already advanced IP by one. */
static void i286c_string_loop(UINT op) {
	UINT16 ip = (UINT16)(I286_IP - 1);
	UINT32 pc = CS_BASE + ip;
	UINT width = (op & 1) + 1;
	const UINT8 *code = NULL;

	if (ip <= 0xfffd && I286_REMCLOCK > 88 && I286_CX >= 16 &&
	    !(I286_MSW & 1) && !I286_PREFIX && !I286_TRAP && !dmac.working) {
		if (pc <= I286_MEMREADMAX - 3) code = mem + pc;
#if !defined(NP2_MEMORY_ASM)
		else code = i286c_loop_code(pc);
#endif
		if (code && code[0] == op && code[1] == (op & 4 ? 0xe1 : 0xe2) && code[2] == 0xfd) {
			UINT32 n = (0xffffU - I286_DI) / width;
			/* Run the last valid comparison normally. A word
			 * at ffff can fault before it replaces the flags. */
			if (op == 0xaf && (I286_DI & 1) && n) --n;
			if (n >= I286_CX) n = I286_CX - 1;
			n = mem_string_loop(pc, ES_BASE + I286_DI, n, width, I286_AX, op & 4);
			I286_DI += n * width;
			I286_CX -= n;
		}
	}
	i286op[op]();
}

static void loop_stosb(void) { i286c_string_loop(0xaa); }
static void loop_stosw(void) { i286c_string_loop(0xab); }
static void loop_scasb(void) { i286c_string_loop(0xae); }
static void loop_scasw(void) { i286c_string_loop(0xaf); }
#endif

/* Only these four normal handlers pay to look for a loop. Rebuild
 * the V30 copy after patching its table, and keep any CPU-specific
 * handler for either instruction. */
const I286OP *i286c_run_table(const I286OP *source) {
#if defined(I286_PLAIN_LOOP)
	static I286OP tables[2][256];
	static const I286OP loops[] = {loop_stosb, loop_stosw, loop_scasb, loop_scasw};
	static const UINT8 codes[] = {0xaa, 0xab, 0xae, 0xaf};
	I286OP *dest = tables[source != i286op];
	memcpy(dest, source, sizeof(tables[0]));
	for (UINT i = 0; i < 4; ++i) {
		UINT op = codes[i], branch = op & 4 ? 0xe1 : 0xe2;
		if (source[op] == i286op[op] && source[branch] == i286op[branch])
			dest[op] = loops[i];
	}
	return dest;
#else
	return source;
#endif
}

void i286c_step(void) {

	UINT	opcode;

	I286_OV = I286_FLAG & O_FLAG;
	I286_FLAG &= ~(O_FLAG);

	if (I286_TRAP && !(CPU_TYPE & CPUTYPE_V30)) {
		i286c_traced_op();
	}
	else {
		GET_PCBYTE(opcode);
		i286op[opcode]();
	}

	I286_FLAG &= ~(O_FLAG);
	if (I286_OV) {
		I286_FLAG |= (O_FLAG);
	}
	dmax86();
}

static void i286c_traced_op(void) {

	UINT opcode;
	step_due = I286_TRAP;
	GET_PCBYTE(opcode);
	i286op[opcode]();
	/* The external interrupt path would advance past an unexecuted HLT. */
	if (step_due) {
		i286c_intnum(1, I286_IP);
	}
}


// ---- test

#if defined(I286C_TEST)
UINT8 BYTESZPF(UINT r) {

	if (r & (~0xff)) {
		TRACEOUT(("BYTESZPF bound error: %x", r));
	}
	return(iflags[r & 0xff]);
}

UINT8 BYTESZPCF(UINT r) {

	if (r & (~0x1ff)) {
		TRACEOUT(("BYTESZPCF bound error: %x", r));
	}
	return(iflags[r & 0x1ff]);
}

UINT8 WORDSZPF(UINT32 r) {

	UINT8	f1;
	UINT8	f2;

	if (r & (~0xffff)) {
		TRACEOUT(("WORDSZPF bound error: %x", r));
	}
	f1 = _szpflag16[r & 0xffff];
	f2 = iflags[r & 0xff] & P_FLAG;
	f2 += (r)?0:Z_FLAG;
	f2 += (r >> 8) & S_FLAG;
	if (f1 != f2) {
		TRACEOUT(("word flag error: %.2x %.2x", f1, f2));
	}
	return(f1);
}

UINT8 WORDSZPCF(UINT32 r) {

	UINT8	f1;
	UINT8	f2;

	if ((r & 0xffff0000) && (!(r & 0x00010000))) {
		TRACEOUT(("WORDSZPCF bound error: %x", r));
	}
	f1 = (r >> 16) & 1;
	f1 += _szpflag16[LOW16(r)];

	f2 = iflags[r & 0xff] & P_FLAG;
	f2 += (LOW16(r))?0:Z_FLAG;
	f2 += (r >> 8) & S_FLAG;
	f2 += (r >> 16) & 1;

	if (f1 != f2) {
		TRACEOUT(("word flag error: %.2x %.2x", f1, f2));
	}
	return(f1);
}
#endif

