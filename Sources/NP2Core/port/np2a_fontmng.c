/*
 * PC-98 character generator fallback. The native 8x16 and 16x16
 * strikes are supplied by NP2A Dot 16 (see Notices/NP2A-Dot-16.txt).
 * A user-selected full-width face and missing characters still use
 * CoreText. No system-wide font registration is needed.
 *
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 */

#define NP2A_PORT_SOURCE 1
#include <compiler.h>
#include "np2a_port.h"

#include <CoreFoundation/CoreFoundation.h>
#include <CoreGraphics/CoreGraphics.h>
#include <CoreText/CoreText.h>

#include <fontmng.h>

#include "dot16.h"

/* Gray level (0..255) from which a rendered pixel counts as ink. */
#define NP2A_FONT_THRESHOLD	96

static const char *const s_full_fonts[] = {
	"HiraginoSans-W3",
	"HiraKakuProN-W3",
	NULL
};
static const char s_half_font[] = "Menlo-Regular";

static char s_deffontname[256];

typedef struct {
	int size;		/* cell height; full-width cell is size x size */
	UINT type;
	BOOL custom_full;
	CTFontRef full;
	CTFontRef half;
	CGFloat full_baseline;	/* baseline offset from the cell bottom */
	CGFloat half_baseline;
	CGContextRef ctx;	/* size x size, 8-bit gray */
	UINT8 *ctxmem;
	UINT8 *glyph;		/* _FNTDAT + size * size bytes */
} NP2AFONT;

/* TRUE and FALSE are defined by both CoreFoundation and upstream, so this
   file uses 1 and 0. */
static CTFontRef create_font_named(const char *name, CGFloat size, BOOL verify)
{
	CFStringRef cfname;
	CTFontRef font;

	if ((name == NULL) || (name[0] == '\0')) {
		return NULL;
	}
	cfname = CFStringCreateWithCString(kCFAllocatorDefault, name, kCFStringEncodingUTF8);
	if (cfname == NULL) {
		return NULL;
	}
	font = CTFontCreateWithName(cfname, size, NULL);
	if ((font != NULL) && verify) {
		/* CTFontCreateWithName falls back silently; accept the result only
		   if its PostScript, family or full name is the requested one. */
		CFStringRef names[3];
		BOOL match = 0;
		int i;
		names[0] = CTFontCopyPostScriptName(font);
		names[1] = CTFontCopyFamilyName(font);
		names[2] = CTFontCopyFullName(font);
		for (i = 0; i < 3; i++) {
			if (names[i] != NULL) {
				if (CFStringCompare(names[i], cfname, kCFCompareCaseInsensitive) == kCFCompareEqualTo) {
					match = 1;
				}
				CFRelease(names[i]);
			}
		}
		if (!match) {
			CFRelease(font);
			font = NULL;
		}
	}
	CFRelease(cfname);
	return font;
}

/* Font size whose line (ascent + descent) and, for half-width cells,
   advance fit into the cell. */
static CTFontRef fit_font(CTFontRef font, int cellw, int cellh, BOOL monospace)
{
	CGFloat size = CTFontGetSize(font);
	CGFloat height = CTFontGetAscent(font) + CTFontGetDescent(font);
	CGFloat scale = 1.0;

	if (height > (CGFloat)cellh) {
		scale = (CGFloat)cellh / height;
	}
	if (monospace) {
		UniChar ch = 'M';
		CGGlyph glyph;
		CGSize advance;
		if (CTFontGetGlyphsForCharacters(font, &ch, &glyph, 1)) {
			CTFontGetAdvancesForGlyphs(font, kCTFontOrientationHorizontal, &glyph, &advance, 1);
			if ((advance.width * scale) > (CGFloat)cellw) {
				scale = (CGFloat)cellw / advance.width;
			}
		}
	}
	if (scale < 1.0) {
		CTFontRef fitted = CTFontCreateCopyWithAttributes(font, size * scale, NULL, NULL);
		if (fitted != NULL) {
			CFRelease(font);
			font = fitted;
		}
	}
	return font;
}

