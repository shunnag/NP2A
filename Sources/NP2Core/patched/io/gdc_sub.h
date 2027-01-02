
enum {
	GDCOPE_REPLACE		= 0,
	GDCOPE_COMPLEMENT	= 1,
	GDCOPE_CLEAR		= 2,
	GDCOPE_SET			= 3
};

typedef struct {
	UINT8	ope;
	UINT8	DC[2];
	UINT8	D[2];
	UINT8	D2[2];
	UINT8	D1[2];
	UINT8	DM[2];
} GDCVECT;

/* Keep the original _GDC layout and the existing frame callback IDs.
 * The master never uses the graphics data FIFO. The two latched lengths
 * are beyond the FIFO and WMASK space even on the slave. */
enum { GDC_ACTIVE, GDC_FRONT, GDC_PULSE, GDC_BACK };
#define GDC_PHASE   (gdc.reserved)
#define GDC_WIDTH   (gdc.m.para + GDC_TERMDATA + 32)
#define GDC_TRAIL   (gdc.m.para + GDC_TERMDATA + 36)
#define GDC_LINES   (gdc.m.para + GDC_TERMDATA + 40)
#define GDC_HBLANK  (gdc.m.para + GDC_TERMDATA + 44)

/* For a 72020 the vertical counters count through zero. */
#define GDC_VLINES(n, limit) ((n) ? (n) : (np2cfg.uPD72020 ? (limit) : 0))

extern const UINT32 gdcplaneseg[4];

typedef void (*GDCSUBFN)(UINT32 csrw, const GDCVECT *vect,
														REG16 pat, REG8 ope);


#ifdef __cplusplus
extern "C" {
#endif

/* On the 7220A-compatible 72020, PH in SYNC P5 supplies pitch
 * bit 8. This is independent of PN and of the drawing address. */
#define GDC_PITCH_WORDS(p) ((UINT)(p)[GDC_PITCH] | \
		((np2cfg.uPD72020 && ((p)[GDC_SYNC + 4] & 0x40)) ? 256U : 0U))

/* Scale in full precision before aligning the display address.
 * The caller selects the PC-98 address unit appropriate to the mode. */
#define GDC_SCAN_PITCH(p, twice) \
		((GDC_PITCH_WORDS(p) << ((twice) ? 1 : 0)) & ~1U)

#if !defined(MEMOPTIMIZE) || (MEMOPTIMIZE < 2)
extern const UINT8 gdcbitreverse[0x100];
#define	GDCPATREVERSE(d)		gdcbitreverse[(d) & 0xff]
#else
REG8 gdcbitreverse(REG8 data);
#define	GDCPATREVERSE(d)		gdcbitreverse((REG8)(d))
#endif

void gdcslavewait(NEVENTITEM item);
void gdc_sync_edges(UINT32 *start, UINT32 *end);

void gdcsub_initialize(void);
void gdcsub_setslavewait(UINT32 clock);
void gdcsub_setvectl(GDCVECT *vect, int x1, int y1, int x2, int y2);

void gdcsub_vect0(UINT32 csrw, const GDCVECT *vect, REG16 pat, REG8 ope);
void gdcsub_vectp(UINT32 csrw, const GDCVECT *vect, REG16 pat, REG8 ope);
void gdcsub_vectl(UINT32 csrw, const GDCVECT *vect, REG16 pat, REG8 ope);
void gdcsub_vectt(UINT32 csrw, const GDCVECT *vect, REG16 pat, REG8 ope);
void gdcsub_vectc(UINT32 csrw, const GDCVECT *vect, REG16 pat, REG8 ope);
void gdcsub_vectr(UINT32 csrw, const GDCVECT *vect, REG16 pat, REG8 ope);

void gdcsub_text(UINT32 csrw, const GDCVECT *vect, const UINT8 *pat, REG8 ope);
enum { GDC_READ_FIFO = 16, GDC_CMD_WMASK = 0x5a };

/* Keep the additional 72020 state after the read ring. Store the
 * inhibit bits so a zero-initialized or pre-WMASK state allows writes. */
#define GDC_WMASK		(GDC_TERMDATA + GDC_READ_FIFO)
#define GDC_WCONTROL	(GDC_WMASK + 2)
#define GDC_WG			(GDC_WMASK + 3)
#define GDC_EXTENDED(p)	(np2cfg.uPD72020 && ((p)[GDC_WCONTROL] & 0x80))
#define GDC_EAD_HIGH(p)	((GDC_EXTENDED(p) && ((p)[GDC_SYNC] & 0x22) == 2) ? 15 : 3)

void gdcsub_charge(UINT addr, UINT16 data);
void gdcsub_figd(const GDCVECT *vect);
void gdcsub_prefetch(void);
void gdcsub_write(void);
void gdcsub_gchrd(const GDCVECT *vect);

#ifdef __cplusplus
}
#endif

