// Distinguish channel order, undefined components and pitched rows on
// the real runtime. The right half of each strip displays replicated A.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
typedef struct {
    D3DFORMAT format;
    unsigned bytes;
    unsigned long long texel;
    DWORD argb, zero, ones;
    const char *name;
} TextureCase;
static const TextureCase channel_cases[] = {
    {D3DFMT_L8,       1, 0xd7,       0xffd7d7d7, 0xff000000, ~0u, "L8"},
    {D3DFMT_A8,       1, 0x93,       0x93000000, 0, 0xff000000, "A8"},
    {D3DFMT_A4L4,     1, 0xb3,       0xbb333333, 0, ~0u, "A4L4"},
    {D3DFMT_R3G3B2,   1, 0xae,       0xffb66daa, 0xff000000, ~0u, "R3G3B2"},
    {D3DFMT_A8L8,     2, 0x397a,     0x397a7a7a, 0, ~0u, "A8L8"},
    {D3DFMT_A8R3G3B2, 2, 0x714d,     0x71496d55, 0, ~0u, "A8R3G3B2"},
    {D3DFMT_X4R4G4B4, 2, 0x46ab,     0xff66aabb, 0xff000000, ~0u, "X4R4G4B4"},
    {D3DFMT_L16,      2, 0x8040,     0xff808080, 0xff000000, ~0u, "L16"},
    {D3DFMT_A8B8G8R8, 4, 0x759e5b3c, 0x753c5b9e, 0, ~0u, "A8B8G8R8"},
    {D3DFMT_X8B8G8R8, 4, 0x18456ab7, 0xffb76a45, 0xff000000, ~0u, "X8B8G8R8"}
};
enum { CHANNEL_CASES = sizeof channel_cases / sizeof *channel_cases };
static const TextureCase wide_cases[] = {
    {D3DFMT_A2B10G10R10, 4, 0x8bf5873f, 0xaacf5830, 0, ~0u, "A2B10G10R10"},
    {D3DFMT_G16R16, 4, 0xa5d11ba2, 0xff1ca5ff, 0xff0000ff, ~0u, "G16R16"},
    {D3DFMT_A2R10G10B10, 4, 0x4d9a5386, 0x5536a5e1, 0, ~0u, "A2R10G10B10"},
    {D3DFMT_A16B16G16R16, 8, 0x75ad891138f0cd6aull, 0x75cd3989, 0, ~0u, "A16B16G16R16"}
};

static const TextureCase snorm_cases[] = {
    {D3DFMT_A2W10V10U10, 4, 0x9ff80080, 0xaa4000ff, 0, 0xff000000, "A2W10V10U10"},
    {D3DFMT_Q16W16V16U16, 8, 0x400080007fff2000ull, 0x8040ff00, 0, 0, "Q16W16V16U16"}
};

static const TextureCase cx_case = {
    D3DFMT_CxV8U8, 2, 0x3040, 0xff8160c6, 0xff0000ff, 0xff0000ff, "CxV8U8"
};

enum { WIDE_CASES = sizeof wide_cases / sizeof *wide_cases,
       SIGNED_CASES = sizeof snorm_cases / sizeof *snorm_cases,
       NORM_CASES = WIDE_CASES + SIGNED_CASES + 1 };

// Two stored texels, followed by the three expected colours after the
// shader maps component t to .375 + .25*t. W and Q default to one.
// L is unsigned, Q is signed and X must never supply alpha.
static const struct {
    TextureCase first;
    DWORD second, point, linear;
} bump_vertices[] = {
    {{D3DFMT_V8U8,     2, 0x7f80,     0x9f209f9f, 0, 0, "V8U8"},     0x817f,     0x9f9f209f, 0x9f60609f},
    {{D3DFMT_L6V5U5,   2, 0x01f0,     0x9f209f60, 0, 0, "L6V5U5"},   0xfe2f,     0x9f9f209f, 0x9f606080},
    {{D3DFMT_X8L8V8U8, 4, 0x00ff7f80, 0x9f209f9f, 0, 0, "X8L8V8U8"}, 0x8000817f, 0x9f9f2060, 0x9f606080},
    {{D3DFMT_Q8W8V8U8, 4, 0x807f8000, 0x2060209f, 0, 0, "Q8W8V8U8"}, 0x7f81007f, 0x9f9f6020, 0x60804060},
    {{D3DFMT_V16U16,   4, 0x7fff8000, 0x9f209f9f, 0, 0, "V16U16"},   0x80017fff, 0x9f9f209f, 0x9f60609f},
};
enum { BUMP_VERTICES = sizeof bump_vertices / sizeof *bump_vertices };

