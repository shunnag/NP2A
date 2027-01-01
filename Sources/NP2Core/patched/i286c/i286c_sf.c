#include	<compiler.h>
#include	<cpucore.h>
#include	<i286c/i286c.h>
#include	<i286c/i286c.mcr>
#include	<i286c/i286c_sf.mcr>

/* The V30 shares the 286 dispatch tables but uses the whole count.
 * A complete revolution can change CF and OF. Only a zero count
 * leaves every flag unmodified. The single-bit rotates stay inline
 * in the original macros. */
enum i286c_move_bits { SFT_ROL, SFT_ROR, SFT_RCL, SFT_RCR,
                      SFT_SHL, SFT_SHR, SFT_SAR };

static inline UINT32 i286c_rotate(UINT32 x, UINT count, UINT bits,
                                  enum i286c_move_bits op) {
	BOOL right = op == SFT_ROR || op == SFT_RCR;
	BOOL through = op == SFT_RCL || op == SFT_RCR;
	UINT width = bits + through;
	UINT n = (CPU_TYPE & CPUTYPE_V30) ? count : (count & 31);
	UINT32 top = 1u << (bits - 1);
	UINT32 mask = (top << 1) - 1;
	UINT32 dst, carry;

	if (!n) return x;
	if (through) x |= (UINT32)(I286_FLAGL & C_FLAG) << bits;
	n %= width;
	if (right) dst = (x >> n) | (x << (width - n));
	else dst = (x << n) | (x >> (width - n));
	if (through) carry = (dst >> bits) & 1;
	else carry = right ? ((dst & top) != 0) : (dst & 1);
	dst &= mask;
	I286_FLAGL = (UINT8)((I286_FLAGL & ~C_FLAG) | carry);
	/* The observed overflow comes from the last one-bit step. */
	if (right) I286_OV = (dst ^ (dst << 1)) & top;
	else I286_OV = ((dst & top) != 0) ^ carry;
	return dst;
}

static inline UINT32 i286c_shift(UINT32 x, UINT count, UINT bits,
                                 enum i286c_move_bits op) {
	BOOL nec = (CPU_TYPE & CPUTYPE_V30) != 0;
	UINT n = nec ? count : (count & 31);
	UINT32 top = 1u << (bits - 1);
	UINT32 mask = (top << 1) - 1;
	UINT32 dst, carry, aux;

	if (!n) return x;
	/* Beyond the last source bit only sign extension can remain.
	 * Use unsigned shifts by at most 17, including counts of FFh. */
	if (n > bits) n = op == SFT_SAR ? bits : bits + 1;
	if (op != SFT_SHL) {
		if (op == SFT_SAR && (x & top)) x |= ~mask;
		carry = (x >> (n - 1)) & 1;
		dst = (x >> n) & mask;
		I286_OV = (dst ^ (dst << 1)) & top;
		aux = A_FLAG;
	}
	else {
		carry = ((x << (n - 1)) & top) != 0;
		dst = (x << n) & mask;
		I286_OV = ((dst & top) != 0) ^ carry;
		aux = dst & A_FLAG;
	}
	I286_FLAGL = (UINT8)((bits == 8 ? BYTESZPF(dst) : WORDSZPF(dst)) |
	                     carry | (nec ? 0 : aux));
	return dst;
}


// ------------------------------------------------------------------------

I286_SFT _rol_r8_1(UINT8 *p) {

	UINT	src;
	UINT	dst;

	src = *p;
	BYTE_ROL1(dst, src)
	*p = (UINT8)dst;
}

I286_SFT _ror_r8_1(UINT8 *p) {

	UINT	src;
	UINT	dst;

	src = *p;
	BYTE_ROR1(dst, src)
	*p = (UINT8)dst;
}

I286_SFT _rcl_r8_1(UINT8 *p) {

	UINT	src;
	UINT	dst;

	src = *p;
	BYTE_RCL1(dst, src)
	*p = (UINT8)dst;
}

I286_SFT _rcr_r8_1(UINT8 *p) {

	UINT	src;
	UINT	dst;

	src = *p;
	BYTE_RCR1(dst, src)
	*p = (UINT8)dst;
}

