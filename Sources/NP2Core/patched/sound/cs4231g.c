/**
 * @file	cs4231g.c
 * @brief	Implementation of the CS4231
 */

#include <compiler.h>
#include <sound/cs4231.h>
#include <io/iocore.h>
#include <sound/fmboard.h>
#include <math.h>

extern	CS4231CFG	cs4231cfg;

extern int cs4231_bufdelaycounter;

static SINT32 cs4231_DACvolume_L = 1024;
static SINT32 cs4231_DACvolume_R = 1024;
static UINT16 cs4231_DACvolumereg_L = 0xff;
static UINT16 cs4231_DACvolumereg_R = 0xff;

/* Keep the product wide at the 128% PCM gain setting. */
static SINT32 cs4231_level(SINT32 sample, SINT32 dac) {
	SINT32 volume = (int)np2cfg.vol_pcm * np2cfg.vol_master / 100;
	return (SINT32)(((SINT64)sample * dac * volume) >> 15);
}

static SINT32 cs4231_pcm16(CS4231 cs, UINT32 high, UINT32 low) {
	return (SINT8)cs->buffer[high & CS4231_BUFMASK] * 256
			+ cs->buffer[low & CS4231_BUFMASK];
}

// 8bit モノラル
static void SOUNDCALL pcm8m(CS4231 cs, SINT32 *pcm, UINT count) {

	UINT32	leng;
	UINT32	pos12;
	SINT32	fract;
	UINT32	samppos;
	UINT32	pos1;
	UINT32	pos2;
	SINT32	samp1;
	SINT32	samp2;

	leng = cs->bufdatas >> 0;
	if (!leng) {
		return;
	}
	pos12 = cs->pos12;
	do {
		samppos = pos12 >> 12;
		if (leng <= samppos) {
			break;
		}
		fract = pos12 & ((1 << 12) - 1);
		pos1 = cs->bufpos + (samppos << 0);
		pos2 = samppos + 1 < leng ? pos1 + 1 : pos1;
		samp1 = (cs->buffer[pos1 & CS4231_BUFMASK] - 0x80) * 256;
		samp2 = (cs->buffer[pos2 & CS4231_BUFMASK] - 0x80) * 256;
		samp1 += ((samp2 - samp1) * fract) >> 12;
		pcm[0] += cs4231_level(samp1, cs4231_DACvolume_L);
		pcm[1] += cs4231_level(samp1, cs4231_DACvolume_R);
		pcm += 2;
		pos12 += cs->step12;
	} while(--count);

	leng = MIN(leng, (pos12 >> 12));
	cs->bufdatas -= (leng << 0);
	cs->bufpos = (cs->bufpos + (leng << 0)) & CS4231_BUFMASK;
	cs->pos12 = pos12 & ((1 << 12) - 1);
}

// 8bit ステレオ
static void SOUNDCALL pcm8s(CS4231 cs, SINT32 *pcm, UINT count) {

	UINT32	leng;
	UINT32	pos12;
	SINT32	fract;
	UINT32	samppos;
	UINT32	pos1;
	UINT32	pos2;
	SINT32	samp1;
	SINT32	samp2;

	leng = cs->bufdatas >> 1;
	if (!leng) {
		return;
	}
	pos12 = cs->pos12;
	do {
		samppos = pos12 >> 12;
		if (leng <= samppos) {
			break;
		}
		fract = pos12 & ((1 << 12) - 1);
		pos1 = cs->bufpos + (samppos << 1);
		pos2 = samppos + 1 < leng ? pos1 + 2 : pos1;
		samp1 = (cs->buffer[pos1 & CS4231_BUFMASK] - 0x80) * 256;
		samp2 = (cs->buffer[pos2 & CS4231_BUFMASK] - 0x80) * 256;
		samp1 += ((samp2 - samp1) * fract) >> 12;
		pcm[0] += cs4231_level(samp1, cs4231_DACvolume_L);
		samp1 = (cs->buffer[(pos1 + 1) & CS4231_BUFMASK] - 0x80) * 256;
		samp2 = (cs->buffer[(pos2 + 1) & CS4231_BUFMASK] - 0x80) * 256;
		samp1 += ((samp2 - samp1) * fract) >> 12;
		pcm[1] += cs4231_level(samp1, cs4231_DACvolume_R);
		pcm += 2;
		pos12 += cs->step12;
	} while(--count);

	leng = MIN(leng, (pos12 >> 12));
	cs->bufdatas -= (leng << 1);
	cs->bufpos = (cs->bufpos + (leng << 1)) & CS4231_BUFMASK;
	cs->pos12 = pos12 & ((1 << 12) - 1);
}

