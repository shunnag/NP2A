#include	<compiler.h>
#include	<cpucore.h>
#include	<i286c/i286c.h>
#include <limits.h>
#include	<i286c/i286c.mcr>


// ------------------------------------------------------------ opecode 0xf6,7

I286_F6 _test_ea8_data8(UINT op) {

	UINT	src;
	UINT	dst;

	if (op >= 0xc0) {
		I286_WORKCLOCK(2);
		dst = *(REG8_B20(op));
	}
	else {
		I286_WORKCLOCK(6);
		dst = i286_memoryread(CALC_EA(op));
	}
	GET_PCBYTE(src)
	ANDBYTE(dst, src)
}

I286_F6 _not_ea8(UINT op) {

	UINT32	madr;

	if (op >= 0xc0) {
		I286_WORKCLOCK(2);
		*(REG8_B20(op)) ^= 0xff;
	}
	else {
		I286_WORKCLOCK(7);
		madr = CALC_EA(op);
		if (madr >= I286_MEMWRITEMAX) {
			REG8 value = i286_memoryread(madr);
			value ^= 0xff;
			i286_memorywrite(madr, value);
			return;
		}
		*(mem + madr) ^= 0xff;
	}
}

I286_F6 _neg_ea8(UINT op) {

	UINT8	*out;
	UINT	src;
	UINT	dst;
	UINT32	madr;

	if (op >= 0xc0) {
		I286_WORKCLOCK(2);
		out = REG8_B20(op);
	}
	else {
		I286_WORKCLOCK(7);
		madr = CALC_EA(op);
		if (madr >= I286_MEMWRITEMAX) {
			src = i286_memoryread(madr);
			NEGBYTE(dst, src)
			i286_memorywrite(madr, (REG8)dst);
			return;
		}
		out = mem + madr;
	}
	src = *out;
	NEGBYTE(dst, src)
	*out = (UINT8)dst;
}

I286_F6 _mul_ea8(UINT op) {

	UINT8	src;
	UINT	res;

	if (op >= 0xc0) {
		I286_WORKCLOCK(13);
		src = *(REG8_B20(op));
	}
	else {
		I286_WORKCLOCK(16);
		src = i286_memoryread(CALC_EA(op));
	}
	BYTE_MUL(res, I286_AL, src)
	if (!(CPU_TYPE & CPUTYPE_V30) && !(I286_MSW & 1))
		I286_FLAGL = (I286_FLAGL & C_FLAG) | A_FLAG | BYTESZPF((UINT8)((UINT32)res >> 8));
	I286_AX = (UINT16)res;
}

I286_F6 _imul_ea8(UINT op) {

	UINT8	src;
	SINT32	res;

	if (op >= 0xc0) {
		I286_WORKCLOCK(13);
		src = *(REG8_B20(op));
	}
	else {
		I286_WORKCLOCK(16);
		src = i286_memoryread(CALC_EA(op));
	}
	BYTE_IMUL(res, I286_AL, src)
	if (CPU_TYPE & CPUTYPE_V30) {
		/* The V30 leaves SZAP from doubling the low product. */
		UINT shifted = ((UINT32)res << 1) & 0xff;
		I286_FLAGL = (I286_FLAGL & C_FLAG) | (shifted & A_FLAG) | BYTESZPF(shifted);
	} else if (!(I286_MSW & 1))
		I286_FLAGL = (I286_FLAGL & C_FLAG) | A_FLAG | BYTESZPF((UINT8)((UINT32)res >> 8));
	I286_AX = (UINT16)res;
}

/* The arithmetic status after DIV/IDIV is unspecified by Intel.
 * These are the real-mode Harris 286 results documented in
 * SingleStepTests/80286, 286_DIVISION.md. Keep normal division
 * native. Only the fault path needs the intermediate remainder. */
static void i286_div_status(UINT width, UINT value, BOOL carry) {
	UINT szp = width == 8 ? BYTESZPF(value & 0xff) : WORDSZPF(value & 0xffff);
	I286_FLAGL = szp | A_FLAG | (carry ? C_FLAG : 0);
	I286_OV = carry ? O_FLAG : 0;
}

static void i286_div_fault(UINT16 ip, UINT width, UINT32 dividend,
                           SINT32 divisor, BOOL is_signed) {
	UINT mask = (1U << width) - 1;
	UINT i, part;
	if (!(I286_MSW & 1)) {
		ip -= I286_PREFIX;
		if (is_signed) {
			BOOL neg = (dividend >> (width * 2 - 1)) & 1;
			UINT d = divisor < 0 ? -divisor : divisor;
			UINT32 bits = neg ? ~dividend : dividend;
			BOOL carry;
			part = (bits >> width) & mask;
			for (i = width; i != 0; --i) {
				part = ((part << 1) | ((bits >> (i - 1)) & 1)) & mask;
				if (part >= d) part -= d;
			}
			carry = (part < d) != (divisor < 0);
			if (part + neg == d) part = 0;
			else if (neg) part = ~part & mask;
			i286_div_status(width, part, carry);
		} else {
			UINT trial, d = (UINT)divisor;
			part = dividend >> width;
			for (i = width - 1; i != 0; --i) {
				if (part >= d) part -= d;
				part = ((part << 1) | ((dividend >> i) & 1)) & (mask * 2 + 1);
			}
			part &= mask;
			if (width == 8) {
				SUBBYTE(trial, part, d)
			} else {
				SUBWORD(trial, part, d)
			}
		}
	}
	INT_NUM(0, ip - 2);
}

