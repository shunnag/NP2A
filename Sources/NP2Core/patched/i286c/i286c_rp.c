#include	<compiler.h>
#include	<cpucore.h>
#include	<i286c/i286c.h>
#include	<pccore.h>
#include	<io/iocore.h>
#include	<i286c/i286c.mcr>


// ---------------------------------------------------------------------- ins

I286EXT i286c_rep_insb(void) {

	I286_WORKCLOCK(5);
	if (I286_CX) {
		int stp = STRING_DIR;
		do {
			REG8 dat = iocore_inp8(I286_DX);
			i286_memorywrite(I286_DI + ES_BASE, dat);
			I286_DI += stp;
			I286_WORKCLOCK(4);
		} while (--I286_CX);
	}
}

I286EXT i286c_rep_insw(void) {

	I286_WORKCLOCK(5);
	if (I286_CX) {
		int stp = STRING_DIRx2;
		do {
			REG16 dat = iocore_inp16(I286_DX);
			i286_memorywrite_w(I286_DI + ES_BASE, dat);
			I286_DI += stp;
			I286_WORKCLOCK(4);
		} while(--I286_CX);
	}
}

// ---------------------------------------------------------------------- outs

I286EXT i286c_rep_outsb(void) {

	I286_WORKCLOCK(5);
	if (I286_CX) {
		int stp = STRING_DIR;
		do {
			REG8 dat = i286_memoryread(I286_SI + DS_FIX);
			I286_SI += stp;
			iocore_out8(I286_DX, (UINT8)dat);
			I286_WORKCLOCK(4);
		} while(--I286_CX);
	}
}

I286EXT i286c_rep_outsw(void) {

	I286_WORKCLOCK(5);
	if (I286_CX) {
		int stp = STRING_DIRx2;
		do {
			REG16 dat = i286_memoryread_w(I286_SI + DS_FIX);
			I286_SI += stp;
			iocore_out16(I286_DX, (UINT16)dat);
			I286_WORKCLOCK(4);
		} while(--I286_CX);
	}
}


UINT32 MEMCALL mem_rep_write(UINT32 dst, UINT32 src, UINT32 count,
                             UINT width, UINT32 value, BOOL move);

static BOOL rep_direct(UINT width, BOOL move) {
	UINT32 done, delta, length = I286_CX * width;
	BOOL reverse = (I286_FLAG & D_FLAG) != 0;

	if (I286_CX < 4) return FALSE;
	if (reverse) {
		if (length - width > I286_DI || (move && length - width > I286_SI))
			return FALSE;
	} else if (length > 0x10000U - I286_DI ||
	           (move && length > 0x10000U - I286_SI)) {
		return FALSE;
	}
	done = mem_rep_write(ES_BASE + I286_DI, DS_FIX + I286_SI,
	                     I286_CX, width, I286_AX, move);
	if (!done) {
		return FALSE;
	}
	delta = reverse ? 0U - done * width : done * width;
	I286_DI += delta;
	if (move) I286_SI += delta;
	I286_CX -= done;
	if (I286_CX) I286_IP -= I286_PREFIX + 1;
	return TRUE;
}

// ---------------------------------------------------------------------- movs

#if 1
I286EXT i286c_rep_movsb(void) {

	UINT16	r_cx;
	int		stp;
	UINT16	r_si;
	UINT16	r_di;

	I286_WORKCLOCK(5);
	if (rep_direct(1, TRUE)) {
		return;
	}
	r_cx = I286_CX;
	if (r_cx) {
		stp = STRING_DIR;
		r_si = I286_SI;
		r_di = I286_DI;
		while(1) {
			REG8 dat = i286_memoryread(DS_FIX + r_si);
			i286_memorywrite(ES_BASE + r_di, dat);
			r_si += stp;
			r_di += stp;
			I286_WORKCLOCK(4);
			r_cx--;
			if (!r_cx) {
				break;
			}
			if (I286_REMCLOCK <= 0) {
				I286_IP -= I286_PREFIX + 1;
				break;
			}
		}
		I286_CX = r_cx;
		I286_SI = r_si;
		I286_DI = r_di;
	}
}

I286EXT i286c_rep_movsw(void) {

	UINT16	r_cx;
	int		stp;
	UINT16	r_si;
	UINT16	r_di;

	I286_WORKCLOCK(5);
	if (rep_direct(2, TRUE)) {
		return;
	}
	r_cx = I286_CX;
	if (r_cx) {
		stp = STRING_DIRx2;
		r_si = I286_SI;
		r_di = I286_DI;
		while(1) {
			REG16 dat = i286_memoryread_w(DS_FIX + r_si);
			i286_memorywrite_w(ES_BASE + r_di, dat);
			r_si += stp;
			r_di += stp;
			I286_WORKCLOCK(4);
			r_cx--;
			if (!r_cx) {
				break;
			}
			if (I286_REMCLOCK <= 0) {
				I286_IP -= I286_PREFIX + 1;
				break;
			}
		}
		I286_CX = r_cx;
		I286_SI = r_si;
		I286_DI = r_di;
	}
}
#else
I286EXT i286c_rep_movsb(void) {

	I286_WORKCLOCK(5);
	if (I286_CX) {
		int stp = STRING_DIR;
		while(1) {
			REG8 dat = i286_memoryread(I286_SI + DS_FIX);
			i286_memorywrite(I286_DI + ES_BASE, dat);
			I286_SI += stp;
			I286_DI += stp;
			I286_WORKCLOCK(4);
			I286_CX--;
			if (!I286_CX) {
				break;
			}
			if (I286_REMCLOCK <= 0) {
				I286_IP -= I286_PREFIX + 1;
				break;
			}
		}
	}
}