/* Puts the line vertically centred in the cell; returns the baseline. */
static CGFloat baseline_for(CTFontRef font, int cellh)
{
	CGFloat ascent = CTFontGetAscent(font);
	CGFloat descent = CTFontGetDescent(font);
	CGFloat pad = ((CGFloat)cellh - (ascent + descent)) / 2;
	return floor(descent + (pad > 0 ? pad : 0) + 0.5);
}

BRESULT fontmng_init(void)
{
	return SUCCESS;
}

void fontmng_term(void)
{
}

void fontmng_setdeffontname(const char *name)
{
	if (name != NULL) {
		milstr_ncpy(s_deffontname, name, sizeof(s_deffontname));
	} else {
		s_deffontname[0] = '\0';
	}
}

void *fontmng_create(int size, UINT type, const char *fontface)
{
	NP2AFONT *fnt;
	CGColorSpaceRef gray;
	int i;

	if ((size < 4) || (size > 256)) {
		return NULL;
	}
	fnt = (NP2AFONT *)calloc(1, sizeof(NP2AFONT));
	if (fnt == NULL) {
		return NULL;
	}
	fnt->size = size;
	fnt->type = type;

	fnt->full = create_font_named(fontface, (CGFloat)size, 1);
	if (fnt->full == NULL) {
		fnt->full = create_font_named(s_deffontname, (CGFloat)size, 1);
	}
	fnt->custom_full = fnt->full != NULL;
	for (i = 0; (fnt->full == NULL) && (s_full_fonts[i] != NULL); i++) {
		fnt->full = create_font_named(s_full_fonts[i], (CGFloat)size, 1);
	}
	if (fnt->full == NULL) {
		fnt->full = CTFontCreateUIFontForLanguage(kCTFontUIFontSystem, (CGFloat)size, CFSTR("ja"));
	}
	fnt->half = create_font_named(s_half_font, (CGFloat)size, 1);
	if (fnt->half == NULL) {
		fnt->half = CTFontCreateUIFontForLanguage(kCTFontUIFontUserFixedPitch, (CGFloat)size, NULL);
	}
	if ((fnt->full == NULL) || (fnt->half == NULL)) {
		fontmng_destroy(fnt);
		return NULL;
	}
	fnt->full = fit_font(fnt->full, size, size, 0);
	fnt->half = fit_font(fnt->half, size / 2, size, 1);
	fnt->full_baseline = baseline_for(fnt->full, size);
	fnt->half_baseline = baseline_for(fnt->half, size);

	fnt->ctxmem = (UINT8 *)calloc((size_t)size * (size_t)size, 1);
	fnt->glyph = (UINT8 *)calloc(sizeof(_FNTDAT) + (size_t)size * (size_t)size, 1);
	gray = CGColorSpaceCreateDeviceGray();
	if ((fnt->ctxmem != NULL) && (gray != NULL)) {
		fnt->ctx = CGBitmapContextCreate(fnt->ctxmem, (size_t)size, (size_t)size, 8, (size_t)size, gray, (CGBitmapInfo)kCGImageAlphaNone);
	}
	if (gray != NULL) {
		CGColorSpaceRelease(gray);
	}
	if ((fnt->ctx == NULL) || (fnt->glyph == NULL)) {
		fontmng_destroy(fnt);
		return NULL;
	}
	CGContextSetShouldAntialias(fnt->ctx, true);
	CGContextSetShouldSmoothFonts(fnt->ctx, false);
	CGContextSetShouldSubpixelPositionFonts(fnt->ctx, false);
	CGContextSetShouldSubpixelQuantizeFonts(fnt->ctx, false);
	return fnt;
}