I286_F6 _div_ea8(UINT op) {

	UINT16	tmp;
	UINT8	src;
	UINT16	ip;

	ip = I286_IP;
	if (op >= 0xc0) {
		I286_WORKCLOCK(14);
		src = *(REG8_B20(op));
	}
	else {
		I286_WORKCLOCK(17);
		src = i286_memoryread(CALC_EA(op));
	}
	tmp = I286_AX;
	if ((src) && (tmp < ((UINT16)src << 8))) {
		I286_AL = tmp / src;
		I286_AH = tmp % src;
		if (!(I286_MSW & 1))
			i286_div_status(8, I286_AH, !(I286_AL & 1) || I286_AH + src > 0xff);
	}
	else {
		i286_div_fault(ip, 8, (UINT16)tmp, src, FALSE);
	}
}

I286_F6 _idiv_ea8(UINT op) {

	SINT16	tmp;
	SINT32	r;
	SINT8	src;
	UINT16	ip;

	ip = I286_IP;
	if (op >= 0xc0) {
		I286_WORKCLOCK(17);
		src = *(REG8_B20(op));
	}
	else {
		I286_WORKCLOCK(20);
		src = i286_memoryread(CALC_EA(op));
	}
	tmp = (SINT16)I286_AX;
	if (src) {
		r = tmp / src;
		if (r >= -128 && r <= 127) {
			I286_AL = (UINT8)r;
			I286_AH = tmp % src;
			if (!(I286_MSW & 1)) i286_div_status(8, I286_AH, src > 0);
			return;
		}
		/* On this 286 a lost top bit of the first trial can
		 * leave the one representable negative endpoint. The
		 * published anomalous examples are byte divisions. */
		if (!(I286_MSW & 1) && ((tmp < 0) != (src < 0))) {
			int den = src < 0 ? -src : src;
			int extra = (tmp < 0 ? -tmp : tmp) - 128 * (128 + den);
			if (extra >= (tmp < 0) && extra < den) {
				I286_AL = 0x80;
				I286_AH = (UINT8)(tmp < 0 ? -extra : extra);
				i286_div_status(8, I286_AH, src > 0);
				return;
			}
		}
	}
	i286_div_fault(ip, 8, (UINT16)tmp, src, TRUE);
}


/* Group 3 uses its own handlers outside the ordinary word decoder. */
static BOOL i286_f7_addr(UINT op, UINT32 *addr) {
	UINT16 start = LOW16(I286_IP - I286_PREFIX - 2);
	UINT32 base;
	UINT off = GET_EA(op, &base);
	if (off == 0xffff && !(CPU_TYPE & CPUTYPE_V30) && !(I286_MSW & 1)) {
		INT_NUM(13, start);
		return FALSE;
	}
	*addr = base + off;
	return TRUE;
}

I286_F6 _test_ea16_data16(UINT op) {

	UINT32	src;
	UINT32	dst;

	if (op >= 0xc0) {
		I286_WORKCLOCK(2);
		dst = *(REG16_B20(op));
	}
	else {
		UINT32 addr;
		I286_WORKCLOCK(6);
		if (!i286_f7_addr(op, &addr)) return;
		dst = i286_memoryread_w(addr);
	}
	GET_PCWORD(src)
	ANDWORD(dst, src)
}

I286_F6 _not_ea16(UINT op) {

	UINT32	madr;

	if (op >= 0xc0) {
		I286_WORKCLOCK(2);
		*(REG16_B20(op)) ^= 0xffff;
	}
	else {
		I286_WORKCLOCK(7);
		if (!i286_f7_addr(op, &madr)) return;
		if (!(INHIBIT_WORDP(madr))) {
			*((UINT16*)(mem + madr)) ^= 0xffff;
		}
		else {
			REG16 value = i286_memoryread_w(madr);
			value = ~value;
			i286_memorywrite_w(madr, value);
		}
	}
}

I286_F6 _neg_ea16(UINT op) {

	UINT16	*out;
	UINT32	src;
	UINT32	dst;
	UINT32	madr;

	if (op >= 0xc0) {
		I286_WORKCLOCK(2);
		out = REG16_B20(op);
	}
	else {
		I286_WORKCLOCK(7);
		if (!i286_f7_addr(op, &madr)) return;
		if (INHIBIT_WORDP(madr)) {
			src = i286_memoryread_w(madr);
			NEGWORD(dst, src)
			i286_memorywrite_w(madr, (REG16)dst);
			return;
		}
		out = (UINT16 *)(mem + madr);
	}
	src = *out;
	NEGWORD(dst, src)
	*out = (UINT16)dst;
}

