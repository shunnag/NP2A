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
#include <i386c/ia32/cpu.h>
#include <i386c/ia32/ia32.mcr>

#if defined(__APPLE__) && !defined(SUPPORT_IA32_HAXM) && !defined(SUPPORT_WAB_NPDISP)
/* exec_1step_jmpbuf only handles synchronous guest exceptions and
 * panics on the emulation thread. On Darwin, saving the signal mask
 * and alternate stack on every CPU time slice takes two system calls. */
#undef siglongjmp
#define siglongjmp(buf, value) _longjmp(buf, value)
#undef sigsetjmp
#define sigsetjmp(buf, mask) _setjmp(buf)
#endif


#include <pccore.h>
#if defined(NP2A_RS)
#include <rs_mp.h>
#endif
#include <io/iocore.h>
#include <mem/dmax86.h>
#include <bios/bios.h>
#include <sound/soundrom.h>

#include <ia32/instructions/fpu/fp.h>

#if defined(SUPPORT_IA32_HAXM)
#include <i386hax/haxfunc.h>
#include <i386hax/haxcore.h>
#endif

void
ia32_initreg(void)
{
	int i;

	CPU_STATSAVE.cpu_inst_default.seg_base = (UINT32)-1;

	CPU_EDX = (CPU_FAMILY << 8) | (CPU_MODEL << 4) | CPU_STEPPING;
	CPU_EFLAG = 2;
	CPU_CR0 = CPU_CR0_CD | CPU_CR0_NW;
#if defined(USE_FPU)
	if(i386cpuid.cpu_feature & CPU_FEATURE_FPU){
		CPU_CR0 |= CPU_CR0_ET;	/* FPU present */
		CPU_CR0 &= ~CPU_CR0_EM;
	}else{
		CPU_CR0 |= CPU_CR0_EM | CPU_CR0_NE;
		CPU_CR0 &= ~(CPU_CR0_MP | CPU_CR0_ET);
	}
#else
	CPU_CR0 |= CPU_CR0_EM | CPU_CR0_NE;
	CPU_CR0 &= ~(CPU_CR0_MP | CPU_CR0_ET);
#endif
	CPU_MXCSR = 0x1f80;
	
#if defined(USE_TSC)
	CPU_MSR_TSC = 0;
#endif

	CPU_GDTR_BASE = 0x0;
	CPU_GDTR_LIMIT = 0xffff;
	CPU_IDTR_BASE = 0x0;
	CPU_IDTR_LIMIT = 0xffff;
	CPU_LDTR_BASE = 0x0;
	CPU_LDTR_LIMIT = 0xffff;
	CPU_TR_BASE = 0x0;
	CPU_TR_LIMIT = 0xffff;

	CPU_STATSAVE.cpu_regs.dr[6] = 0xffff1ff0;

	for (i = 0; i < CPU_SEGREG_NUM; ++i) {
		segdesc_init(i, 0, &CPU_STAT_SREG(i));
	}
	LOAD_SEGREG(CPU_CS_INDEX, 0xf000);
	CPU_STAT_CS_BASE = 0xffff0000;
	CPU_EIP = 0xfff0;
	CPU_ADRSMASK = 0x000fffff;

	tlb_init();
	fpu_initialize(1);

#if defined(USE_CPU_EIPMASK)
	CPU_EIPMASK = CPU_STATSAVE.cpu_inst_default.op_32 ? 0xffffffff : 0xffff;
#endif

#if defined(USE_CPU_MODRMPREFETCH)
	opCache = 0;
#endif
}

void
ia32reset(void)
{
	memset(&i386core.s, 0, sizeof(i386core.s));
	ia32_initreg();
#if defined(SUPPORT_IA32_HAXM)
	i386hax_resetVMCPU();
	i386haxfunc_vcpu_getREGs(&np2haxstat.state);
	i386haxfunc_vcpu_getFPU(&np2haxstat.fpustate);
	if (!np2hax.emumode)
	{
		np2haxstat.update_regs = np2haxstat.update_fpu = 0;
		// HAXMレジスタ→猫レジスタにコピー
		ia32hax_copyregHAXtoNP2();
	}
#endif
	// MMIOマップリセット
	memp_mmio_map_reset();
}

void
ia32shut(void)
{
	memset(&i386core.s, 0, offsetof(I386STAT, cpu_type));
	ia32_initreg();
#if defined(SUPPORT_IA32_HAXM)
	i386hax_resetVMCPU();
	i386haxfunc_vcpu_getREGs(&np2haxstat.state);
	i386haxfunc_vcpu_getFPU(&np2haxstat.fpustate);
	if (!np2hax.emumode)
	{
		np2haxstat.update_regs = np2haxstat.update_fpu = 0;
		// HAXMレジスタ→猫レジスタにコピー
		ia32hax_copyregHAXtoNP2();
	}
#endif
}

