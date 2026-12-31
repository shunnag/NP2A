/* NT5 hardware mouse pointer for the integrated display. Submit RAM
 * packets synchronously while the active surface is pinned by lock.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
typedef struct {
    DWORD version, size, command, operation;
    LONG x, y;
    DWORD offset, bytes;
} PointerPacket;

typedef struct {
    PointerPacket header;
    WORD hot_x, hot_y, width, height, pitch, format;
    BYTE data[];
} PointerImage;
_Static_assert(sizeof(PointerPacket) == 32 && offsetof(PointerImage,data) == 44, "NPDISP pointer packet");

static BOOL pointer_surface(const SURFOBJ *surface)
{
    return primary && primary->registers && surface && surface->hsurf == primary->surface &&
           surface->dhpdev == (DHPDEV)primary &&
           nd2_features3(primary->registers[ND2_GPU_FEATURES3/4],ND2_PAGE_CURSOR);
}

static BOOL pointer_position(DWORD operation, LONG x, LONG y)
{
    PointerPacket q = {0x10000,sizeof q,ND2_SET_POINTER,operation,x,y,0,0};
    return packet8(primary->registers,ND2_SET_POINTER,&q);
}

static BOOL pointer_rows(const SURFOBJ *bits, unsigned row, unsigned rows, ULONG format)
{
    if (!bits || !bits->pvScan0 || bits->iType != STYPE_BITMAP || bits->iBitmapFormat != format ||
        bits->sizlBitmap.cy < (LONG)rows) return FALSE;
    ULONG stride = bits->lDelta < 0 ? 0u - (ULONG)bits->lDelta : (ULONG)bits->lDelta;
    if (!row || !rows || stride < row || stride > 0x7fffffffu ||
        rows-1 > (0x7fffffffu-row)/stride) return FALSE;
    ULONG span = (rows-1) * stride;
    if (bits->cjBits < span+row) return FALSE;
    // pvScan0 can point at the last physical row of a bottom-up DIB.
    if (bits->pvBits) {
        ULONG_PTR scan = (ULONG_PTR)bits->pvScan0, base = (ULONG_PTR)bits->pvBits;
        if (scan < base || scan-base > bits->cjBits-row) return FALSE;
        if (bits->lDelta < 0) return span <= scan-base;
        return span <= bits->cjBits-row-(scan-base);
    }
    return TRUE;
}

// Windows may already have translated the colour XOR plane to desktop
// codes. Expand 565 only after GDI has applied any palette translation.
static BOOL pointer_colors(BYTE *dst, const BYTE *src, unsigned w, unsigned depth, XLATEOBJ *xlate)
{
    BOOL translate = xlate && !(xlate->flXlate & XO_TRIVIAL);
    for (unsigned i = 0; i < w; ++i, dst+=4) {
        ULONG v;
        if (depth < 8) {
            unsigned start = i*depth;
            v = (src[start/8] >> (8-depth-(start & 7))) & ((1u<<depth)-1);
        } else {
            v = 0;
            for (unsigned k=0; k<depth/8; ++k) v |= (ULONG)src[i*(depth/8)+k] << (8*k);
        }
        if (translate) {
            if (xlate->flXlate & XO_TABLE) {
                if (!xlate->pulXlate || v >= xlate->cEntries) return FALSE;
                v = xlate->pulXlate[v];
            } else {
                v = XLATEOBJ_iXlate(xlate,v);
                if (v == 0xffffffffu) return FALSE;
            }
        }
        if (translate ? primary->bpp == 16 : depth == 16) {
            dst[0] = ((v & 31)*33) >> 2;
            dst[1] = (((v >> 5) & 63)*65) >> 4;
            dst[2] = (((v >> 11) & 31)*33) >> 2;
        } else {
            dst[0] = (BYTE)v;
            dst[1] = (BYTE)(v>>8);
            dst[2] = (BYTE)(v>>16);
        }
    }
    return TRUE;
}

static BOOL set_pointer(const SURFOBJ *mask, const SURFOBJ *color, XLATEOBJ *xlate,
                        LONG hx, LONG hy, LONG x, LONG y, FLONG flags)
{
    BOOL alpha = !!(flags & SPS_ALPHA);
    const SURFOBJ *size = color ? color : mask;
    if (!size || (alpha && !color)) return FALSE;
    unsigned w = size->sizlBitmap.cx, h = size->sizlBitmap.cy;
    if (!color) {
        if (h & 1) return FALSE;
        h /= 2;
    }
    if (w > 256 || h > 256 || (unsigned)hx >= w || (unsigned)hy >= h) return FALSE;
    unsigned mask_pitch = alpha ? 0 : ((w+15)/16)*2;
    unsigned mask_bytes = (w+7)/8;
    if (!alpha && (!pointer_rows(mask,mask_bytes,color ? h : 2*h,BMF_1BPP) ||
                   mask->sizlBitmap.cx != (LONG)w)) return FALSE;
    unsigned pitch = mask_pitch, count = mask_bytes, format = 0x101, depth = 0;
    if (color) {
        switch (color->iBitmapFormat) {
        case BMF_1BPP: depth = 1; break;
        case BMF_4BPP: depth = 4; break;
        case BMF_8BPP: depth = 8; break;
        case BMF_16BPP: depth = 16; break;
        case BMF_24BPP: depth = 24; break;
        case BMF_32BPP: depth = 32; break;
        default: return FALSE;
        }
        if (alpha && depth != 32) return FALSE;
        if (!alpha) {
            if (xlate && (xlate->flXlate & (XO_FROM_CMYK|XO_DEVICE_ICM|XO_TO_MONO))) return FALSE;
            if (depth < 16 && (!xlate || !(xlate->flXlate & XO_TABLE) || (xlate->flXlate & XO_TRIVIAL)))
                return FALSE;
            if (depth == 16 && primary->bpp != 16 && (!xlate || (xlate->flXlate & XO_TRIVIAL))) return FALSE;
        }
        format = alpha ? 0x2000 : 0x2001;
        count = (w*depth+7)/8;
        pitch = w*4;
        if (!pointer_rows(color,count,h,color->iBitmapFormat)) return FALSE;
    }
    ULONG bytes = sizeof(PointerImage) + h*(mask_pitch+pitch);
    PointerImage *p = EngAllocMem(FL_ZERO_MEMORY,bytes,0x50325352u);
    if (!p) return FALSE;
    p->header = (PointerPacket){0x10000,bytes,ND2_SET_POINTER,alpha ? 5u : 1u,
                                x,y,sizeof(PointerPacket),bytes-sizeof(PointerPacket)};
    p->hot_x=hx; p->hot_y=hy; p->width=w; p->height=h; p->pitch=pitch; p->format=format;
    for (unsigned row=0; row<h; ++row) {
        if (!alpha) {
            const BYTE *a = (BYTE *)mask->pvScan0 + (LONG)row * mask->lDelta;
            for (unsigned i=0; i<mask_bytes; ++i) p->data[row*mask_pitch+i] = a[i];
        }
        const BYTE *b = color ? (BYTE *)color->pvScan0 + (LONG)row * color->lDelta :
                                (BYTE *)mask->pvScan0 + (LONG)(h+row) * mask->lDelta;
        BYTE *dst = p->data + h*mask_pitch + row*pitch;
        if (!color || alpha) {
            for (unsigned i=0; i<count; ++i) dst[i] = b[i];
        } else if (!pointer_colors(dst,b,w,depth,xlate)) {
            EngFreeMem(p);
            return FALSE;
        }
    }
    BOOL ok = packet8(primary->registers,ND2_SET_POINTER,p);
    EngFreeMem(p);
    return ok;
}

ULONG APIENTRY DrvSetPointerShape(SURFOBJ *so, SURFOBJ *mask, SURFOBJ *color, XLATEOBJ *xlate,
                                  LONG hx, LONG hy, LONG x, LONG y, RECTL *exclude, FLONG flags)
{
    (void)exclude;
    ULONG result = SPS_DECLINE;
    EngAcquireSemaphore(lock);
    if (pointer_surface(so)) {
        if (set_pointer(mask,color,xlate,hx,hy,x,y,flags)) result = SPS_ACCEPT_NOEXCLUDE;
        else pointer_position(4,0,0);
    }
    EngReleaseSemaphore(lock);
    return result;
}

void APIENTRY DrvMovePointer(SURFOBJ *so, LONG x, LONG y, RECTL *exclude)
{
    (void)exclude;
    EngAcquireSemaphore(lock);
    if (pointer_surface(so)) pointer_position(x < 0 ? 3 : 2,x,y);
    EngReleaseSemaphore(lock);
}