void fontmng_destroy(void *hdl)
{
	NP2AFONT *fnt = (NP2AFONT *)hdl;
	if (fnt == NULL) {
		return;
	}
	if (fnt->ctx != NULL) {
		CGContextRelease(fnt->ctx);
	}
	if (fnt->full != NULL) {
		CFRelease(fnt->full);
	}
	if (fnt->half != NULL) {
		CFRelease(fnt->half);
	}
	free(fnt->ctxmem);
	free(fnt->glyph);
	free(fnt);
}

/* First code point of a UTF-8 string (0 for an empty or invalid one). */
static UINT32 first_codepoint(const char *s)
{
	const UINT8 *p = (const UINT8 *)s;
	if (p[0] < 0x80) {
		return p[0];
	}
	if (((p[0] & 0xe0) == 0xc0) && ((p[1] & 0xc0) == 0x80)) {
		return ((UINT32)(p[0] & 0x1f) << 6) | (p[1] & 0x3f);
	}
	if (((p[0] & 0xf0) == 0xe0) && ((p[1] & 0xc0) == 0x80) && ((p[2] & 0xc0) == 0x80)) {
		return ((UINT32)(p[0] & 0x0f) << 12) | ((UINT32)(p[1] & 0x3f) << 6) | (p[2] & 0x3f);
	}
	if (((p[0] & 0xf8) == 0xf0) && ((p[1] & 0xc0) == 0x80) && ((p[2] & 0xc0) == 0x80) && ((p[3] & 0xc0) == 0x80)) {
		return ((UINT32)(p[0] & 0x07) << 18) | ((UINT32)(p[1] & 0x3f) << 12) | ((UINT32)(p[2] & 0x3f) << 6) | (p[3] & 0x3f);
	}
	return 0;
}

/* Latin-1 punctuation such as ± and × comes from double-byte JIS. */
static BOOL is_halfwidth(UINT32 cp)
{
	return ((cp < 0x80) || (cp == 0xa5) || (cp == 0x203e) || ((cp >= 0xff61) && (cp <= 0xff9f))) ? 1 : 0;
}

static const UINT16 *dot16_rows(UINT32 code)
{
	size_t lo = 0, hi = NELEMENTS(s_dot16);
	/* The PC-98 ANK page has yen at 5Ch. NP2kai supplies the actual
	   reverse solidus separately at FCh. */
	if (code == 0x5c) {
		code = 0xa5;
	}
	while (lo < hi) {
		size_t mid = lo + (hi - lo) / 2;
		if (code == s_dot16[mid].code) {
			return s_dot16[mid].rows;
		}
		if (code < s_dot16[mid].code) {
			hi = mid;
		} else {
			lo = mid + 1;
		}
	}
	return NULL;
}