void
ia32a20enable(BOOL enable)
{
	UINT32 newmask = (enable) ? 0xffffffff : 0x000fffff;

	if (CPU_ADRSMASK != newmask) {
		CPU_ADRSMASK = newmask;
		tlb_flush_all();
	}
}

/* Use the cached enable pairs only for code breakpoints. Rebuild
 * them from DR7 on entry, including after loading an older state. */
static void
np2a_code_breakpoints(void)
{
	const UINT32 dr7 = CPU_DR7;
	UINT enabled = dr7 & 0xffU;
	UINT i;

	for (i = 0; i < 4; ++i) {
		if ((dr7 >> (16 + 4 * i)) & 15U)
			enabled &= ~(3U << (2 * i));
	}
	CPU_STAT_BP = (UINT8)enabled;
}

/* A fault before the first byte, not a trap after retirement.
 * The saved RF bit is clear. The handler can set it to retry. */
void
np2a_check_code_breakpoint(void)
{
	const UINT32 linear = CPU_STAT_CS_BASE + CPU_EIP;
	UINT hits = 0, i;

	if (CPU_EFLAG & RF_FLAG) return;
	for (i = 0; i < 4; ++i) {
		if ((CPU_STAT_BP & (3U << (2 * i))) && CPU_DR(i) == linear)
			hits |= 1U << i;
	}
	if (hits) {
		CPU_DR6 = (CPU_DR6 & ~15U) | hits;
		CPU_PREV_EIP = CPU_EIP;
		CPU_CLEAR_PREV_ESP();
		EXCEPTION(DB_EXCEPTION, 0);
	}
}

/* Sample TF before dispatch. A handler may re-arm it with IRET
 * inside this loop. POPF and IRET that clear TF still retire under
 * the old value. An INT entering its handler does not. */
static void
np2a_debug_step(void)
{
	const int armed = CPU_TRAP;
	if (CPU_STAT_HLT) {
		CPU_HALT();
		return;
	}
	if (CPU_STAT_BP) np2a_check_code_breakpoint();
	exec_1step();
	if (armed && (CPU_TRAP || (CPU_STAT_BP_EVENT & CPU_STAT_BP_EVENT_STEP))) {
		CPU_STAT_BP_EVENT &= ~CPU_STAT_BP_EVENT_STEP;
		CPU_DR6 |= CPU_DR6_BS;
		INTERRUPT(1, INTR_TYPE_EXCEPTION);
	}
}

//#pragma optimize("", off)
void
ia32(void)
{
	if (CPU_DR7 & 0xffU) np2a_code_breakpoints();
	switch (sigsetjmp(exec_1step_jmpbuf, 1)) {
	case 0:
#if defined(NP2A_RS)
		if (rs_apic_active && !rs_mp_enter()) return;
#endif
		break;

	case 1:
		VERBOSE(("ia32: return from exception"));
		break;

	case 2:
		VERBOSE(("ia32: return from panic"));
		return;

	default:
		VERBOSE(("ia32: return from unknown cause"));
		break;
	}
#if defined(NP2A_RS)
	if (rs_mp_id) {
		if (!CPU_TRAP && !CPU_STAT_BP) {
			exec_allstep();
		} else {
			do {
				np2a_debug_step();
			} while (CPU_REMCLOCK > 0);
		}
		return;
	}
#endif
	if (!CPU_TRAP && !CPU_STAT_BP && !dmac.working) {
		if (CPU_STAT_HLT) CPU_HALT();
		else exec_allstep();
	}else if (!CPU_TRAP && !CPU_STAT_BP) {
		do {
			if (CPU_STAT_HLT) CPU_HALT();
			else exec_1step();
			dmax86();
		} while (CPU_REMCLOCK > 0);
	}else{
		do {
			np2a_debug_step();
			dmax86();
		} while (CPU_REMCLOCK > 0);
	}

}

