/*
 * Copyright (c) 2024 Gocaine Project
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

#include "compiler.h"
#include <string.h>

#include <math.h>
#include <float.h>

#if defined(_WIN32) && !defined(__LIBRETRO__)
#if defined(_MSC_VER) && _MSC_VER < 1800
#define isnan _isnan
#endif
#endif

#include <i386c/ia32/instructions/sse4/../../cpu.h>
#include <i386c/ia32/instructions/sse4/../../ia32.mcr>

#include <i386c/ia32/instructions/sse4/../sse/sse.h>
#include <i386c/ia32/instructions/sse4/../sse2/sse2.h>
#include <i386c/ia32/instructions/sse4/../sse3/sse3.h>
#include <i386c/ia32/instructions/sse4/../ssse3/ssse3.h>
#include <i386c/ia32/instructions/sse4/sse4_1.h>
#include <i386c/ia32/instructions/sse4/sse4_2.h>
#include <np2a_pcmp.h>

#if defined(USE_SSE4_2) && defined(USE_SSE4_1) && defined(USE_SSSE3) && defined(USE_SSE3) && defined(USE_SSE2) && defined(USE_SSE) && defined(USE_FPU)

#define CPU_SSSE3WORKCLOCK	CPU_WORKCLOCK(2)

static INLINE void
SSE4_2_check_NM_EXCEPTION(){
	// SSE4.2 Ȃ  Ȃ UD(     I y R [ h  O) 𔭐       
	if(!(i386cpuid.cpu_feature_ecx & CPU_FEATURE_ECX_SSE4_2)){
		EXCEPTION(UD_EXCEPTION, 0);
	}
	//  G ~     [ V     Ȃ UD(     I y R [ h  O) 𔭐       
	if(CPU_CR0 & CPU_CR0_EM){
		EXCEPTION(UD_EXCEPTION, 0);
	}
	//  ^ X N X C b `    NM( f o C X g p s  O) 𔭐       
	if (CPU_CR0 & CPU_CR0_TS) {
		EXCEPTION(NM_EXCEPTION, 0);
	}
}

static INLINE void
SSE4_2_setTag(void)
{
}

// mmx.c ̂ ̂Ɠ   
static INLINE void
MMX_setTag(void)
{
	int i;
	
	if(!FPU_STAT.mmxenable){
		FPU_STAT.mmxenable = 1;
		//FPU_CTRLWORD = 0x27F;
		for (i = 0; i < FPU_REG_NUM; i++) {
			FPU_STAT.tag[i] = TAG_Valid;
#ifdef SUPPORT_FPU_DOSBOX2
			FPU_STAT.int_regvalid[i] = 0;
#endif
			FPU_STAT.reg[i].ul.ext = 0xffff;
		}
	}
	FPU_STAT_TOP = 0;
	FPU_STATUSWORD &= ~0x3800;
	FPU_STATUSWORD |= (FPU_STAT_TOP&7)<<11;
}

/*
 * SSE4.2 interface
 */

//  R [ h       Ȃ ̂ł ⋭   ɋ  ʉ 
// xmm/m128 -> xmm
static INLINE void SSE_PART_GETDATA1DATA2_PD(double **data1, double **data2, double *data2buf){
	UINT32 op;
	UINT idx, sub;
	
	SSE4_2_check_NM_EXCEPTION();
	SSE4_2_setTag();
	CPU_SSSE3WORKCLOCK;
	GET_MODRM_PCBYTE((op));
	idx = (op >> 3) & 7;
	sub = (op & 7);
	*data1 = (double*)(&(FPU_STAT.xmm_reg[idx]));
	if ((op) >= 0xc0) {
		*data2 = (double*)(&(FPU_STAT.xmm_reg[sub]));
	} else {
		UINT32 maddr;
		maddr = calc_ea_dst((op));
		{
			UINT64 bits[2];
			bits[0] = cpu_vmemoryread_q(CPU_INST_SEGREG_INDEX, maddr+ 0);
			bits[1] = cpu_vmemoryread_q(CPU_INST_SEGREG_INDEX, maddr+ 8);
			memcpy(data2buf, bits, sizeof(bits));
		}
		*data2 = data2buf;
	}
}