// 16bit モノラル
static void SOUNDCALL pcm16m(CS4231 cs, SINT32 *pcm, UINT count) {

	UINT32	leng;
	UINT32	pos12;
	SINT32	fract;
	UINT32	samppos;
	UINT32	pos1;
	UINT32	pos2;
	SINT32	samp1;
	SINT32	samp2;

	leng = cs->bufdatas >> 1;
	if (!leng) {
		return;
	}
	pos12 = cs->pos12;
	do {
		samppos = pos12 >> 12;
		if (leng <= samppos) {
			break;
		}
		fract = pos12 & ((1 << 12) - 1);
		pos1 = cs->bufpos + (samppos << 1);
		pos2 = samppos + 1 < leng ? pos1 + 2 : pos1;
		samp1 = cs4231_pcm16(cs, pos1, pos1 + 1);
		samp2 = cs4231_pcm16(cs, pos2, pos2 + 1);
		samp1 += ((samp2 - samp1) * fract) >> 12;
		pcm[0] += cs4231_level(samp1, cs4231_DACvolume_L);
		pcm[1] += cs4231_level(samp1, cs4231_DACvolume_R);
		pcm += 2;
		pos12 += cs->step12;
	} while(--count);

	leng = MIN(leng, (pos12 >> 12));
	cs->bufdatas -= (leng << 1);
	cs->bufpos = (cs->bufpos + (leng << 1)) & CS4231_BUFMASK;
	cs->pos12 = pos12 & ((1 << 12) - 1);
}

// 16bit ステレオ
static void SOUNDCALL pcm16s(CS4231 cs, SINT32 *pcm, UINT count) {

	UINT32	leng;
	UINT32	pos12;
	SINT32	fract;
	UINT32	samppos;
	UINT32	pos1;
	UINT32	pos2;
	SINT32	samp1;
	SINT32	samp2;
	
	leng = cs->bufdatas >> 2;
	if (!leng) {
		return;
	}
	pos12 = cs->pos12;
	do {
		samppos = pos12 >> 12;
		if (leng <= samppos) {
			break;
		}
		fract = pos12 & ((1 << 12) - 1);
		pos1 = cs->bufpos + (samppos << 2);
		pos2 = samppos + 1 < leng ? pos1 + 4 : pos1;
		samp1 = cs4231_pcm16(cs, pos1, pos1 + 1);
		samp2 = cs4231_pcm16(cs, pos2, pos2 + 1);
		samp1 += ((samp2 - samp1) * fract) >> 12;
		pcm[0] += cs4231_level(samp1, cs4231_DACvolume_L);
		samp1 = cs4231_pcm16(cs, pos1 + 2, pos1 + 3);
		samp2 = cs4231_pcm16(cs, pos2 + 2, pos2 + 3);
		samp1 += ((samp2 - samp1) * fract) >> 12;
		pcm[1] += cs4231_level(samp1, cs4231_DACvolume_R);
		pcm += 2;
		pos12 += cs->step12;
	} while(--count);
	
	leng = MIN(leng, (pos12 >> 12));
	cs->bufdatas -= (leng << 2);
	cs->bufpos = (cs->bufpos + (leng << 2)) & CS4231_BUFMASK;
	cs->pos12 = pos12 & ((1 << 12) - 1);
}

// 16bit モノラル(little endian)
static void SOUNDCALL pcm16m_ex(CS4231 cs, SINT32 *pcm, UINT count) {

	UINT32	leng;
	UINT32	pos12;
	SINT32	fract;
	UINT32	samppos;
	UINT32	pos1;
	UINT32	pos2;
	SINT32	samp1;
	SINT32	samp2;
	
	leng = cs->bufdatas >> 1;
	if (!leng) {
		return;
	}
	pos12 = cs->pos12;
	do {
		samppos = pos12 >> 12;
		if (leng <= samppos) {
			break;
		}
		fract = pos12 & ((1 << 12) - 1);
		pos1 = cs->bufpos + (samppos << 1);
		pos2 = samppos + 1 < leng ? pos1 + 2 : pos1;
		samp1 = cs4231_pcm16(cs, pos1 + 1, pos1);
		samp2 = cs4231_pcm16(cs, pos2 + 1, pos2);
		samp1 += ((samp2 - samp1) * fract) >> 12;
		pcm[0] += cs4231_level(samp1, cs4231_DACvolume_L);
		pcm[1] += cs4231_level(samp1, cs4231_DACvolume_R);
		pcm += 2;
		pos12 += cs->step12;
	} while(--count);
	
	leng = MIN(leng, (pos12 >> 12));
	cs->bufdatas -= (leng << 1);
	cs->bufpos = (cs->bufpos + (leng << 1)) & CS4231_BUFMASK;
	cs->pos12 = pos12 & ((1 << 12) - 1);
}