I286_SFT _shl_r8_1(UINT8 *p) {

	UINT	src;
	UINT	dst;

	src = *p;
	dst = i286c_shift(src, 1, 8, SFT_SHL);
	*p = (UINT8)dst;
}

I286_SFT _shr_r8_1(UINT8 *p) {

	UINT	src;
	UINT	dst;

	src = *p;
	dst = i286c_shift(src, 1, 8, SFT_SHR);
	*p = (UINT8)dst;
}

I286_SFT _sar_r8_1(UINT8 *p) {

	UINT	src;
	UINT	dst;

	src = *p;
	dst = i286c_shift(src, 1, 8, SFT_SAR);
	*p = (UINT8)dst;
}


I286_SFT _rol_e8_1(UINT32 madr) {

	UINT	src;
	UINT	dst;

	src = i286_memoryread(madr);
	BYTE_ROL1(dst, src)
	i286_memorywrite(madr, (REG8)dst);
}

I286_SFT _ror_e8_1(UINT32 madr) {

	UINT	src;
	UINT	dst;

	src = i286_memoryread(madr);
	BYTE_ROR1(dst, src)
	i286_memorywrite(madr, (REG8)dst);
}

I286_SFT _rcl_e8_1(UINT32 madr) {

	UINT	src;
	UINT	dst;

	src = i286_memoryread(madr);
	BYTE_RCL1(dst, src)
	i286_memorywrite(madr, (REG8)dst);
}

I286_SFT _rcr_e8_1(UINT32 madr) {

	UINT	src;
	UINT	dst;

	src = i286_memoryread(madr);
	BYTE_RCR1(dst, src)
	i286_memorywrite(madr, (REG8)dst);
}

I286_SFT _shl_e8_1(UINT32 madr) {

	UINT	src;
	UINT	dst;

	src = i286_memoryread(madr);
	dst = i286c_shift(src, 1, 8, SFT_SHL);
	i286_memorywrite(madr, (REG8)dst);
}

I286_SFT _shr_e8_1(UINT32 madr) {

	UINT	src;
	UINT	dst;

	src = i286_memoryread(madr);
	dst = i286c_shift(src, 1, 8, SFT_SHR);
	i286_memorywrite(madr, (REG8)dst);
}

I286_SFT _sar_e8_1(UINT32 madr) {

	UINT	src;
	UINT	dst;

	src = i286_memoryread(madr);
	dst = i286c_shift(src, 1, 8, SFT_SAR);
	i286_memorywrite(madr, (REG8)dst);
}


const I286OPSFTR8 sft_r8_table[] = {
		_rol_r8_1,		_ror_r8_1,		_rcl_r8_1,		_rcr_r8_1,
		_shl_r8_1,		_shr_r8_1,		_shl_r8_1,		_sar_r8_1};

const I286OPSFTE8 sft_e8_table[] = {
		_rol_e8_1,		_ror_e8_1,		_rcl_e8_1,		_rcr_e8_1,
		_shl_e8_1,		_shr_e8_1,		_shl_e8_1,		_sar_e8_1};


// ------------------------------------------------------------------------

I286_SFT _rol_r16_1(UINT16 *p) {

	UINT32	src;
	UINT32	dst;

	src = *p;
	WORD_ROL1(dst, src)
	*p = (UINT16)dst;
}

I286_SFT _ror_r16_1(UINT16 *p) {

	UINT32	src;
	UINT32	dst;

	src = *p;
	WORD_ROR1(dst, src)
	*p = (UINT16)dst;
}

I286_SFT _rcl_r16_1(UINT16 *p) {

	UINT32	src;
	UINT32	dst;

	src = *p;
	WORD_RCL1(dst, src)
	*p = (UINT16)dst;
}

I286_SFT _rcr_r16_1(UINT16 *p) {

	UINT32	src;
	UINT32	dst;

	src = *p;
	WORD_RCR1(dst, src)
	*p = (UINT16)dst;
}