static unsigned vertex_channel_count(void)
{
    if (bump_vs) return BUMP_VERTICES;
    return channel_vs ? CHANNEL_CASES : NORM_CASES;
}

// Each cube face is visited once per format. Five formats and six
// faces repeat together after thirty strips.
static unsigned lookup_rows(void)
{
    return vertex_channel_count() * (bump_cube ? 6 : 1);
}

static const TextureCase *normalized_channel(unsigned i)
{
    if (bump_vs) return &bump_vertices[i % BUMP_VERTICES].first;
    if (channel_vs) return &channel_cases[i];
    if (i < WIDE_CASES) return &wide_cases[i];
    if (i < WIDE_CASES + SIGNED_CASES) return &snorm_cases[i-WIDE_CASES];
    return &cx_case;
}

// Both horizontal normals have Z = 0. Their equal mix points at
// the viewer. The signed pass also samples an oblique normal.
static unsigned cx_color(unsigned pass, unsigned x)
{
    if (x >= 64) return 0xffffff;
    if (pass == FP_LINEAR) return 0x8080ff;
    if (pass == FP_SIGNED) return x >= 32 ? 0x3fb0e3 : 0x800080;
    return x >= 32 ? 0xff8080 : 0x008080;
}

// The two smallest codes must both read as -1. For the low-bit pass,
// filter first, then magnify one signed step to a quarter of full scale.
static unsigned long long snorm_pair(D3DFORMAT f, unsigned col, BOOL limits)
{
    BOOL ten = f == D3DFMT_A2W10V10U10;
    unsigned sign = ten ? 512 : 32768, mask = 2*sign-1;
    unsigned u = limits ? (col ? sign-1 : sign)   : (col ? 1 : mask);
    unsigned v = limits ? (col ? sign+1 : sign-1) : (col ? mask : 1);
    unsigned w = limits ? (col ? sign-1 : sign+1) : (col ? 1 : mask-1);
    if (ten) return u | (v << 10) | (w << 20) | ((col+1) << 30);
    unsigned q = limits ? (col ? sign : sign-1) : (col ? 0 : mask);
    return u | (v << 16) | ((unsigned long long)w << 32) | ((unsigned long long)q << 48);
}

static unsigned snorm_color(unsigned pass, unsigned x, unsigned y)
{
    BOOL ten = y < SIDE/2, middle = pass == FP_LINEAR, right = (x & 32) != 0;
    if (pass == FP_SIGNED) {
        unsigned a = ten ? (right ? 138 : 117) : (right ? 32 : 159);
        return x < 64 ? (right ? 0x9f209f : 0x209f20) : 0x010101 * a;
    }
    unsigned r = middle ? 128 : right ? 191 : 64;
    unsigned g = middle ? 128 : right ? 64 : 191;
    unsigned b = middle ? 96 : right ? 191 : 0;
    unsigned a = ten ? (middle ? 128 : right ? 170 : 85) : (middle ? 96 : right ? 128 : 64);
    return x < 64 ? (r << 16) | (g << 8) | b : 0x010101 * a;
}

static const TextureCase *selected_channels(void)
{
    return cxv8u8 ? &cx_case : snorm ? snorm_cases : unorm ? wide_cases : channel_cases;
}

static unsigned channel_count(void)
{
    return cxv8u8 ? 1 : snorm ? sizeof snorm_cases / sizeof *snorm_cases :
           unorm ? sizeof wide_cases / sizeof *wide_cases : CHANNEL_CASES;
}

static unsigned channel_height(void)
{
    return (SIDE + channel_count()-1) / channel_count();
}