I286_F6 _mul_ea16(UINT op) {

	UINT16	src;
	UINT32	res;

	if (op >= 0xc0) {
		I286_WORKCLOCK(21);
		src = *(REG16_B20(op));
	}
	else {
		UINT32 addr;
		I286_WORKCLOCK(24);
		if (!i286_f7_addr(op, &addr)) return;
		src = i286_memoryread_w(addr);
	}
	/* Cast before multiplication: two UINT16s promote to signed int. */
	res = (UINT32)I286_AX * src;
	I286_OV = res >> 16;
	I286_FLAGL &= Z_FLAG | S_FLAG | A_FLAG | P_FLAG;
	if (I286_OV) I286_FLAGL |= C_FLAG;
	if (!(CPU_TYPE & CPUTYPE_V30) && !(I286_MSW & 1))
		I286_FLAGL = (I286_FLAGL & C_FLAG) | A_FLAG | WORDSZPF(res >> 16);
	I286_AX = (UINT16)res;
	I286_DX = (UINT16)(res >> 16);
}

I286_F6 _imul_ea16(UINT op) {

	SINT16	src;
	SINT32	res;

	if (op >= 0xc0) {
		I286_WORKCLOCK(21);
		src = *(REG16_B20(op));
	}
	else {
		UINT32 addr;
		I286_WORKCLOCK(24);
		if (!i286_f7_addr(op, &addr)) return;
		src = i286_memoryread_w(addr);
	}
	WORD_IMUL(res, I286_AX, src)
	if (CPU_TYPE & CPUTYPE_V30) {
		/* The V30 leaves SZAP from doubling the low product. */
		UINT shifted = ((UINT32)res << 1) & 0xffff;
		I286_FLAGL = (I286_FLAGL & C_FLAG) | (shifted & A_FLAG) | WORDSZPF(shifted);
	} else if (!(I286_MSW & 1))
		I286_FLAGL = (I286_FLAGL & C_FLAG) | A_FLAG | WORDSZPF((UINT16)((UINT32)res >> 16));
	I286_AX = (UINT16)res;
	I286_DX = (UINT16)(res >> 16);
}

I286_F6 _div_ea16(UINT op) {

	UINT32	tmp;
	UINT32	src;
	UINT16	ip;

	ip = I286_IP;
	if (op >= 0xc0) {
		I286_WORKCLOCK(22);
		src = *(REG16_B20(op));
	}
	else {
		UINT32 addr;
		I286_WORKCLOCK(25);
		if (!i286_f7_addr(op, &addr)) return;
		src = i286_memoryread_w(addr);
	}
	tmp = ((UINT32)I286_DX << 16) + I286_AX;
	if ((src) && (tmp < (src << 16))) {
		I286_AX = tmp / src;
		I286_DX = tmp % src;
		if (!(I286_MSW & 1))
			i286_div_status(16, I286_DX, !(I286_AX & 1) || I286_DX + src > 0xffff);
	}
	else {
		i286_div_fault(ip, 16, (UINT32)tmp, src, FALSE);
	}
}

I286_F6 _idiv_ea16(UINT op) {

	SINT32	tmp;
	SINT32	r;
	SINT16	src;
	UINT16	ip;

	ip = I286_IP;
	if (op >= 0xc0) {
		I286_WORKCLOCK(25);
		src = *(REG16_B20(op));
	}
	else {
		UINT32 addr;
		I286_WORKCLOCK(28);
		if (!i286_f7_addr(op, &addr)) return;
		src = i286_memoryread_w(addr);
	}
	tmp = (SINT32)(((UINT32)I286_DX << 16) + I286_AX);
	if ((src) && (tmp != INT_MIN)) {
		r = tmp / src;
		if (r >= -32768 && r <= 32767) {
			I286_AX = (SINT16)r;
			I286_DX = tmp % src;
			if (!(I286_MSW & 1)) i286_div_status(16, I286_DX, src > 0);
			return;
		}
	}
	i286_div_fault(ip, 16, (UINT32)tmp, src, TRUE);
}


const I286OPF6 c_ope0xf6_table[] = {
			_test_ea8_data8,	_test_ea8_data8,
			_not_ea8,			_neg_ea8,
			_mul_ea8,			_imul_ea8,
			_div_ea8,			_idiv_ea8};

const I286OPF6 c_ope0xf7_table[] = {
			_test_ea16_data16,	_test_ea16_data16,
			_not_ea16,			_neg_ea16,
			_mul_ea16,			_imul_ea16,
			_div_ea16,			_idiv_ea16};