I286_SFT _shl_r16_1(UINT16 *p) {

	UINT32	src;
	UINT32	dst;

	src = *p;
	dst = i286c_shift(src, 1, 16, SFT_SHL);
	*p = (UINT16)dst;
}

I286_SFT _shr_r16_1(UINT16 *p) {

	UINT32	src;
	UINT32	dst;

	src = *p;
	dst = i286c_shift(src, 1, 16, SFT_SHR);
	*p = (UINT16)dst;
}

I286_SFT _sar_r16_1(UINT16 *p) {

	UINT32	src;
	UINT32	dst;

	src = *p;
	dst = i286c_shift(src, 1, 16, SFT_SAR);
	*p = (UINT16)dst;
}


I286_SFT _rol_e16_1(UINT32 madr) {

	UINT32	src;
	UINT32	dst;

	src = i286_memoryread_w(madr);
	WORD_ROL1(dst, src)
	i286_memorywrite_w(madr, (REG16)dst);
}

I286_SFT _ror_e16_1(UINT32 madr) {

	UINT32	src;
	UINT32	dst;

	src = i286_memoryread_w(madr);
	WORD_ROR1(dst, src)
	i286_memorywrite_w(madr, (REG16)dst);
}

I286_SFT _rcl_e16_1(UINT32 madr) {

	UINT32	src;
	UINT32	dst;

	src = i286_memoryread_w(madr);
	WORD_RCL1(dst, src)
	i286_memorywrite_w(madr, (REG16)dst);
}

I286_SFT _rcr_e16_1(UINT32 madr) {

	UINT32	src;
	UINT32	dst;

	src = i286_memoryread_w(madr);
	WORD_RCR1(dst, src)
	i286_memorywrite_w(madr, (REG16)dst);
}

I286_SFT _shl_e16_1(UINT32 madr) {

	UINT32	src;
	UINT32	dst;

	src = i286_memoryread_w(madr);
	dst = i286c_shift(src, 1, 16, SFT_SHL);
	i286_memorywrite_w(madr, (REG16)dst);
}

I286_SFT _shr_e16_1(UINT32 madr) {

	UINT32	src;
	UINT32	dst;

	src = i286_memoryread_w(madr);
	dst = i286c_shift(src, 1, 16, SFT_SHR);
	i286_memorywrite_w(madr, (REG16)dst);
}

I286_SFT _sar_e16_1(UINT32 madr) {

	UINT32	src;
	UINT32	dst;

	src = i286_memoryread_w(madr);
	dst = i286c_shift(src, 1, 16, SFT_SAR);
	i286_memorywrite_w(madr, (REG16)dst);
}


const I286OPSFTR16 sft_r16_table[] = {
		_rol_r16_1,		_ror_r16_1,		_rcl_r16_1,		_rcr_r16_1,
		_shl_r16_1,		_shr_r16_1,		_shl_r16_1,		_sar_r16_1};

const I286OPSFTE16 sft_e16_table[] = {
		_rol_e16_1,		_ror_e16_1,		_rcl_e16_1,		_rcr_e16_1,
		_shl_e16_1,		_shr_e16_1,		_shl_e16_1,		_sar_e16_1};

// ------------------------------------------------------------------------

I286_SFT _rol_r8_cl(UINT8 *p, REG8 cl) {

	UINT	src;
	UINT	dst;

	src = *p;
	dst = i286c_rotate(src, cl, 8, SFT_ROL);
	*p = (UINT8)dst;
}

I286_SFT _ror_r8_cl(UINT8 *p, REG8 cl) {

	UINT	src;
	UINT	dst;

	src = *p;
	dst = i286c_rotate(src, cl, 8, SFT_ROR);
	*p = (UINT8)dst;
}

I286_SFT _rcl_r8_cl(UINT8 *p, REG8 cl) {

	UINT	src;
	UINT	dst;

	src = *p;
	dst = i286c_rotate(src, cl, 8, SFT_RCL);
	*p = (UINT8)dst;
}

I286_SFT _rcr_r8_cl(UINT8 *p, REG8 cl) {

	UINT	src;
	UINT	dst;

	src = *p;
	dst = i286c_rotate(src, cl, 8, SFT_RCR);
	*p = (UINT8)dst;
}