// Amplify the low bits before writing to the back buffer. An early
// conversion to 8-bit channels would erase both texels entirely.
static unsigned long long unorm_pair(D3DFORMAT f, unsigned col)
{
    unsigned r = col ? 3 : 1, g = col ? 1 : 3, b = col ? 2 : 0;
    if (f == D3DFMT_A2B10G10R10 || f == D3DFMT_A2R10G10B10) {
        unsigned shift = f == D3DFMT_A2B10G10R10 ? 0 : 20;
        return (r << shift) | (g << 10) | (b << (20-shift)) | ((col+1) << 30);
    }
    return r | (g << 16) | ((unsigned long long)b << 32) | ((unsigned long long)g << 48);
}

static unsigned unorm_color(unsigned pass, unsigned x, unsigned y)
{
    D3DFORMAT f = wide_cases[y*WIDE_CASES/SIDE].format;
    BOOL middle = pass == FP_LINEAR, right = (x & 32) != 0;
    unsigned r = middle ? 128 : right ? 191 : 64;
    unsigned g = middle ? 128 : right ? 64 : 191;
    unsigned b = f == D3DFMT_G16R16 ? 255 : middle ? 64 : right ? 128 : 0;
    unsigned a = f == D3DFMT_G16R16 ? 255 : f == D3DFMT_A16B16G16R16 ? g :
                 middle ? 128 : right ? 170 : 85;
    return x < 64 ? (r << 16) | (g << 8) | b : 0x010101 * a;
}

// Two texels on the second row. The first row catches an ignored pitch.
// Preserve the low two bits of L16 and magnify them in the vertex shader.
static BOOL vertex_channel_rows(unsigned i, const D3DLOCKED_RECT *r, BOOL active)
{
    const TextureCase *c = normalized_channel(i);
    unsigned n = c->bytes;
    if (!r->pBits || r->Pitch < (int)(2*n) || r->Pitch >= 0x40000000) return FALSE;
    BOOL l16 = c->format == D3DFMT_L16;
    DWORD left = l16 ? 1 : (DWORD)c->texel;
    DWORD right = bump_vs ? bump_vertices[i % BUMP_VERTICES].second : l16 ? 3 : ~left;
    if (!active) left = right = 0;
    for (unsigned j = 0; j < n; ++j) {
        BYTE *p = (BYTE *)r->pBits + j;
        p[0] = p[n] = 0x5a;
        p[r->Pitch] = (BYTE)(left >> (8*j));
        p[r->Pitch+n] = (BYTE)(right >> (8*j));
    }
    return TRUE;
}

// Store one endpoint on each of two slices. Use the lower right texel
// only. Reading the wrong row or column must change the result.
static BOOL bump_volume_rows(unsigned i, const D3DLOCKED_BOX *box)
{
    if (!box->pBits || i >= BUMP_VERTICES) return FALSE;
    const TextureCase *t = &bump_vertices[i].first;
    if (box->RowPitch < (int)(2 * t->bytes)) return FALSE;
    for (unsigned z = 0; z < 2; ++z) {
        BYTE *p = (BYTE *)box->pBits + z * box->SlicePitch;
        DWORD raw = z ? bump_vertices[i].second : (DWORD)t->texel;
        for (unsigned j = 0; j < t->bytes; ++j) {
            p[j] = p[j+t->bytes] = p[box->RowPitch+j] = 0x5a;
            p[box->RowPitch+t->bytes+j] = (BYTE)(raw >> (8*j));
        }
    }
    return TRUE;
}