void
ia32_step(void)
{
	if (CPU_DR7 & 0xffU) np2a_code_breakpoints();
	switch (sigsetjmp(exec_1step_jmpbuf, 1)) {
	case 0:
		if (CPU_STAT_HLT) {
			CPU_HALT();
			if (dmac.working) dmax86();
			return;
		}
		break;

	case 1:
		VERBOSE(("ia32: return from exception"));
		break;

	case 2:
		VERBOSE(("ia32: return from panic"));
		return;

	default:
		VERBOSE(("ia32: return from unknown cause"));
		break;
	}

	do {
		np2a_debug_step();
		if (dmac.working) {
			dmax86();
		}
	} while (CPU_REMCLOCK > 0);
}
//#pragma optimize("", on)
void CPUCALL
ia32_interrupt(int vect, int soft)
{

//	TRACEOUT(("int (%x, %x) PE=%d VM=%d",  vect, soft, CPU_STAT_PM, CPU_STAT_VM86));
#if defined(SUPPORT_IA32_HAXM)
	if(np2hax.enable && !np2hax.emumode && np2hax.hVCPUDevice){
		np2haxcore.hltflag = 0;
		if(!soft){
			HAX_TUNNEL *tunnel;
			tunnel = (HAX_TUNNEL*)np2hax.tunnel.va;
			if(np2haxstat.irq_reqidx_end - np2haxstat.irq_reqidx_cur < 250){
				np2haxstat.irq_req[np2haxstat.irq_reqidx_end] = vect;
				np2haxstat.irq_reqidx_end++;
			}
			//i386haxfunc_vcpu_interrupt(vect);
		}
	}else
#endif
	{
		if (!soft) {
			INTERRUPT(vect, INTR_TYPE_EXTINTR);
		} else {
			if (CPU_STAT_PM && CPU_STAT_VM86 && CPU_STAT_IOPL < CPU_IOPL3) {
				VERBOSE(("ia32_interrupt: VM86 && IOPL < 3 && INTn"));
				EXCEPTION(GP_EXCEPTION, 0);
			}
			INTERRUPT(vect, INTR_TYPE_SOFTINTR);
		}
	}
}


/*
 * error function
 */
void
ia32_panic(const char *str, ...)
{
	extern char *cpu_reg2str(void);
	char buf[2048];
	va_list ap;

	va_start(ap, str);
	vsnprintf(buf, sizeof(buf), str, ap);
	va_end(ap);
	strcat(buf, "\n");
	strcat(buf, cpu_reg2str());
	VERBOSE(("%s", buf));

	msgbox("ia32_panic", buf);

#if defined(IA32_REBOOT_ON_PANIC)
	VERBOSE(("ia32_panic: reboot"));
	pccore_reset();
	pcstat.screendispflag = 0;
	siglongjmp(exec_1step_jmpbuf, 2);
#else
	__ASSERT(0);
	exit(1);
#endif
}

void
ia32_warning(const char *str, ...)
{
	char buf[1024];
	va_list ap;
	va_start(ap, str);
	vsnprintf(buf, sizeof(buf), str, ap);
	va_end(ap);
	strcat(buf, "\n");

	msgbox("ia32_warning", buf);
}

void
ia32_printf(const char *str, ...)
{
	char buf[1024];
	va_list ap;
	va_start(ap, str);
	vsnprintf(buf, sizeof(buf), str, ap);
	va_end(ap);
	strcat(buf, "\n");

	msgbox("ia32_printf", buf);
}


/*
 * bios call interface
 */
void
ia32_bioscall(void)
{
	UINT32 adrs;

	if (!CPU_STAT_PM || CPU_STAT_VM86) {
#if 1
		adrs = CPU_PREV_EIP + (CPU_CS << 4);
#else
		adrs = CPU_PREV_EIP + CPU_STAT_CS_BASE;
#endif
#if defined(SUPPORT_EMU_SOUNDBIOS)
		if (soundrom_biosfunc(adrs)) {
			LOAD_SEGREG(CPU_ES_INDEX, CPU_ES);
			LOAD_SEGREG(CPU_CS_INDEX, CPU_CS);
			LOAD_SEGREG(CPU_SS_INDEX, CPU_SS);
			LOAD_SEGREG(CPU_DS_INDEX, CPU_DS);
		}
		else
#endif
		if ((adrs >= 0xf8000) && (adrs < 0x100000)) {
			biosfunc(adrs);
			LOAD_SEGREG(CPU_ES_INDEX, CPU_ES);
			LOAD_SEGREG(CPU_CS_INDEX, CPU_CS);
			LOAD_SEGREG(CPU_SS_INDEX, CPU_SS);
			LOAD_SEGREG(CPU_DS_INDEX, CPU_DS);
		}
	}else{
#ifdef SUPPORT_PCI
		adrs = CPU_EIP;
		if (bios32func(adrs)) {
			/* Nothing to do */
		}
#endif
	}
}