I286_SFT _shl_r8_cl(UINT8 *p, REG8 cl) {

	UINT	src;
	UINT	dst;

	src = *p;
	dst = i286c_shift(src, cl, 8, SFT_SHL);
	*p = (UINT8)dst;
}

I286_SFT _shr_r8_cl(UINT8 *p, REG8 cl) {

	UINT	src;
	UINT	dst;

	src = *p;
	dst = i286c_shift(src, cl, 8, SFT_SHR);
	*p = (UINT8)dst;
}

I286_SFT _sar_r8_cl(UINT8 *p, REG8 cl) {

	UINT	src;
	UINT	dst;

	src = *p;
	dst = i286c_shift(src, cl, 8, SFT_SAR);
	*p = (UINT8)dst;
}


I286_SFT _rol_e8_cl(UINT32 madr, REG8 cl) {

	UINT	src;
	UINT	dst;

	src = i286_memoryread(madr);
	dst = i286c_rotate(src, cl, 8, SFT_ROL);
	i286_memorywrite(madr, (REG8)dst);
}

I286_SFT _ror_e8_cl(UINT32 madr, REG8 cl) {

	UINT	src;
	UINT	dst;

	src = i286_memoryread(madr);
	dst = i286c_rotate(src, cl, 8, SFT_ROR);
	i286_memorywrite(madr, (REG8)dst);
}

I286_SFT _rcl_e8_cl(UINT32 madr, REG8 cl) {

	UINT	src;
	UINT	dst;

	src = i286_memoryread(madr);
	dst = i286c_rotate(src, cl, 8, SFT_RCL);
	i286_memorywrite(madr, (REG8)dst);
}

I286_SFT _rcr_e8_cl(UINT32 madr, REG8 cl) {

	UINT	src;
	UINT	dst;

	src = i286_memoryread(madr);
	dst = i286c_rotate(src, cl, 8, SFT_RCR);
	i286_memorywrite(madr, (REG8)dst);
}

I286_SFT _shl_e8_cl(UINT32 madr, REG8 cl) {

	UINT	src;
	UINT	dst;

	src = i286_memoryread(madr);
	dst = i286c_shift(src, cl, 8, SFT_SHL);
	i286_memorywrite(madr, (REG8)dst);
}

I286_SFT _shr_e8_cl(UINT32 madr, REG8 cl) {

	UINT	src;
	UINT	dst;

	src = i286_memoryread(madr);
	dst = i286c_shift(src, cl, 8, SFT_SHR);
	i286_memorywrite(madr, (REG8)dst);
}

I286_SFT _sar_e8_cl(UINT32 madr, REG8 cl) {

	UINT	src;
	UINT	dst;

	src = i286_memoryread(madr);
	dst = i286c_shift(src, cl, 8, SFT_SAR);
	i286_memorywrite(madr, (REG8)dst);
}


const I286OPSFTR8CL sft_r8cl_table[] = {
		_rol_r8_cl,		_ror_r8_cl,		_rcl_r8_cl,		_rcr_r8_cl,
		_shl_r8_cl,		_shr_r8_cl,		_shl_r8_cl,		_sar_r8_cl};

const I286OPSFTE8CL sft_e8cl_table[] = {
		_rol_e8_cl,		_ror_e8_cl,		_rcl_e8_cl,		_rcr_e8_cl,
		_shl_e8_cl,		_shr_e8_cl,		_shl_e8_cl,		_sar_e8_cl};


// ------------------------------------------------------------------------

I286_SFT _rol_r16_cl(UINT16 *p, REG8 cl) {

	UINT32	src;
	UINT32	dst;

	src = *p;
	dst = i286c_rotate(src, cl, 16, SFT_ROL);
	*p = (UINT16)dst;
}

I286_SFT _ror_r16_cl(UINT16 *p, REG8 cl) {

	UINT32	src;
	UINT32	dst;

	src = *p;
	dst = i286c_rotate(src, cl, 16, SFT_ROR);
	*p = (UINT16)dst;
}