static unsigned norm_vertex_color(unsigned pass, unsigned x, unsigned y)
{
    unsigned i = y*lookup_rows() / SIDE;
    if (bump_vs) {
        i %= BUMP_VERTICES;
        DWORD value = (pass == FP_VERTEX_LINEAR || pass == FP_LINEAR) ? bump_vertices[i].linear :
                      x & 32 ? bump_vertices[i].point : bump_vertices[i].first.argb;
        return x < 64 ? value & 0xffffff : (value >> 24) * 0x010101;
    }
    if (channel_vs) {
        const TextureCase *c = &channel_cases[i];
        // Complement only stored components. Their midpoint rounds to
        // 128, including the amplified L16 midpoint (2*16384/65535).
        DWORD mask = c->ones ^ c->zero;
        DWORD left = c->format == D3DFMT_L16 ? 0xff404040 : c->argb;
        DWORD right = left ^ mask, mid = c->zero | (0x80808080u & mask);
        DWORD value = pass == FP_VERTEX_LINEAR ? mid : x & 32 ? right : left;
        return x < 64 ? value & 0xffffff : (value >> 24) * 0x010101;
    }
    unsigned filter = pass == FP_VERTEX ? FP_POINT : FP_LINEAR;
    if (i < WIDE_CASES) return unorm_color(filter, x, i*(SIDE / WIDE_CASES));
    if (i < WIDE_CASES + SIGNED_CASES) return snorm_color(filter, x, (i-WIDE_CASES)*(SIDE / SIGNED_CASES));
    // Join (0,0,1) and (1,0,0). A decoder which just sets Z to
    // zero would pass point samples of two horizontal normals.
    if (x >= 64) return 0xffffff;
    // D3D9 SW vertex processing interpolates the decoded endpoints.
    if (filter == FP_LINEAR) return 0xbf80bf;
    return x >= 32 ? 0xff8080 : 0x8080ff;
}

static unsigned channel_color(unsigned x, unsigned y)
{
    const TextureCase *channels = selected_channels();
    unsigned i = y / channel_height(), column = ((x % 64) * 2 + 1) * 3 / 128;
    DWORD argb = column == 0 ? channels[i].zero : column == 1 ? channels[i].argb : channels[i].ones;
    return x < 64 ? argb & 0xffffff : (argb >> 24) * 0x010101;
}

static BOOL draw_channels(void)
{
    const TextureCase *channels = selected_channels();
    for (unsigned i = 0; i < channel_count(); ++i) {
        const char *name = channels[i].name;
        unsigned n = channels[i].bytes;
        TRY(name, IDirect3DDevice9_CreateTexture(dev, 3, 2, 1, 0, channels[i].format,
                                                 D3DPOOL_MANAGED, &dynamic, NULL));
        D3DLOCKED_RECT r;
        TRY("Lock channel texture", IDirect3DTexture9_LockRect(dynamic, 0, &r, NULL, 0));
        BOOL ok = r.pBits && r.Pitch >= 3*(int)n && r.Pitch < 0x40000000;
        if (ok) for (unsigned j = 0; j < n; ++j) {
            BYTE *p = (BYTE *)r.pBits + j;
            p[0] = p[n] = p[2*n] = 0x5a;
            p[r.Pitch] = 0;
            p[r.Pitch+n] = (BYTE)(channels[i].texel >> (8*j));
            p[r.Pitch+2*n] = 255;
        }
        TRY("Unlock channel texture", IDirect3DTexture9_UnlockRect(dynamic, 0));
        if (!ok) return fail("Channel pitch");
        TRY(name, IDirect3DDevice9_SetTexture(dev, 0, (IDirect3DBaseTexture9 *)dynamic));
        for (unsigned alpha = 0; alpha < 2; ++alpha) {
            TRY("Channel selection", IDirect3DDevice9_SetTextureStageState(dev, 0, D3DTSS_COLORARG1,
                 D3DTA_TEXTURE | (alpha ? D3DTA_ALPHAREPLICATE : 0)));
            Screen v[4];
            for (unsigned j = 0; j < 4; ++j) {
                unsigned row = channel_height()*(i + (j >> 1));
                float x = (width-SIDE)/2.f + 64*(alpha + (j&1)) - .5f;
                float y = (height-SIDE)/2.f + (row > SIDE ? SIDE : row) - .5f;
                v[j] = (Screen){x, y, .5f, 1, 0xffffffff, (float)(j & 1), .75f};
            }
            TRY(name, IDirect3DDevice9_DrawPrimitiveUP(dev, D3DPT_TRIANGLESTRIP, 2, v, sizeof(Screen)));
        }
        TRY("Unbind channel texture", IDirect3DDevice9_SetTexture(dev, 0, NULL));
        release_dynamic();
    }
    TRY("Restore colour", IDirect3DDevice9_SetTextureStageState(dev, 0, D3DTSS_COLORARG1, D3DTA_TEXTURE));
    return TRUE;
}