static INLINE void SSE_PART_GETDATA1DATA2_P_UINT32(UINT32 **data1, UINT32 **data2, UINT32 *data2buf){
	SSE_PART_GETDATA1DATA2_PD((double**)data1, (double**)data2, (double*)data2buf);
}
static INLINE void SSE_PART_GETDATA1DATA2_PD_UINT64(UINT64 **data1, UINT64 **data2, UINT64 *data2buf){
	SSE_PART_GETDATA1DATA2_PD((double**)data1, (double**)data2, (double*)data2buf);
}

static INLINE void MMX_PART_GETDATA1DATA2_PD(float **data1, float **data2, float *data2buf){
	UINT32 op;
	UINT idx, sub;
	
	SSE4_2_check_NM_EXCEPTION();
	SSE4_2_setTag();
	CPU_SSSE3WORKCLOCK;
	GET_MODRM_PCBYTE((op));
	idx = (op >> 3) & 7;
	sub = (op & 7);
	*data1 = (float*)(&(FPU_STAT.reg[idx]));
	if ((op) >= 0xc0) {
		*data2 = (float*)(&(FPU_STAT.reg[sub]));
	} else {
		UINT32 maddr;
		maddr = calc_ea_dst((op));
		{
			UINT32 bits[2];
			bits[0] = cpu_vmemoryread_d(CPU_INST_SEGREG_INDEX, maddr);
			bits[1] = cpu_vmemoryread_d(CPU_INST_SEGREG_INDEX, maddr + 4);
			memcpy(data2buf, bits, sizeof(bits));
		}
		*data2 = data2buf;
	}
}

void SSE4_2_PCMPGTQ(void)
{
	int i;

	SINT64 data2buf[2];
	SINT64 *data1, *data2;
	SSE_PART_GETDATA1DATA2_PD((double**)(&data1), (double**)(&data2), (double*)data2buf);
	for(i=0;i<2;i++){
		if (data1[i] > data2[i]){
			data1[i] = 0xFFFFFFFFFFFFFFFF;
		} else {
			data1[i] = 0;
		}
	}
	TRACEOUT(("SSE4_2_PCMPGTQ"));
}

/* SSE4.2 string instructions compare two input vectors. The mask
 * destination is always XMM0, even for a distinct first register.
 * Get the immediate after all addressing bytes, before reading data. */
static INLINE void sse42_string(unsigned implicit, unsigned index)
{
	UINT32 op, offset = 0, control;
	UINT8 bytes[16];
	const UINT8 *left, *right;
	NP2APcmp result;

	SSE4_2_check_NM_EXCEPTION();
	CPU_SSSE3WORKCLOCK;
	GET_MODRM_PCBYTE((op));
	if (op < 0xc0) offset = calc_ea_dst(op);
	GET_PCBYTE((control));
	left = FPU_STAT.xmm_reg[(op >> 3) & 7].ul8;
	if (op < 0xc0) {
		UINT64 data[2];
		data[0] = cpu_vmemoryread_q(CPU_INST_SEGREG_INDEX, offset);
		data[1] = cpu_vmemoryread_q(CPU_INST_SEGREG_INDEX, offset + 8);
		memcpy(bytes, data, sizeof(bytes));
		right = bytes;
	} else {
		right = FPU_STAT.xmm_reg[op & 7].ul8;
	}
	result = np2a_pcmp(left, right, control, implicit, CPU_EAX, CPU_EDX);
	if (index) CPU_ECX = np2a_pcmp_index(result.bits, control);
	else np2a_pcmp_mask(FPU_STAT.xmm_reg[0].ul8, result.bits, control);
	CPU_FLAG = (CPU_FLAG & ~0x8d5u) | result.flags;
	CPU_OV = result.flags & O_FLAG;
}

