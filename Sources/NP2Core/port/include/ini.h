/*
 * NP2A port layer: INI settings file (np2a.ini in the base directory).
 */

#ifndef NP2A_INI_H
#define NP2A_INI_H

#include <compiler.h>

enum {
	INITYPE_STR = 0,
	INITYPE_BOOL,
	INITYPE_BITMAP,
	INITYPE_ARGU32,
	INITYPE_ARGS16,
	INITYPE_ARGH8,
	INITYPE_SINT8,
	INITYPE_SINT16,
	INITYPE_SINT32,
	INITYPE_SINT64,
	INITYPE_UINT8,
	INITYPE_UINT16,
	INITYPE_UINT32,
	INITYPE_UINT64,
	INITYPE_HEX8,
	INITYPE_HEX16,
	INITYPE_HEX32,
	INITYPE_HEX64,
	INITYPE_BYTE3,
	INITYPE_KB,
	INITYPE_USER,
	INITYPE_MASK = 0xff,

	INIFLAG_RO	= 0x0100,
	INIFLAG_MAX	= 0x0200,
	INIFLAG_AND	= 0x0400
};

/*
 * An INI table entry. The fields after arg are NP2A's metadata of the
 * settings in np2a.ini section [NP2A], or [NP2A.PC9801] for the PC-9801
 * core (np2a_ini.c). Tables that leave them
 * zero, such as the one upstream's wab.c builds positionally, have no range
 * of their own, run no hook and carry no flags.
 */
typedef struct {
	OEMCHAR	item[32];
	UINT16	itemtype;
	void	*value;
	UINT32	arg;
	SINT64	minimum;		/* smallest value (of each element of a list) */
	UINT64	maximum;		/* largest value; 0: the field's own range */
	const UINT32 *choices;	/* the only values allowed, or NULL */
	UINT8	choicecount;
	UINT8	apply;			/* np2a_setting_apply */
	UINT8	hook;			/* NP2A_HOOK_* the facade runs after a change */
	UINT16	flags;			/* NP2A_SETTING_* flags, INIMETA_* */
} INITBL;

/* Metadata flags of INITBL.flags besides the public NP2A_SETTING_* flags. */
enum {
	INIMETA_MODEL	= 0x0100	/* a machine model name: VM, VX or EPSON */
};

#ifdef __cplusplus
extern "C" {
#endif

void ini_read(const OEMCHAR *path, const OEMCHAR *title, const INITBL *tbl, UINT count);
void ini_write(const OEMCHAR *path, const OEMCHAR *title, const INITBL *tbl, UINT count);

void initgetfile(OEMCHAR *lpPath, unsigned int cchPath);
void initload(void);
void initsave(void);

#ifdef __cplusplus
}
#endif

#endif /* NP2A_INI_H */
