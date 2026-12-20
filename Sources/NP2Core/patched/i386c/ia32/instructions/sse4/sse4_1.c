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
#pragma GCC diagnostic ignored "-Wint-to-pointer-cast"
#pragma GCC diagnostic ignored "-Wstringop-overflow"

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

#if defined(USE_SSE4_1) && defined(USE_SSSE3) && defined(USE_SSE3) && defined(USE_SSE2) && defined(USE_SSE) && defined(USE_FPU)

#define CPU_SSSE3WORKCLOCK	CPU_WORKCLOCK(2)

static INLINE void
SSE4_1_check_NM_EXCEPTION(){
	// SSE4.1 Ȃ  Ȃ UD(     I y R [ h  O) 𔭐       
	if(!(i386cpuid.cpu_feature_ecx & CPU_FEATURE_ECX_SSE4_1)){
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
SSE4_1_setTag(void)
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


static INLINE float NEARBYINTF(float val)
{
	float floorval;
	floorval = floorf(val);
	if (val - floorval > 0.5f){
		return (floorval + 1); // 切り上げ
	}else if (val - floorval < 0.5f){
		return (floorval); // 切り捨て
	}else{
		if(floor(floorval / 2) == floorval/2){
			return (floorval); // 偶数
		}else{
			return (floorval+1); // 奇数
		}
	}
}
static INLINE float TRUNCF(float val)
{
	if(val < 0){
		return ceilf(val); // ゼロ方向への切り捨て
	}else{
		return floorf(val); // ゼロ方向への切り捨て
	}
}
static INLINE double NEARBYINT(double val)
{
	double floorval;
	floorval = floor(val);
	if (val - floorval > 0.5f){
		return (floorval + 1); // 切り上げ
	}else if (val - floorval < 0.5f){
		return (floorval); // 切り捨て
	}else{
		if(floor(floorval / 2) == floorval/2){
			return (floorval); // 偶数
		}else{
			return (floorval+1); // 奇数
		}
	}
}
static INLINE double TRUNC(double val)
{
	if(val < 0){
		return ceil(val); // ゼロ方向への切り捨て
	}else{
		return floor(val); // ゼロ方向への切り捨て
	}
}

/*
 * SSE3 interface
 */

//  R [ h       Ȃ ̂ł ⋭   ɋ  ʉ 
// xmm/m128 -> xmm
static INLINE void SSE_PART_GETDATA1DATA2_PD(double **data1, double **data2, double *data2buf){
	UINT32 op;
	UINT idx, sub;
	
	SSE4_1_check_NM_EXCEPTION();
	SSE4_1_setTag();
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
	
	SSE4_1_check_NM_EXCEPTION();
	SSE4_1_setTag();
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

#include <np2a_sse41.h>

/* Preserve the preset's existing enable checks. Fetch displacement
 * bytes before imm8. Commit flags or one complete result only after
 * all source bytes have been fetched, including on register aliases. */
static void np2a_media_op(unsigned code)
{
	UINT32 m, addr = 0, imm = 0;
	unsigned reg, seg, size = np2a_media_size(code);
	NP2AMedia x, y = {0}, mask;
	SSE4_1_check_NM_EXCEPTION();
	CPU_SSSE3WORKCLOCK;
	GET_MODRM_PCBYTE(m);
	reg = (m >> 3) & 7;
	if (m < 0xc0) addr = calc_ea_dst(m);
	else if (code == 0x2a) { EXCEPTION(UD_EXCEPTION, 0); }
	seg = CPU_INST_SEGREG_INDEX;
	if (code >= 0x100) GET_PCBYTE(imm);
	memcpy(&x, FPU_STAT.xmm_reg[reg].ul8, 16);
	if (np2a_media_extract(code)) {
		UINT32 value = np2a_media_lane(x, code, imm);
		if (m >= 0xc0) *CPU_REG32_B20(m) = value;
		else if (size == 1) cpu_vmemorywrite(seg, addr, (UINT8)value);
		else if (size == 2) cpu_vmemorywrite_w(seg, addr, (UINT16)value);
		else cpu_vmemorywrite_d(seg, addr, value);
		return;
	}
	if (m >= 0xc0) {
		if (np2a_media_insert_gpr(code)) y.d[0] = *CPU_REG32_B20(m);
		else memcpy(&y, FPU_STAT.xmm_reg[m & 7].ul8, 16);
	} else {
		if (code == 0x121) imm &= 0x3f;
		if (size == 16 && ((CPU_STAT_SREGBASE(seg) + addr) & 15)) {
			EXCEPTION(GP_EXCEPTION, 0);
		}
		if (size == 1) y.b[0] = cpu_vmemoryread(seg, addr);
		else if (size == 2) y.w[0] = cpu_vmemoryread_w(seg, addr);
		else if (size == 4) y.d[0] = cpu_vmemoryread_d(seg, addr);
		else {
			y.q[0] = cpu_vmemoryread_q(seg, addr);
			if (size == 16) y.q[1] = cpu_vmemoryread_q(seg, addr+8);
		}
	}
	if (code == 0x17) {
		CPU_FLAG = (CPU_FLAG & ~0x8d5u) | np2a_ptest(x, y);
		CPU_OV = 0;
		return;
	}
	memcpy(&mask, FPU_STAT.xmm_reg[0].ul8, 16);
	x = np2a_media_vector(x, y, mask, code, imm);
	memcpy(FPU_STAT.xmm_reg[reg].ul8, &x, 16);
}

void SSE4_1_PBLENDVB(void)
{
	np2a_media_op(0x10);
	TRACEOUT(("SSE4_1_PBLENDVB"));
}

void SSE4_1_BLENDVPS(void)
{
	np2a_media_op(0x14);
	TRACEOUT(("SSE4_1_BLENDVPS"));
}

void SSE4_1_BLENDVPD(void)
{
	np2a_media_op(0x15);
	TRACEOUT(("SSE4_1_BLENDVPD"));
}

void SSE4_1_VPTEST(void)
{
	np2a_media_op(0x17);
	TRACEOUT(("SSE4_1_VPTEST"));
}

void SSE4_1_PMOVSXBW(void)
{
	np2a_media_op(0x20);
	TRACEOUT(("SSE4_1_PMOVSXBW"));
}

void SSE4_1_PMOVSXBD(void)
{
	np2a_media_op(0x21);
	TRACEOUT(("SSE4_1_PMOVSXBD"));
}

void SSE4_1_PMOVSXBQ(void)
{
	np2a_media_op(0x22);
	TRACEOUT(("SSE4_1_PMOVSXBQ"));
}

void SSE4_1_PMOVSXWD(void)
{
	np2a_media_op(0x23);
	TRACEOUT(("SSE4_1_PMOVSXWD"));
}

void SSE4_1_PMOVSXWQ(void)
{
	np2a_media_op(0x24);
	TRACEOUT(("SSE4_1_PMOVSXWQ"));
}

void SSE4_1_PMOVSXDQ(void)
{
	np2a_media_op(0x25);
	TRACEOUT(("SSE4_1_PMOVSXDQ"));
}

void SSE4_1_PMOVZXBW(void)
{
	np2a_media_op(0x30);
	TRACEOUT(("SSE4_1_PMOVZXBW"));
}

void SSE4_1_PMOVZXBD(void)
{
	np2a_media_op(0x31);
	TRACEOUT(("SSE4_1_PMOVZXBD"));
}

void SSE4_1_PMOVZXBQ(void)
{
	np2a_media_op(0x32);
	TRACEOUT(("SSE4_1_PMOVZXBQ"));
}

void SSE4_1_PMOVZXWD(void)
{
	np2a_media_op(0x33);
	TRACEOUT(("SSE4_1_PMOVZXWD"));
}

void SSE4_1_PMOVZXWQ(void)
{
	np2a_media_op(0x34);
	TRACEOUT(("SSE4_1_PMOVZXWQ"));
}

void SSE4_1_PMOVZXDQ(void)
{
	np2a_media_op(0x35);
	TRACEOUT(("SSE4_1_PMOVZXDQ"));
}

void SSE4_1_PMULLD(void)
{
	int i;

	UINT64 tmp[4];
	UINT32 data2buf[4];
	UINT32 *data1, *data2;
	SSE_PART_GETDATA1DATA2_PD((double**)(&data1), (double**)(&data2), (double*)data2buf);
	for(i=0;i<4;i++){
		tmp[i] = data1[i] * data2[i];
		data1[i] = tmp[i];
	}
	TRACEOUT(("SSE4_1_PMULLD"));
}

void SSE4_1_PHMINPOSUW(void)
{
	int i;

	UINT16 min;
	UINT16 data2buf[8];
	UINT16 *data1, *data2;
	SSE_PART_GETDATA1DATA2_PD((double**)(&data1), (double**)(&data2), (double*)data2buf);
	min = data2[0];
	data1[1] = 7;
	for(i=0;i<7;i++){
		if (data2[i+1] < min){data1[1] = ((i+1) & 7); data1[0] = data2[i+1]; break;}
		min = data2[i+1];
	}
	for(i=2;i<8;i++){
		data1[i] = 0;
	}
	TRACEOUT(("SSE4_1_PHMINPOSUW"));
}

void SSE4_1_PMULDQ(void)
{
	int i;

	SINT64 tmp[2];
	SINT32 data2buf[4];
	SINT32 *data1, *data2;
	SSE_PART_GETDATA1DATA2_PD((double**)(&data1), (double**)(&data2), (double*)data2buf);
	for(i=0;i<2;i++){
		tmp[i] = (SINT64)data1[i * 2] * (SINT64)data2[i * 2];
		*((SINT64*)(data1 + (i * 8))) = tmp[i];
	}
	TRACEOUT(("SSE4_1_PMULDQ"));
}

void SSE4_1_PCMPEQQ(void)
{
	int i;

	UINT64 data2buf[2];
	UINT64 *data1, *data2;
	SSE_PART_GETDATA1DATA2_PD((double**)(&data1), (double**)(&data2), (double*)data2buf);
	for(i=0;i<2;i++){
		if (data1[i] == data2[i]){
			data1[i] = 0xFFFFFFFFFFFFFFFF;
		} else {
			data1[i] = 0;
		}
	}
	TRACEOUT(("SSE4_1_PCMPEQQ"));
}

void SSE4_1_MOVNTDQA(void)
{
	np2a_media_op(0x2a);
	TRACEOUT(("SSE4_1_MOVNTDQA"));
}

void SSE4_1_PACKUSDW(void)
{
	int i;

	UINT16 tmp[8];
	UINT16 data2buf[8];
	UINT16 *data1, *data2;
	SSE_PART_GETDATA1DATA2_PD((double**)(&data1), (double**)(&data2), (double*)data2buf);
	for(i=0;i<4;i++){
		tmp[i + 0] = ((*((UINT32*)(data1 + (i * 2)))) < 0) ? 0 : data1[i * 2];
		data1[i] = ((*((UINT32*)(data1 + (i * 2)))) > 0xFFFF) ? 0xFFFF : tmp[i];
	}
	for(i=0;i<4;i++){
		tmp[i + 4] = ((*((UINT32*)(data2 + (i * 2)))) < 0) ? 0 : data2[i * 2];
		data1[i] = ((*((UINT32*)(data2 + (i * 2)))) > 0xFFFF) ? 0xFFFF : tmp[i + 4];
	}
	TRACEOUT(("SSE4_1_PACKUSDW"));
}

void SSE4_1_PMINSB(void)
{
	SINT8 data2buf[16];
	SINT8 *data1, *data2;
	int i;
	
	SSE_PART_GETDATA1DATA2_PD_UINT64((UINT64**)(&data1), (UINT64**)(&data2), (UINT64*)data2buf);
	for(i=0;i<16;i++){
		data1[i] = (data1[i] < data2[i] ? data1[i] : data2[i]);
	}
	TRACEOUT(("SSE4_1_PMINSB"));
}

void SSE4_1_PMINSD(void)
{
	SINT32 data2buf[16];
	SINT32 *data1, *data2;
	int i;
	
	SSE_PART_GETDATA1DATA2_PD_UINT64((UINT64**)(&data1), (UINT64**)(&data2), (UINT64*)data2buf);
	for(i=0;i<4;i++){
		data1[i] = (data1[i] < data2[i] ? data1[i] : data2[i]);
	}
	TRACEOUT(("SSE4_1_PMINSD"));
}

void SSE4_1_PMINUW(void)
{
	UINT16 data2buf[8];
	UINT16 *data1, *data2;
	int i;
	
	SSE_PART_GETDATA1DATA2_PD_UINT64((UINT64**)(&data1), (UINT64**)(&data2), (UINT64*)data2buf);
	for(i=0;i<8;i++){
		data1[i] = (data1[i] < data2[i] ? data1[i] : data2[i]);
	}
	TRACEOUT(("SSE4_1_PMINUW"));
}

void SSE4_1_PMINUD(void)
{
	UINT32 data2buf[4];
	UINT32 *data1, *data2;
	int i;
	
	SSE_PART_GETDATA1DATA2_PD_UINT64((UINT64**)(&data1), (UINT64**)(&data2), (UINT64*)data2buf);
	for(i=0;i<4;i++){
		data1[i] = (data1[i] < data2[i] ? data1[i] : data2[i]);
	}
	TRACEOUT(("SSE4_1_PMINUD"));
}

void SSE4_1_PMAXSB(void)
{
	SINT8 data2buf[16];
	SINT8 *data1, *data2;
	int i;
	
	SSE_PART_GETDATA1DATA2_PD_UINT64((UINT64**)(&data1), (UINT64**)(&data2), (UINT64*)data2buf);
	for(i=0;i<16;i++){
		data1[i] = (data1[i] > data2[i] ? data1[i] : data2[i]);
	}
	TRACEOUT(("SSE4_1_PMAXSB"));
}

void SSE4_1_PMAXSD(void)
{
	SINT32 data2buf[4];
	SINT32 *data1, *data2;
	int i;
	
	SSE_PART_GETDATA1DATA2_PD_UINT64((UINT64**)(&data1), (UINT64**)(&data2), (UINT64*)data2buf);
	for(i=0;i<4;i++){
		data1[i] = (data1[i] > data2[i] ? data1[i] : data2[i]);
	}
	TRACEOUT(("SSE4_1_PMAXSD"));
}

void SSE4_1_PMAXUW(void)
{
	UINT16 data2buf[8];
	UINT16 *data1, *data2;
	int i;
	
	SSE_PART_GETDATA1DATA2_PD_UINT64((UINT64**)(&data1), (UINT64**)(&data2), (UINT64*)data2buf);
	for(i=0;i<8;i++){
		data1[i] = (data1[i] > data2[i] ? data1[i] : data2[i]);
	}
	TRACEOUT(("SSE4_1_PMAXUW"));
}

void SSE4_1_PMAXUD(void)
{
	UINT32 data2buf[4];
	UINT32 *data1, *data2;
	int i;
	
	SSE_PART_GETDATA1DATA2_PD_UINT64((UINT64**)(&data1), (UINT64**)(&data2), (UINT64*)data2buf);
	for(i=0;i<4;i++){
		data1[i] = (data1[i] > data2[i] ? data1[i] : data2[i]);
	}
	TRACEOUT(("SSE4_1_PMAXUW"));
}

void SSE4_1_PEXTRB(void)
{
	np2a_media_op(0x114);
	TRACEOUT(("SSE4_1_PEXTRB"));
}

void SSE4_1_PEXTRW(void)
{
	np2a_media_op(0x115);
	TRACEOUT(("SSE4_1_PEXTRW"));
}

void SSE4_1_PEXTRD(void)
{
	np2a_media_op(0x116);
	TRACEOUT(("SSE4_1_PEXTRD"));
}

void SSE4_1_PINSRB(void)
{
	np2a_media_op(0x120);
	TRACEOUT(("SSE4_1_PINSRB"));
}

void SSE4_1_PINSRW(void)
{
	UINT32 op2;
	UINT16 data2buf[8];
	UINT16 *data1, *data2;
	int i;

	UINT32 *out;

	UINT32 op;
	UINT idx, sub;

	UINT32 maddr;

	
	SSE4_1_check_NM_EXCEPTION();
	SSE4_1_setTag();
	CPU_SSSE3WORKCLOCK;
	GET_MODRM_PCBYTE((op));
	idx = (op >> 3) & 7;
	sub = (op & 7);
	data1 = (UINT16*)(&(FPU_STAT.xmm_reg[idx]));
	GET_PCBYTE((op2));
	if ((op) >= 0xc0) {
		out = CPU_REG32_B20(op);
		data1[op2&0x7] = *out;
	} else {
		maddr = calc_ea_dst((op));
		data1[op2&0x7] = cpu_vmemoryread_w(CPU_INST_SEGREG_INDEX, maddr+ 0);
	}
	TRACEOUT(("SSE4_1_PINSRW"));
}

void SSE4_1_PINSRD(void)
{
	np2a_media_op(0x122);
	TRACEOUT(("SSE4_1_PINSRD"));
}

void SSE4_1_PEXTRACTPS(void)
{
	np2a_media_op(0x117);
	TRACEOUT(("SSE4_1_PEXTRACTPS"));
}

void SSE4_1_INSERTPS(void)
{
	np2a_media_op(0x121);
	TRACEOUT(("SSE4_1_INSERTPS"));
}

void SSE4_1_DPPS(void)
{
	int i;

	float data2buf[4];
	float *data1, *data2;
	float tmpsinedcalc = 0.0f;
	UINT32 op;
	SSE_PART_GETDATA1DATA2_PD((double**)(&data1), (double**)(&data2), (double*)data2buf);

	GET_MODRM_PCBYTE((op));
	for(i=0;i<4;i++){
		if (op&(1 << (i + 4))){
			tmpsinedcalc += data1[i] * data2[i];
		}
	}
	for(i=0;i<4;i++){
		data1[i] = (op&(1 << i)) ? tmpsinedcalc : 0.0f;
	}
	TRACEOUT(("SSE4_1_DPPS"));
}

void SSE4_1_DPPD(void)
{
	int i;

	double data2buf[2];
	double *data1, *data2;
	double tmpsinedcalc = 0.0;
	UINT32 op;
	SSE_PART_GETDATA1DATA2_PD((double**)(&data1), (double**)(&data2), (double*)data2buf);

	GET_MODRM_PCBYTE((op));
	for(i=0;i<2;i++){
		if (op&(1 << (i + 4))){
			tmpsinedcalc += data1[i] * data2[i];
		}
	}
	for(i=0;i<2;i++){
		data1[i] = (op&(1 << i)) ? tmpsinedcalc : 0.0;
	}
	TRACEOUT(("SSE4_1_DPPD"));
}

void SSE4_1_MPSADBW(void)
{
	np2a_media_op(0x142);
	TRACEOUT(("SSE4_1_MPSADBW"));
}

void SSE4_1_ROUNDPS(void)
{
	int i;

	float data2buf[4];
	float *data1, *data2;
	UINT32 op;
	SSE_PART_GETDATA1DATA2_PD((double**)(&data1), (double**)(&data2), (double*)data2buf);

	GET_MODRM_PCBYTE((op));
	for(i=0;i<4;i++){
		switch ((op & 4) ? ((CPU_MXCSR >> 13) & 3) : (op & 3)){
			case 0:
				data1[i] = NEARBYINTF(data2[i]);
			break;
			case 1:
				data1[i] = floorf(data2[i]);
			break;
			case 2:
				data1[i] = ceilf(data2[i]);
			break;
			case 3:
				data1[i] = TRUNCF(data2[i]);
			break;
		}
	}
	TRACEOUT(("SSE4_1_ROUNDPS"));
}

void SSE4_1_ROUNDPD(void)
{
	int i;

	double data2buf[2];
	double *data1, *data2;
	UINT32 op;
	SSE_PART_GETDATA1DATA2_PD((double**)(&data1), (double**)(&data2), (double*)data2buf);

	GET_MODRM_PCBYTE((op));
	for(i=0;i<2;i++){
		switch ((op & 4) ? ((CPU_MXCSR >> 13) & 3) : (op & 3)){
			case 0:
				data1[i] = NEARBYINT(data2[i]);
			break;
			case 1:
				data1[i] = floor(data2[i]);
			break;
			case 2:
				data1[i] = ceil(data2[i]);
			break;
			case 3:
				data1[i] = TRUNC(data2[i]);
			break;
		}
	}
	TRACEOUT(("SSE4_1_ROUNDPD"));
}

void SSE4_1_ROUNDSS(void)
{
	float data2buf[4];
	float *data1, *data2;
	UINT32 op;
	SSE_PART_GETDATA1DATA2_PD((double**)(&data1), (double**)(&data2), (double*)data2buf);

	GET_MODRM_PCBYTE((op));
	switch ((op & 4) ? ((CPU_MXCSR >> 13) & 3) : (op & 3)){
		case 0:
			data1[0] = NEARBYINTF(data2[0]);
		break;
		case 1:
			data1[0] = floorf(data2[0]);
		break;
		case 2:
			data1[0] = ceilf(data2[0]);
		break;
		case 3:
			data1[0] = TRUNCF(data2[0]);
		break;
	}
	TRACEOUT(("SSE4_1_ROUNDSS"));
}

void SSE4_1_ROUNDSD(void)
{
	double data2buf[2];
	double *data1, *data2;
	UINT32 op;
	SSE_PART_GETDATA1DATA2_PD((double**)(&data1), (double**)(&data2), (double*)data2buf);

	GET_MODRM_PCBYTE((op));
	switch ((op & 4) ? ((CPU_MXCSR >> 13) & 3) : (op & 3)){
		case 0:
			data1[0] = NEARBYINT(data2[0]);
		break;
		case 1:
			data1[0] = floor(data2[0]);
		break;
		case 2:
			data1[0] = ceil(data2[0]);
		break;
		case 3:
			data1[0] = TRUNC(data2[0]);
		break;
	}
	TRACEOUT(("SSE4_1_ROUNDSD"));
}

void SSE4_1_PBLENDPS(void)
{
	np2a_media_op(0x10c);
	TRACEOUT(("SSE4_1_PBLENDPS"));
}

void SSE4_1_PBLENDPD(void)
{
	np2a_media_op(0x10d);
	TRACEOUT(("SSE4_1_PBLENDPD"));
}

void SSE4_1_PBLENDW(void)
{
	np2a_media_op(0x10e);
	TRACEOUT(("SSE4_1_PBLENDW"));
}

#else

#include <np2a_sse41.h>

/* Preserve the preset's existing enable checks. Fetch displacement
 * bytes before imm8. Commit flags or one complete result only after
 * all source bytes have been fetched, including on register aliases. */
static void np2a_media_op(unsigned code)
{
	UINT32 m, addr = 0, imm = 0;
	unsigned reg, seg, size = np2a_media_size(code);
	NP2AMedia x, y = {0}, mask;
	SSE4_1_check_NM_EXCEPTION();
	CPU_SSSE3WORKCLOCK;
	GET_MODRM_PCBYTE(m);
	reg = (m >> 3) & 7;
	if (m < 0xc0) addr = calc_ea_dst(m);
	else if (code == 0x2a) { EXCEPTION(UD_EXCEPTION, 0); }
	seg = CPU_INST_SEGREG_INDEX;
	if (code >= 0x100) GET_PCBYTE(imm);
	memcpy(&x, FPU_STAT.xmm_reg[reg].ul8, 16);
	if (np2a_media_extract(code)) {
		UINT32 value = np2a_media_lane(x, code, imm);
		if (m >= 0xc0) *CPU_REG32_B20(m) = value;
		else if (size == 1) cpu_vmemorywrite(seg, addr, (UINT8)value);
		else if (size == 2) cpu_vmemorywrite_w(seg, addr, (UINT16)value);
		else cpu_vmemorywrite_d(seg, addr, value);
		return;
	}
	if (m >= 0xc0) {
		if (np2a_media_insert_gpr(code)) y.d[0] = *CPU_REG32_B20(m);
		else memcpy(&y, FPU_STAT.xmm_reg[m & 7].ul8, 16);
	} else {
		if (code == 0x121) imm &= 0x3f;
		if (size == 16 && ((CPU_STAT_SREGBASE(seg) + addr) & 15)) {
			EXCEPTION(GP_EXCEPTION, 0);
		}
		if (size == 1) y.b[0] = cpu_vmemoryread(seg, addr);
		else if (size == 2) y.w[0] = cpu_vmemoryread_w(seg, addr);
		else if (size == 4) y.d[0] = cpu_vmemoryread_d(seg, addr);
		else {
			y.q[0] = cpu_vmemoryread_q(seg, addr);
			if (size == 16) y.q[1] = cpu_vmemoryread_q(seg, addr+8);
		}
	}
	if (code == 0x17) {
		CPU_FLAG = (CPU_FLAG & ~0x8d5u) | np2a_ptest(x, y);
		CPU_OV = 0;
		return;
	}
	memcpy(&mask, FPU_STAT.xmm_reg[0].ul8, 16);
	x = np2a_media_vector(x, y, mask, code, imm);
	memcpy(FPU_STAT.xmm_reg[reg].ul8, &x, 16);
}

void SSE4_1_PBLENDVB(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

void SSE4_1_BLENDVPS(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

void SSE4_1_BLENDVPD(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

void SSE4_1_VPTEST(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

void SSE4_1_PMOVSXBW(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

void SSE4_1_PMOVSXBD(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

void SSE4_1_PMOVSXBQ(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

void SSE4_1_PMOVSXWD(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

void SSE4_1_PMOVSXWQ(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

void SSE4_1_PMOVSXDQ(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

void SSE4_1_PMOVZXBW(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

void SSE4_1_PMOVZXBD(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

void SSE4_1_PMOVZXBQ(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

void SSE4_1_PMOVZXWD(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

void SSE4_1_PMOVZXWQ(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

void SSE4_1_PMOVZXDQ(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

void SSE4_1_PMULLD(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

void SSE4_1_PHMINPOSUW(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

void SSE4_1_PMULDQ(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

void SSE4_1_PCMPEQQ(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

void SSE4_1_MOVNTDQA(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

void SSE4_1_PACKUSDW(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

void SSE4_1_PMINSB(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

void SSE4_1_PMINSD(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

void SSE4_1_PMINUW(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

void SSE4_1_PMINUD(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

void SSE4_1_PMAXSB(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

void SSE4_1_PMAXSD(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

void SSE4_1_PMAXUW(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

void SSE4_1_PMAXUD(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

void SSE4_1_PEXTRB(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

void SSE4_1_PEXTRW(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

void SSE4_1_PEXTRD(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

void SSE4_1_PINSRB(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

void SSE4_1_PINSRW(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

void SSE4_1_PINSRD(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

void SSE4_1_PEXTRACTPS(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

void SSE4_1_INSERTPS(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

void SSE4_1_DPPS(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

void SSE4_1_DPPD(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

void SSE4_1_MPSADBW(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

void SSE4_1_ROUNDPS(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

void SSE4_1_ROUNDPD(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

void SSE4_1_ROUNDSS(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

void SSE4_1_ROUNDSD(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

void SSE4_1_PBLENDPS(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

void SSE4_1_PBLENDPD(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}

void SSE4_1_PBLENDW(void)
{
	EXCEPTION(UD_EXCEPTION, 0);
}


#endif