I286EXT i286c_rep_movsw(void) {

	I286_WORKCLOCK(5);
	if (I286_CX) {
		int stp = STRING_DIRx2;
		while(1) {
			REG16 dat = i286_memoryread_w(I286_SI + DS_FIX);
			i286_memorywrite_w(I286_DI + ES_BASE, dat);
			I286_SI += stp;
			I286_DI += stp;
			I286_WORKCLOCK(4);
			I286_CX--;
			if (!I286_CX) {
				break;
			}
			if (I286_REMCLOCK <= 0) {
				I286_IP -= I286_PREFIX + 1;
				break;
			}
		}
	}
}
#endif


// ---------------------------------------------------------------------- lods

I286EXT i286c_rep_lodsb(void) {

	I286_WORKCLOCK(5);
	if (I286_CX) {
		int stp = STRING_DIR;
		while(1) {
			I286_AL = i286_memoryread(I286_SI + DS_FIX);
			I286_SI += stp;
			I286_WORKCLOCK(4);
			I286_CX--;
			if (!I286_CX) {
				break;
			}
			if (I286_REMCLOCK <= 0) {
				I286_IP -= I286_PREFIX + 1;
				break;
			}
		}
	}
}

I286EXT i286c_rep_lodsw(void) {

	I286_WORKCLOCK(5);
	if (I286_CX) {
		int stp = STRING_DIRx2;
		while(1) {
			I286_AX = i286_memoryread_w(I286_SI + DS_FIX);
			I286_SI += stp;
			I286_WORKCLOCK(4);
		 	I286_CX--;
		 	if (!I286_CX) {
		 		break;
		 	}
			if (I286_REMCLOCK <= 0) {
				I286_IP -= I286_PREFIX + 1;
				break;
			}
		}
	}
}


// ---------------------------------------------------------------------- stos

I286EXT i286c_rep_stosb(void) {

	I286_WORKCLOCK(4);
	if (rep_direct(1, FALSE)) {
		return;
	}
	if (I286_CX) {
		int stp = STRING_DIR;
		while(1) {
			i286_memorywrite(I286_DI + ES_BASE, I286_AL);
			I286_DI += stp;
			I286_WORKCLOCK(3);
			I286_CX--;
			if (!I286_CX) {
				break;
			}
			if (I286_REMCLOCK <= 0) {
				I286_IP -= I286_PREFIX + 1;
				break;
			}
		}
	}
}

I286EXT i286c_rep_stosw(void) {

	I286_WORKCLOCK(4);
	if (rep_direct(2, FALSE)) {
		return;
	}
	if (I286_CX) {
		int stp = STRING_DIRx2;
		while(1) {
			i286_memorywrite_w(I286_DI + ES_BASE, I286_AX);
			I286_DI += stp;
			I286_WORKCLOCK(3);
			I286_CX--;
			if (!I286_CX) {
				break;
			}
			if (I286_REMCLOCK <= 0) {
				I286_IP -= I286_PREFIX + 1;
				break;
			}
		}
	}
}


// ---------------------------------------------------------------------- cmps

UINT32 MEMCALL mem_rep_match(const UINT8 *dst, const UINT8 *src,
                            UINT32 n, UINT width, UINT8 key, BOOL reverse);

static const UINT8 *compare_span(UINT32 base, UINT index, UINT width,
                                 UINT bytes, BOOL reverse) {
	UINT32 addr = base + index;
	if (addr > I286_MEMWRITEMAX - width) return NULL;
	if (reverse) {
		if (index < bytes || addr < bytes) return NULL;
	} else if (bytes > 0xffff - index || bytes > I286_MEMWRITEMAX - width - addr) {
		return NULL;
	}
	return mem + addr;
}

/* These i286 loops run to the stop condition even past the event
 * budget. Preserve the last iteration, which sets all arithmetic flags. */
static void rep_compare_prefix(UINT width, BOOL scan) {
	const UINT8 *src = NULL, *dst;
	UINT32 n, bytes, delta;
	BOOL reverse = (I286_FLAG & D_FLAG) != 0;

	if (I286_CX < 16) return;
	n = I286_CX - 1;
	bytes = n * width;
	dst = compare_span(ES_BASE, I286_DI, width, bytes, reverse);
	if (!dst) return;
	if (!scan) {
		src = compare_span(DS_FIX, I286_SI, width, bytes, reverse);
		if (!src) return;
	}
	n = mem_rep_match(dst, src, n, width, I286_AL, reverse);
	delta = reverse ? 0U - n * width : n * width;
	if (!scan) I286_SI += delta;
	I286_DI += delta;
	I286_CX -= n;
	I286_WORKCLOCK(n * (scan ? 8 : 9));
}