void SSE4_2_PCMPESTRM(void) { sse42_string(0, 0); }
void SSE4_2_PCMPESTRI(void) { sse42_string(0, 1); }
void SSE4_2_PCMPISTRM(void) { sse42_string(1, 0); }
void SSE4_2_PCMPISTRI(void) { sse42_string(1, 1); }

void SSE4_2_CRC32_Gy_Eb(void)
{
	int i;

	UINT32 op;

	UINT32* out;
	UINT32 dst, madr, tmp, src;

	tmp = 0;

	GET_MODRM_PCBYTE((op));

	if (op >= 0xc0)
	{
		CPU_WORKCLOCK(21);
		src = *(reg8_b20[op]);
	}
	else
	{
		CPU_WORKCLOCK(24);
		madr = calc_ea_dst(op);
		src = cpu_vmemoryread_b(CPU_INST_SEGREG_INDEX, madr);
	}
	out = CPU_REG32_B53(op);
	tmp = *out;

	tmp ^= src;
	for(i=0;i<8;i++){
		if (tmp & 1)
		{
			tmp = (tmp >> 1) ^ 0x82f63b78;
		}else{
			tmp = (tmp >> 1);
		}
	}
	*out = (UINT32)tmp;
	TRACEOUT(("SSE4_2_CRC32_Gy_Eb"));
}

void SSE4_2_CRC32_Gy_Eb_16(void)
{
	int i;

	UINT32 op;

	UINT32* out;
	UINT32 dst, madr, tmp, src;

	tmp = 0;

	GET_MODRM_PCBYTE((op));

	if (op >= 0xc0)
	{
		CPU_WORKCLOCK(21);
		src = *(reg8_b20[op]);
	}
	else
	{
		CPU_WORKCLOCK(24);
		madr = calc_ea_dst(op);
		src = cpu_vmemoryread_b(CPU_INST_SEGREG_INDEX, madr);
	}
	out = (UINT32*)CPU_REG16_B53(op);
	tmp = *out;

	tmp ^= src;
	for (i = 0; i < 8; i++)
	{
		if (tmp & 1)
		{
			tmp = (tmp >> 1) ^ 0x82f63b78;
		}
		else
		{
			tmp = (tmp >> 1);
		}
	}
	*out = (UINT32)tmp;
	TRACEOUT(("SSE4_2_CRC32_Gy_Eb"));
}

void SSE4_2_CRC32_Gy_Ev(void)
{
	int i, j;

	UINT32 op;

	UINT32* out;
	UINT32 dst, madr, tmp, src;

	tmp = 0;

	GET_MODRM_PCBYTE((op));

	if (op >= 0xc0)
	{
		CPU_WORKCLOCK(21);
		src = *(CPU_REG32_B20(op));
	}
	else
	{
		CPU_WORKCLOCK(24);
		madr = calc_ea_dst(op);
		src = cpu_vmemoryread_d(CPU_INST_SEGREG_INDEX, madr);
	}
	out = CPU_REG32_B53(op);
	tmp = *out;

	for(j=0;j<4;j++){
		tmp ^= ((src >> (j * 8)) & 0xFF);
		for(i=0;i<8;i++){
			if (tmp & 1)
			{
				tmp = (tmp >> 1) ^ 0x82f63b78;
			}else{
				tmp = (tmp >> 1);
			}
		}
	}
	*out = (UINT32)tmp;
	TRACEOUT(("SSE4_2_CRC32_Gy_Ev"));
}

