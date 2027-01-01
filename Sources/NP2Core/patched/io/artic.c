#include	<compiler.h>
#include	<cpucore.h>
#include	<pccore.h>
#include	<io/iocore.h>


/* CPU clocks, the doubled phase and the counter all wrap. Compute in
 * UINT32 and retain the bit patterns in the existing ARTIC state. */
static UINT32 artic_count(int commit) {

	UINT32 divisor;
	UINT32 elapsed;
	UINT32 phase;
	UINT32 count;
	UINT32 ticks;

	divisor = pccore.multiple * ((pccore.cpumode & CPUMODE_8MHZ) ? 13U : 16U);
	phase = (UINT32)artic.lastclk2;
	count = (UINT32)artic.counter;
	elapsed = (CPU_CLOCK + (UINT32)CPU_BASECLOCK - (UINT32)CPU_REMCLOCK) * 2U - phase;
	/* A callback runs every frame. A backwards sample must not
	 * manufacture a half-counter of elapsed time. */
	if (!divisor || elapsed < divisor || elapsed >= 0x80000000U) {
		return count;
	}
	ticks = elapsed / divisor;
	count += ticks;
	if (commit) {
		phase += ticks * divisor;
		CopyMemory(&artic.lastclk2, &phase, sizeof(phase));
		CopyMemory(&artic.counter, &count, sizeof(count));
	}
	return count;
}

void artic_callback(void) {

	(void)artic_count(1);
}

static UINT32 artic_getcnt(void) {

	return artic_count(0);
}


// ---- I/O

static void IOOUTCALL artic_o5f(UINT port, REG8 dat) {

	(void)port;
	(void)dat;
	CPU_REMCLOCK -= 20;
}

static REG8 IOINPCALL artic_i5c(UINT port) {

	(void)port;
	return((UINT8)artic_getcnt());
}

static REG8 IOINPCALL artic_i5d(UINT port) {

	(void)port;
	return((UINT8)(artic_getcnt() >> 8));
}

static REG8 IOINPCALL artic_i5f(UINT port) {

	(void)port;
	return((UINT8)(artic_getcnt() >> 16));
}


// ---- I/F

void artic_reset(const NP2CFG *pConfig) {

	ZeroMemory(&artic, sizeof(artic));

	(void)pConfig;
}

void artic_bind(void) {

	iocore_attachout(0x005f, artic_o5f);
	iocore_attachinp(0x005c, artic_i5c);
	iocore_attachinp(0x005d, artic_i5d);
	iocore_attachinp(0x005e, artic_i5d);
	iocore_attachinp(0x005f, artic_i5f);
}

REG16 IOINPCALL artic_r16(UINT port) {

	UINT32	cnt;

	cnt = artic_getcnt();
	if (port & 2) {
		cnt >>= 8;
	}
	return((UINT16)cnt);
}