I286EXT i286c_repe_cmpsb(void) {

	I286_WORKCLOCK(5);
	rep_compare_prefix(1, FALSE);
	if (I286_CX) {
		int stp = STRING_DIR;
		do {
			UINT res;
			UINT dst = i286_memoryread(I286_SI + DS_FIX);
			UINT src = i286_memoryread(I286_DI + ES_BASE);
			I286_SI += stp;
			I286_DI += stp;
			I286_WORKCLOCK(9);
			SUBBYTE(res, dst, src)
			I286_CX--;
		} while((I286_CX) && (I286_FLAGL & Z_FLAG));
	}
}

I286EXT i286c_repne_cmpsb(void) {

	I286_WORKCLOCK(5);
	if (I286_CX) {
		int stp = STRING_DIR;
		do {
			UINT res;
			UINT dst = i286_memoryread(I286_SI + DS_FIX);
			UINT src = i286_memoryread(I286_DI + ES_BASE);
			I286_SI += stp;
			I286_DI += stp;
			I286_WORKCLOCK(9);
			SUBBYTE(res, dst, src)
			I286_CX--;
		} while((I286_CX) && (!(I286_FLAGL & Z_FLAG)));
	}
}

I286EXT i286c_repe_cmpsw(void) {

	I286_WORKCLOCK(5);
	rep_compare_prefix(2, FALSE);
	if (I286_CX) {
		int stp = STRING_DIRx2;
		do {
			UINT32 res;
			UINT32 dst = i286_memoryread_w(I286_SI + DS_FIX);
			UINT32 src = i286_memoryread_w(I286_DI + ES_BASE);
			I286_SI += stp;
			I286_DI += stp;
			I286_WORKCLOCK(9);
			SUBWORD(res, dst, src)
			I286_CX--;
		} while((I286_CX) && (I286_FLAGL & Z_FLAG));
	}
}

I286EXT i286c_repne_cmpsw(void) {

	I286_WORKCLOCK(5);
	if (I286_CX) {
		int stp = STRING_DIRx2;
		do {
			UINT32 res;
			UINT32 dst = i286_memoryread_w(I286_SI + DS_FIX);
			UINT32 src = i286_memoryread_w(I286_DI + ES_BASE);
			I286_SI += stp;
			I286_DI += stp;
			I286_WORKCLOCK(9);
			SUBWORD(res, dst, src)
			I286_CX--;
		} while((I286_CX) && (!(I286_FLAGL & Z_FLAG)));
	}
}


// ---------------------------------------------------------------------- scas

I286EXT i286c_repe_scasb(void) {

	I286_WORKCLOCK(5);
	if (I286_CX) {
		int stp = STRING_DIR;
		UINT dst = I286_AL;
		do {
			UINT res;
			UINT src = i286_memoryread(I286_DI + ES_BASE);
			I286_DI += stp;
			I286_WORKCLOCK(8);
			SUBBYTE(res, dst, src)
			I286_CX--;
		} while((I286_CX) && (I286_FLAGL & Z_FLAG));
	}
}

I286EXT i286c_repne_scasb(void) {

	I286_WORKCLOCK(5);
	rep_compare_prefix(1, TRUE);
	if (I286_CX) {
		int stp = STRING_DIR;
		UINT dst = I286_AL;
		do {
			UINT res;
			UINT src = i286_memoryread(I286_DI + ES_BASE);
			I286_DI += stp;
			I286_WORKCLOCK(8);
			SUBBYTE(res, dst, src)
			I286_CX--;
		} while((I286_CX) && (!(I286_FLAGL & Z_FLAG)));
	}
}

I286EXT i286c_repe_scasw(void) {

	I286_WORKCLOCK(5);
	if (I286_CX) {
		int stp = STRING_DIRx2;
		UINT32 dst = I286_AX;
		do {
			UINT32 res;
			UINT32 src = i286_memoryread_w(I286_DI + ES_BASE);
			I286_DI += stp;
			I286_WORKCLOCK(8);
			SUBWORD(res, dst, src)
			I286_CX--;
		} while((I286_CX) && (I286_FLAGL & Z_FLAG));
	}
}

I286EXT i286c_repne_scasw(void) {

	I286_WORKCLOCK(5);
	if (I286_CX) {
		int stp = STRING_DIRx2;
		UINT32 dst = I286_AX;
		do {
			UINT32 res;
			UINT32 src = i286_memoryread_w(I286_DI + ES_BASE);
			I286_DI += stp;
			I286_WORKCLOCK(8);
			SUBWORD(res, dst, src)
			I286_CX--;
		} while((I286_CX) && (!(I286_FLAGL & Z_FLAG)));
	}
}