void SSE4_2_CRC32_Gy_Ev_16(void)
{
	int i, j;

	UINT32 op;

	UINT32* out;
	UINT32 dst, madr, tmp, src;

	tmp = 0;

	GET_MODRM_PCBYTE((op));

	if (op >= 0xc0)
	{
		CPU_WORKCLOCK(21);
		src = *(CPU_REG16_B20(op));
	}
	else
	{
		CPU_WORKCLOCK(24);
		madr = calc_ea_dst(op);
		src = cpu_vmemoryread_d(CPU_INST_SEGREG_INDEX, madr);
	}
	out = (UINT32*)CPU_REG16_B53(op);
	tmp = *out;

	for (j = 0; j < 2; j++)
	{
		tmp ^= ((src >> (j * 8)) & 0xFF);
		for (i = 0; i < 8; i++)
		{
			if (tmp & 1)
			{
				tmp = (tmp >> 1) ^ 0x82f63b78;
			}
			else
			{
				tmp = (tmp >> 1);
			}
		}
	}
	*out = (UINT32)tmp;
	TRACEOUT(("SSE4_2_CRC32_Gy_Ev"));
}

void SSE4_2_POPCNT_16(void)
{
	int i;

	UINT32 op;

	UINT16 *out;
	UINT32 dst, madr,tmp,src;

	if (!(i386cpuid.cpu_feature_ecx & CPU_FEATURE_ECX_POPCNT)) {
		EXCEPTION(UD_EXCEPTION, 0);
		return;
	}

	tmp = 0;

	GET_MODRM_PCBYTE((op));

	if (op >= 0xc0) {
		CPU_WORKCLOCK(21);
		src = *(CPU_REG16_B20(op));
	} else {
		CPU_WORKCLOCK(24);
		madr = calc_ea_dst(op);
		src = cpu_vmemoryread_w(CPU_INST_SEGREG_INDEX, madr);
	}

	for(i=0;i<16;i++){
		tmp += ((src>>i)&1);
	}

	CPU_WORKCLOCK(2);
	out = CPU_REG16_B53(op);
	*out = (UINT16)tmp;

	CPU_FLAG &=  ~C_FLAG;
	CPU_FLAG &=  ~Z_FLAG;
	CPU_FLAG &=  ~S_FLAG;
	CPU_FLAG &=  ~O_FLAG;
	CPU_FLAG &=  ~A_FLAG;
	CPU_FLAG &=  ~P_FLAG;
	if (tmp == 0){CPU_FLAG |=  Z_FLAG;}
}

void SSE4_2_POPCNT_32(void)
{
	int i;

	UINT32 op;

	UINT32 *out;
	UINT32 dst, madr,tmp,src;
	
	if(!(i386cpuid.cpu_feature_ecx & CPU_FEATURE_ECX_POPCNT)){
		EXCEPTION(UD_EXCEPTION, 0);
		return;
	}

	tmp = 0;

	GET_MODRM_PCBYTE((op));

	if (op >= 0xc0) {
		CPU_WORKCLOCK(21);
		src = *(CPU_REG32_B20(op));
	} else {
		CPU_WORKCLOCK(24);
		madr = calc_ea_dst(op);
		src = cpu_vmemoryread_d(CPU_INST_SEGREG_INDEX, madr);
	}

	for(i=0;i<32;i++){
		tmp += ((src>>i)&1);
	}

	CPU_WORKCLOCK(2);
	out = CPU_REG32_B53(op);
	*out = (UINT32)tmp;

	CPU_FLAG &=  ~C_FLAG;
	CPU_FLAG &=  ~Z_FLAG;
	CPU_FLAG &=  ~S_FLAG;
	CPU_FLAG &=  ~O_FLAG;
	CPU_FLAG &=  ~A_FLAG;
	CPU_FLAG &=  ~P_FLAG;
	if (tmp == 0){CPU_FLAG |=  Z_FLAG;}
}

#else

void SSE4_2_PCMPGTQ(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

void SSE4_2_PCMPESTRM(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

void SSE4_2_PCMPESTRI(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

void SSE4_2_PCMPISTRM(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

void SSE4_2_PCMPISTRI(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

void SSE4_2_CRC32_Gy_Eb(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

void SSE4_2_CRC32_Gy_Ev(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

void SSE4_2_CRC32_Gy_Eb_16(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

void SSE4_2_CRC32_Gy_Ev_16(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

void SSE4_2_POPCNT_16(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

void SSE4_2_POPCNT_32(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

#endif