static CTLineRef create_line(CTFontRef font, const char *string)
{
	CFStringRef str;
	CFStringRef keys[2];
	CFTypeRef values[2];
	CFDictionaryRef attrs;
	CFAttributedStringRef astr;
	CTLineRef line = NULL;

	str = CFStringCreateWithCString(kCFAllocatorDefault, string, kCFStringEncodingUTF8);
	if (str == NULL) {
		return NULL;
	}
	keys[0] = kCTFontAttributeName;
	values[0] = font;
	keys[1] = kCTForegroundColorFromContextAttributeName;
	values[1] = kCFBooleanTrue;
	attrs = CFDictionaryCreate(kCFAllocatorDefault, (const void **)keys, (const void **)values, 2,
				   &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
	if (attrs != NULL) {
		astr = CFAttributedStringCreate(kCFAllocatorDefault, str, attrs);
		if (astr != NULL) {
			line = CTLineCreateWithAttributedString(astr);
			CFRelease(astr);
		}
		CFRelease(attrs);
	}
	CFRelease(str);
	return line;
}

static BRESULT measure(NP2AFONT *fnt, const char *string, POINT_T *pt)
{
	int width = 0;
	const UINT8 *p = (const UINT8 *)string;

	if ((fnt == NULL) || (string == NULL) || (pt == NULL)) {
		return FAILURE;
	}
	while (*p) {
		UINT32 cp = first_codepoint((const char *)p);
		int len = 1;
		if ((*p & 0xe0) == 0xc0) {
			len = 2;
		} else if ((*p & 0xf0) == 0xe0) {
			len = 3;
		} else if ((*p & 0xf8) == 0xf0) {
			len = 4;
		}
		width += is_halfwidth(cp) ? (fnt->size / 2) : fnt->size;
		while ((len > 0) && *p) {
			p++;
			len--;
		}
	}
	pt->x = width;
	pt->y = fnt->size;
	return SUCCESS;
}

BRESULT fontmng_getsize(void *hdl, const char *string, POINT_T *pt)
{
	return measure((NP2AFONT *)hdl, string, pt);
}

BRESULT fontmng_getdrawsize(void *hdl, const char *string, POINT_T *pt)
{
	return measure((NP2AFONT *)hdl, string, pt);
}

FNTDAT fontmng_get(void *hdl, const char *string)
{
	NP2AFONT *fnt = (NP2AFONT *)hdl;
	FNTDAT dat;
	UINT8 *dst;
	UINT32 cp;
	BOOL half;
	int cellw, cellh, x, y;
	CTFontRef font;
	CTLineRef line;
	CGFloat xpos;

	if ((fnt == NULL) || (string == NULL)) {
		return NULL;
	}
	cp = first_codepoint(string);
	half = is_halfwidth(cp);
	cellh = fnt->size;
	cellw = half ? (fnt->size / 2) : fnt->size;
	dat = (FNTDAT)fnt->glyph;
	dat->width = cellw;
	dat->height = cellh;
	dat->pitch = cellw;
	dst = (UINT8 *)(dat + 1);
	if (cp <= 0x20 || cp == 0x3000) {
		memset(dst, 0, (size_t)cellw * cellh);
		return dat;
	}
	if (cellh == 16 && (half || !fnt->custom_full)) {
		const UINT16 *rows = dot16_rows(cp);
		if (rows != NULL) {
			for (y = 0; y < cellh; ++y) {
				for (x = 0; x < cellw; ++x) {
					dst[y * cellw + x] = (rows[y] & (0x8000u >> x)) ? FDAT_DEPTH : 0;
				}
			}
			return dat;
		}
	}

	font = half ? fnt->half : fnt->full;

	/* clear to background, draw in white */
	CGContextSetGrayFillColor(fnt->ctx, 0.0, 1.0);
	CGContextFillRect(fnt->ctx, CGRectMake(0, 0, fnt->size, fnt->size));
	line = create_line(font, string);
	if (line != NULL) {
		double width = CTLineGetTypographicBounds(line, NULL, NULL, NULL);
		xpos = floor(((CGFloat)cellw - (CGFloat)width) / 2 + 0.5);
		if (xpos < 0) {
			xpos = 0;
		}
		CGContextSetGrayFillColor(fnt->ctx, 1.0, 1.0);
		CGContextSetTextMatrix(fnt->ctx, CGAffineTransformIdentity);
		CGContextSetTextPosition(fnt->ctx, xpos, half ? fnt->half_baseline : fnt->full_baseline);
		CTLineDraw(line, fnt->ctx);
		CGContextFlush(fnt->ctx);
		CFRelease(line);
	}

	/* bitmap context rows run top to bottom in memory */
	for (y = 0; y < cellh; y++) {
		const UINT8 *src = fnt->ctxmem + (size_t)y * (size_t)fnt->size;
		for (x = 0; x < cellw; x++) {
			dst[y * cellw + x] = (src[x] >= NP2A_FONT_THRESHOLD) ? FDAT_DEPTH : 0;
		}
	}
	return dat;
}