// 16bit ステレオ(little endian)
static void SOUNDCALL pcm16s_ex(CS4231 cs, SINT32 *pcm, UINT count) {

	UINT32	leng;
	UINT32	pos12;
	SINT32	fract;
	UINT32	samppos;
	UINT32	pos1;
	UINT32	pos2;
	SINT32	samp1;
	SINT32	samp2;

	leng = cs->bufdatas >> 2;
	if (!leng) {
		return;
	}
	pos12 = cs->pos12;
	do {
		samppos = pos12 >> 12;
		if (leng <= samppos) {
			break;
		}
		fract = pos12 & ((1 << 12) - 1);
		pos1 = cs->bufpos + (samppos << 2);
		pos2 = samppos + 1 < leng ? pos1 + 4 : pos1;
		samp1 = cs4231_pcm16(cs, pos1 + 1, pos1);
		samp2 = cs4231_pcm16(cs, pos2 + 1, pos2);
		samp1 += ((samp2 - samp1) * fract) >> 12;
		pcm[0] += cs4231_level(samp1, cs4231_DACvolume_L);
		samp1 = cs4231_pcm16(cs, pos1 + 3, pos1 + 2);
		samp2 = cs4231_pcm16(cs, pos2 + 3, pos2 + 2);
		samp1 += ((samp2 - samp1) * fract) >> 12;
		pcm[1] += cs4231_level(samp1, cs4231_DACvolume_R);
		pcm += 2;
		pos12 += cs->step12;
	} while(--count);
	
	leng = MIN(leng, (pos12 >> 12));
	cs->bufdatas -= (leng << 2);
	cs->bufpos = (cs->bufpos + (leng << 2)) & CS4231_BUFMASK;
	cs->pos12 = pos12 & ((1 << 12) - 1);
}

static void SOUNDCALL nomake(CS4231 cs, SINT32 *pcm, UINT count) {

	(void)cs;
	(void)pcm;
	(void)count;
}


typedef void (SOUNDCALL * CS4231FN)(CS4231 cs, SINT32 *pcm, UINT count);

static const CS4231FN cs4231fn[16] = {
			pcm8m,		// 0: 8bit PCM
			pcm8s,
			nomake,		// 1: u-Law
			nomake,
			pcm16m_ex,	// 2: 16bit PCM(little endian)?
			pcm16s_ex,
			nomake,		// 3: A-Law
			nomake,
			nomake,		// 4:
			nomake,
			nomake,		// 5: ADPCM
			nomake,
			pcm16m,		// 6: 16bit PCM
			pcm16s,
			nomake,		// 7: ADPCM
			nomake};


// ----

void SOUNDCALL cs4231_getpcm(CS4231 cs, SINT32 *pcm, UINT count) {
	static int lastPlaybackEnable = 0;

	if (((cs->reg.iface & 1) || cs4231_bufdelaycounter > 0) && (count)) {
		// CS4231内蔵ボリューム 
		if(cs4231_DACvolumereg_L != cs->reg.dac_l){
			cs4231_DACvolumereg_L = cs->reg.dac_l;
			if(cs->reg.dac_l & 0x80){ // DAC L Mute
				cs4231_DACvolume_L = 0;
			}else{
				cs4231_DACvolume_L = (int)(pow(10, -1.5 * ((cs4231_DACvolumereg_L) & 0x3f) / 20.0) * 1024); // DAC L Volume (1bit毎に-1.5dB)
			}
		}
		if(cs4231_DACvolumereg_R != cs->reg.dac_r){
			cs4231_DACvolumereg_R = cs->reg.dac_r;
			if(cs->reg.dac_r & 0x80){ // DAC R Mute
				cs4231_DACvolume_R = 0;
			}else{
				cs4231_DACvolume_R = (int)(pow(10, -1.5 * ((cs4231_DACvolumereg_R) & 0x3f) / 20.0) * 1024); // DAC R Volume (1bit毎に-1.5dB)
			}
		}
		
		// 再生用バッファに送る
#if defined(SUPPORT_MULTITHREAD)
		cs4231cs_enter_criticalsection();
#endif
		(*cs4231fn[cs->reg.datafmt >> 4])(cs, pcm, count);

		// PIO play enable
		if (cs4231.reg.iface & PPIO)
		{
			if (cs4231.bufsize / 2 < cs4231.bufdatas)
			{
				cs4231.intflag &= ~PRDY;
			}
			else
			{
				cs4231.intflag |= PRDY;
			}
		}

		// Playback Enableがローになってもバッファのディレイ分は再生する
		if (cs->reg.iface & 1)
		{
			cs4231_bufdelaycounter = 0;
			lastPlaybackEnable = 1;
		}
		else
		{
			if (lastPlaybackEnable)
			{
				cs4231_bufdelaycounter = cs->bufdatas;
			}
			else if (cs->bufdatas == 0)
			{
				cs4231_bufdelaycounter = 0;
			}
			else
			{
				cs4231_bufdelaycounter--;
			}
			lastPlaybackEnable = 0;
		}
#if defined(SUPPORT_MULTITHREAD)
		cs4231cs_leave_criticalsection();
#endif
	}
}