I286_SFT _rcl_r16_cl(UINT16 *p, REG8 cl) {

	UINT32	src;
	UINT32	dst;

	src = *p;
	dst = i286c_rotate(src, cl, 16, SFT_RCL);
	*p = (UINT16)dst;
}

I286_SFT _rcr_r16_cl(UINT16 *p, REG8 cl) {

	UINT32	src;
	UINT32	dst;

	src = *p;
	dst = i286c_rotate(src, cl, 16, SFT_RCR);
	*p = (UINT16)dst;
}

I286_SFT _shl_r16_cl(UINT16 *p, REG8 cl) {

	UINT32	src;
	UINT32	dst;

	src = *p;
	dst = i286c_shift(src, cl, 16, SFT_SHL);
	*p = (UINT16)dst;
}

I286_SFT _shr_r16_cl(UINT16 *p, REG8 cl) {

	UINT32	src;
	UINT32	dst;

	src = *p;
	dst = i286c_shift(src, cl, 16, SFT_SHR);
	*p = (UINT16)dst;
}

I286_SFT _sar_r16_cl(UINT16 *p, REG8 cl) {

	UINT32	src;
	UINT32	dst;

	src = *p;
	dst = i286c_shift(src, cl, 16, SFT_SAR);
	*p = (UINT16)dst;
}


I286_SFT _rol_e16_cl(UINT32 madr, REG8 cl) {

	UINT32	src;
	UINT32	dst;

	src = i286_memoryread_w(madr);
	dst = i286c_rotate(src, cl, 16, SFT_ROL);
	i286_memorywrite_w(madr, (REG16)dst);
}

I286_SFT _ror_e16_cl(UINT32 madr, REG8 cl) {

	UINT32	src;
	UINT32	dst;

	src = i286_memoryread_w(madr);
	dst = i286c_rotate(src, cl, 16, SFT_ROR);
	i286_memorywrite_w(madr, (REG16)dst);
}

I286_SFT _rcl_e16_cl(UINT32 madr, REG8 cl) {

	UINT32	src;
	UINT32	dst;

	src = i286_memoryread_w(madr);
	dst = i286c_rotate(src, cl, 16, SFT_RCL);
	i286_memorywrite_w(madr, (REG16)dst);
}

I286_SFT _rcr_e16_cl(UINT32 madr, REG8 cl) {

	UINT32	src;
	UINT32	dst;

	src = i286_memoryread_w(madr);
	dst = i286c_rotate(src, cl, 16, SFT_RCR);
	i286_memorywrite_w(madr, (REG16)dst);
}

I286_SFT _shl_e16_cl(UINT32 madr, REG8 cl) {

	UINT32	src;
	UINT32	dst;

	src = i286_memoryread_w(madr);
	dst = i286c_shift(src, cl, 16, SFT_SHL);
	i286_memorywrite_w(madr, (REG16)dst);
}

I286_SFT _shr_e16_cl(UINT32 madr, REG8 cl) {

	UINT32	src;
	UINT32	dst;

	src = i286_memoryread_w(madr);
	dst = i286c_shift(src, cl, 16, SFT_SHR);
	i286_memorywrite_w(madr, (REG16)dst);
}

I286_SFT _sar_e16_cl(UINT32 madr, REG8 cl) {

	UINT32	src;
	UINT32	dst;

	src = i286_memoryread_w(madr);
	dst = i286c_shift(src, cl, 16, SFT_SAR);
	i286_memorywrite_w(madr, (REG16)dst);
}


const I286OPSFTR16CL sft_r16cl_table[] = {
		_rol_r16_cl,	_ror_r16_cl,	_rcl_r16_cl,	_rcr_r16_cl,
		_shl_r16_cl,	_shr_r16_cl,	_shl_r16_cl,	_sar_r16_cl};

const I286OPSFTE16CL sft_e16cl_table[] = {
		_rol_e16_cl,	_ror_e16_cl,	_rcl_e16_cl,	_rcr_e16_cl,
		_shl_e16_cl,	_shr_e16_cl,	_shl_e16_cl,	_sar_e16_cl};

