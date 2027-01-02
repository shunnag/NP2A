// Optional Glide adapter extension. No public D3D capability depends on it.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#pragma once

// The display driver answers a private ExtEscape with no payload. Only
// after this handshake may the DLL put a mode and 16-bit grDepthBiasLevel
// into a ZBIAS token. D3D8 applications normally use levels 0 through 16.
enum {
    RS8_GLIDE_QUERY = 0x52534744, RS8_GLIDE_REPLY = 0x475a0001,
    RS8_GLIDE_TAG = 0x47500000, RS8_GLIDE_Z = 0x5800,
    RS8_GLIDE_MIP_QUERY = 0x5253474d, RS8_GLIDE_MIP_REPLY = 0x474d0001,
    RS8_GLIDE_MIP_TAG = 0x4d800000,
    RS8_GLIDE_TMU_QUERY = 0x52534746, RS8_GLIDE_TMU_REPLY = 0x47460001,
    // 512, 1024 and 2048 tops use H5's 2048-based LOD numbering.
    RS8_GLIDE_BIG_QUERY = 0x52534762, RS8_GLIDE_BIG_REPLY = 0x47620001,
    // Signed TMU1/TMU0/FBI equations through the private ps_1_4 endpoint.
    RS8_GLIDE_COMBINE_QUERY = 0x52534743, RS8_GLIDE_COMBINE_REPLY = 0x47430001,
    RS8_GLIDE_TMU_TAG = 0x4e800000,
    RS8_GLIDE_FOG_QUERY = 0x52534748, RS8_GLIDE_FOG_REPLY = 0x47480001,
    RS8_GLIDE_FOG_TAG = 0x50000000, RS8_GLIDE_FOG_TMU = 0x08000000,
    RS8_GLIDE_FOG_REG = 80,
    // The WGL companion can combine linear eye-space fog with ordinary
    // Glide Z, retaining the integer depth comparison and bias.
    RS8_GLIDE_EYE_QUERY = 0x52534765, RS8_GLIDE_EYE_REPLY = 0x47650001,
    RS8_GLIDE_ALPHA_QUERY = 0x52534741, RS8_GLIDE_ALPHA_REPLY = 0x47410001,
    RS8_GLIDE_ALPHA = RS8_GLIDE_Z + 5, RS8_GLIDE_ALPHA_TAG = 0x5ac00,
    RS8_GLIDE_DITHER_QUERY = 0x52534749, RS8_GLIDE_DITHER_REPLY = 0x47490001,
    RS8_GLIDE_DITHER_TAG = 0x20000000, RS8_GLIDE_SMALL = 0x80000000u,
    RS8_GLIDE_2X2 = 0x47443232, RS8_GLIDE_4X4 = 0x47443434,
    RS8_GLIDE_MULT2 = 0x100, RS8_GLIDE_ADD2 = 0x200,
    // Read-only display status. Bits 0..9 and 16..26 are the vertical
    // and horizontal counters. The tag includes the raster-valid bit.
    RS8_GLIDE_BEAM_QUERY = 0x52534742, RS8_GLIDE_BEAM_TAG = 0x48004000,
    // Eight completed swap intervals. The query uses a separate DWORD
    // output so all 32 bits survive the signed return from ExtEscape.
    RS8_GLIDE_HISTORY_ON = 0x5253474f, RS8_GLIDE_HISTORY_OFF = 0x52534757,
    RS8_GLIDE_HISTORY_QUERY = 0x52534759, RS8_GLIDE_HISTORY_REPLY = 0x47590001,
    // The five output words follow the Glide 2 GrSstPerfStats_t ABI.
    RS8_GLIDE_STATS_ON = 0x5253504f, RS8_GLIDE_STATS_OFF = 0x52535057,
    RS8_GLIDE_STATS_QUERY = 0x52535059, RS8_GLIDE_STATS_REPLY = 0x47530001,
    // No input queries the mask, a DWORD changes mode, two DWORDs
    // also reload the shift register even when the pattern is equal.
    RS8_GLIDE_STIPPLE = 0x5253504d, RS8_GLIDE_STIPPLE_REPLY = 0x47500002,
    RS8_STAT_IN = 0, RS8_STAT_CHROMA, RS8_STAT_DEPTH, RS8_STAT_ALPHA, RS8_STAT_OUT, RS8_STAT_COUNT,
    RS8_GLIDE_BLANK = 0x8000, RS8_GLIDE_BUSY = 1 << 29, RS8_GLIDE_PENDING = 1 << 28,
    RS8_GLIDE_SWAP_TAG = 0x47574800,
    // Advancing the DirectDraw chain without a scanout switch
    // makes the visible page accessible to the same D3D8 device.
    RS8_GLIDE_PAGE_QUERY = 0x52534750, RS8_GLIDE_PAGE_REPLY = 0x47500001,
    RS8_GLIDE_PAGE_TAG = 0x47575000,
    RS8_GLIDE_TRIPLE_QUERY = 0x52534754, RS8_GLIDE_TRIPLE_REPLY = 0x47540001,
    RS8_GLIDE_PAGE_STEP = 0x47575432,
    // D3D8 only exposes XRGB for the chain. A Glide 3 context may
    // opt in to alpha storage after checking the display driver.
    RS8_GLIDE_8888_QUERY = 0x52534738, RS8_GLIDE_8888_REPLY = 0x47380001,
    // A 4x or 8x chain also requires the corresponding 2x format.
    // ACTIVE returns the exact tag accepted on the owning context.
    // RSH and GH distinguish H5 8x from the older RS8/G8 identifiers.
    RS8_GLIDE_SS8_QUERY = 0x52534851, RS8_GLIDE_SS8_ACTIVE = 0x52534841,
    RS8_GLIDE_SS8_TAG = 0x47485338, RS8_GLIDE_SS8_REPLY = 0x52534852,
    RS8_GLIDE_SS8A1_TAG = 0x47484131, RS8_GLIDE_SS8A8_TAG = 0x47484138,
    RS8_GLIDE_SS4_QUERY = 0x52533451, RS8_GLIDE_SS4_ACTIVE = 0x52533441,
    RS8_GLIDE_SS4_TAG = 0x47345334, RS8_GLIDE_SS4_REPLY = 0x52533452,
    RS8_GLIDE_SS4A1_TAG = 0x47344131, RS8_GLIDE_SS4A8_TAG = 0x47344138,
    RS8_GLIDE_SS2A8_QUERY = 0x52533851, RS8_GLIDE_SS2A8_ACTIVE = 0x52533841,
    RS8_GLIDE_SS2A8_TAG = 0x47324138, RS8_GLIDE_SS2A8_REPLY = 0x52533852,
    RS8_GLIDE_SS2A1_QUERY = 0x52534151, RS8_GLIDE_SS2A1_ACTIVE = 0x52534141,
    RS8_GLIDE_SS2A1_TAG = 0x47324131, RS8_GLIDE_SS2A1_REPLY = 0x52534152,
    RS8_GLIDE_SS2_QUERY = 0x52533251, RS8_GLIDE_SS2_ACTIVE = 0x52533241,
    RS8_GLIDE_SS2_TAG = 0x47325332, RS8_GLIDE_SS2_REPLY = 0x52533252,
    RS8_GLIDE_1555_ACTIVE = 0x52533541, RS8_GLIDE_1555_TAG = 0x47354131,
    RS8_GLIDE_1555 = 0x47350000,
    RS8_GLIDE_EQ565 = 0x47450000,
    RS8_GLIDE_EQ_QUERY = 0x52534551, RS8_GLIDE_EQ_REPLY = 0x52534552,
    RS8_GLIDE_WINDOW_QUERY = 0x52535751, RS8_GLIDE_WINDOW_ACTIVE = 0x52535741,
    RS8_GLIDE_WINDOW_REPLY = 0x52535752, RS8_GLIDE_WINDOW_TAG = 0x47574138,
    // A window can restore both stencil and Z on a separate texture.
    RS8_GLIDE_WINDOW_BUFFER_QUERY = 0x52535742, RS8_GLIDE_WINDOW_BUFFER_REPLY = 0x47574201,
    RS8_GLIDE_8888_ACTIVE = 0x52534739, RS8_GLIDE_8888_TAG = 0x47384131,
    RS8_GLIDE_Z24_QUERY = 0x5253475a, RS8_GLIDE_Z24_REPLY = 0x475a0002,
    RS8_GLIDE_PREFOG_QUERY = 0x52534766, RS8_GLIDE_PREFOG_REPLY = 0x47660001,
    RS8_GLIDE_AUX_QUERY = 0x5253477a, RS8_GLIDE_AUX_REPLY = 0x477a0000,
    RS8_GLIDE_AUX_RECT_QUERY = 0x52534778, RS8_GLIDE_AUX_RECT_REPLY = 0x47780001,
    // Format enumeration precedes device creation. This says nothing
    // about ownership of the active target or any LFB mapping.
    RS8_GLIDE_S8Z24_QUERY = 0x52534773, RS8_GLIDE_S8Z24_REPLY = 0x47730001,
    RS8_GLIDE_AUX_READ = 0x475a5231, RS8_GLIDE_AUX_WRITE = 0x475a5731,
    RS8_GLIDE_AUX_RECT_READ = 0x475a5232, RS8_GLIDE_AUX_RECT_WRITE = 0x475a5732,
    // Rebinding a texture auxiliary buffer restores both Z and
    // stencil, unlike the depth-only Z32 linear write.
    RS8_GLIDE_BUFFER_QUERY = 0x52534772, RS8_GLIDE_BUFFER_REPLY = 0x47720001,
    RS8_GLIDE_AUX_LOAD = 0x475a5431,
    // Separate query so 0.8.105 clients keep the same reply value.
    RS8_GLIDE_TALL_QUERY = 0x52534774, RS8_GLIDE_TALL_REPLY = 0x47740001,
    RS8_GLIDE_CONTROL_TAG = 0x47000000, RS8_GLIDE_PREFOG_BIT = 0x08000000
};

static inline unsigned rs8_glide_h5_tag(unsigned samples, int rgba, int five)
{
    if (samples == 8) return rgba ? RS8_GLIDE_SS8A8_TAG : five ? RS8_GLIDE_SS8A1_TAG : RS8_GLIDE_SS8_TAG;
    if (samples == 4) return rgba ? RS8_GLIDE_SS4A8_TAG : five ? RS8_GLIDE_SS4A1_TAG : RS8_GLIDE_SS4_TAG;
    return 0;
}

// D3D8 has no separate alpha states. In an opted-in 32-bit context
// the eight stencil bits stay in place. The reserved upper bits carry
// the high byte of the Z bias, the alpha equation and two D3DBLEND
// factors (1, 2, 5, 6, 7 or 8). A zero control uses ordinary D3D rules.
static inline unsigned rs8_glide_control(unsigned ref, int level, unsigned op, unsigned src, unsigned dst)
{
    if (!op || op > 3 || !src || src > 8 || src == 3 || src == 4 ||
        !dst || dst > 8 || dst == 3 || dst == 4) return 0;
    return RS8_GLIDE_CONTROL_TAG | ((unsigned)level & 0xff0000) | ((op - 1) << 14) |
           ((src - 1) << 11) | ((dst - 1) << 8) | (ref & 255);
}

static inline unsigned rs8_glide_control_valid(unsigned word)
{
    return word && word == rs8_glide_control(word, (int)(word & 0xff0000), 1 + ((word >> 14) & 3),
                                              1 + ((word >> 11) & 7), 1 + ((word >> 8) & 7));
}

// A Glide fast fill honors the individual colour and stencil write
// masks. Keep ordinary Direct3D clears in their original encoding.
static inline unsigned rs8_glide_clear(unsigned flags, unsigned rgba, unsigned stencil)
{
    if (!flags || flags > 7) return 0;
    unsigned c = flags & 1 ? rgba & 15 : 15;
    unsigned s = flags & 4 ? stencil & 255 : 255;
    return c == 15 && s == 255 ? flags : 0x47380000u | (s << 8) | (c << 4) | flags;
}

static inline unsigned rs8_glide_beam_valid(unsigned sample)
{
    return (sample & 0xc8007c00u) == RS8_GLIDE_BEAM_TAG;
}

// Each nondefault request lives in its own Direct3D context. Vary a
// harmless bit so even consecutive identical intervals reach the DDI.
static inline unsigned rs8_glide_swap(unsigned interval, unsigned phase)
{
    return interval <= 255 ? RS8_GLIDE_SWAP_TAG | ((phase & 1) << 8) | interval : 0;
}

static inline unsigned rs8_glide_swap_valid(unsigned token)
{
    return (token & ~511u) == RS8_GLIDE_SWAP_TAG;
}

static inline unsigned rs8_glide_page_valid(unsigned token)
{
    return (token & ~1u) == RS8_GLIDE_PAGE_TAG || token == RS8_GLIDE_PAGE_STEP;
}

// A selection never changes scanout. With three pages, the visible
// one is reached by first rotating past the other hidden page.
static inline unsigned rs8_glide_page_matches(unsigned token, unsigned scan, unsigned current,
                                              unsigned target, unsigned next)
{
    if (current == target || target == next) return 0;
    if (token == RS8_GLIDE_PAGE_STEP) return scan == current && current != next;
    if (token == (RS8_GLIDE_PAGE_TAG | 1)) return scan == next;
    return token == RS8_GLIDE_PAGE_TAG && scan == target;
}

static inline unsigned rs8_glide_tag(unsigned mode, int bias)
{
    return mode && mode <= 4 ? RS8_GLIDE_TAG | (mode << 16) | ((unsigned)bias & 65535) : 0;
}

static inline unsigned rs8_glide_mode(unsigned token)
{
    unsigned mode = (token - RS8_GLIDE_TAG) >> 16;
    return mode && mode <= 4 ? RS8_GLIDE_Z | mode : 0;
}

// No Z bias is needed with an alpha plane. Reuse those bits for
// the two RGB selectors (including pre-fog colour) and two alpha
// selectors. Zero alpha flags preserve Glide's ONE/ZERO defaults.
static inline unsigned rs8_glide_alpha_valid(unsigned bits)
{
    unsigned a = (bits >> 2) & 15, b = bits >> 6;
    return (a <= 7 || a == 15) && (b <= 7 || b == 15);
}

// Extended 565/1555 control. Bits 0..9 hold the two alpha and RGB
// factors. Bits 10..11 carry the dither matrix after DP2 translation.
// Bits 12..13 and 14..15 select independent RGB and alpha equations.
static inline unsigned rs8_glide_eq_valid(unsigned bits)
{
    unsigned a = (bits >> 2) & 15, b = (bits >> 6) & 15;
    return (a <= 9 || a == 15) && (b <= 9 || b == 15) &&
           ((bits >> 10) & 3) < 3 && ((bits >> 12) & 3) < 3 && ((bits >> 14) & 3) < 3;
}

// Wrap a Z-mode 1 tag, retaining any fog, TMU and dither fields.
// Older decoders reject mode 5. Restore mode 1 for validation by
// the ordinary tag decoders before accepting the alpha request.
static inline unsigned rs8_glide_alpha_tag(unsigned token, unsigned bits)
{
    return ((token >> 16) & 7) == 1 && rs8_glide_alpha_valid(bits) ?
           (token & ~0x7ffffu) | RS8_GLIDE_ALPHA_TAG | bits : 0;
}

static inline unsigned rs8_glide_alpha_base(unsigned token)
{
    return (token & 0x7fc00u) == RS8_GLIDE_ALPHA_TAG && rs8_glide_alpha_valid(token & 1023) ?
           (token & ~0x7ffffu) | (1u << 16) : 0;
}

// The second escape enables two 2-bit mip selectors alongside Z/W.
// 0 keeps ordinary filtering, 1 truncates, 2 dithers before truncating.
// Keep the original tag when no selector is active, including depth-off.
static inline unsigned rs8_glide_mip_tag(unsigned mode, int bias, unsigned selectors)
{
    if (!selectors) return rs8_glide_tag(mode, bias);
    return RS8_GLIDE_MIP_TAG | (selectors << 19) | (mode << 16) | ((unsigned)bias & 65535);
}

static inline unsigned rs8_glide_selectors(unsigned token)
{
    if ((token & 0xff800000u) != RS8_GLIDE_MIP_TAG || ((token >> 16) & 7) > 4) return 0;
    unsigned s = (token >> 19) & 15;
    return (s & 3) == 3 || (s >> 2) == 3 ? 0 : s;
}

// With this tag only, a ps_1_4 Glide draw can supply tDetail, LOD
// range and parity in the two otherwise unused D3DTSS_BORDERCOLORs.
static inline unsigned rs8_glide_tmu_tag(unsigned mode, int bias, unsigned selectors)
{
    return RS8_GLIDE_TMU_TAG | (selectors << 19) | (mode << 16) | ((unsigned)bias & 65535);
}

static inline unsigned rs8_glide_tmu_valid(unsigned token)
{
    unsigned s = (token >> 19) & 15;
    return (token & 0xff800000u) == RS8_GLIDE_TMU_TAG && ((token >> 16) & 7) <= 4 &&
           (s & 3) != 3 && (s >> 2) != 3;
}

// A negotiated TL triangle repurposes its point-size slot as one linear
// FBI plane. 1 = alpha, 2 = Q (including Glide 3 fog coordinates), 3 = Z.
// Neither the reciprocal W for depth nor either TMU needs to match it.
static inline unsigned rs8_glide_fog_tag(unsigned depth, int bias, unsigned selectors,
                                         unsigned tmu, unsigned fog)
{
    return RS8_GLIDE_FOG_TAG | (tmu ? RS8_GLIDE_FOG_TMU : 0) |
           ((fog & 3) << 23) | ((fog & 0x300) << 17) |
           (selectors << 19) | (depth << 16) | ((unsigned)bias & 65535);
}

static inline unsigned rs8_glide_fog_mode(unsigned token)
{
    unsigned mode = (token >> 23) & 3;
    if ((token >> 28) != (RS8_GLIDE_FOG_TAG >> 28) || !mode ||
        !rs8_glide_tmu_valid(RS8_GLIDE_TMU_TAG | (token & 0x7fffff))) return 0;
    return mode | ((token >> 17) & 0x300);
}

// The depth, mipmap, TMU and fog tags leave bits 29 and 31 free.
// DITHERENABLE itself remains an ordinary Boolean for D3D and for
// old drivers. No extra DP2 state or pointers cross the interface.
static inline unsigned rs8_glide_dither_tag(unsigned token, unsigned mode)
{
    if (mode != 1 && mode != 2) return token;
    return token | RS8_GLIDE_DITHER_TAG | (mode == 1 ? RS8_GLIDE_SMALL : 0);
}

static inline unsigned rs8_glide_dither_mode(unsigned token)
{
    if (!(token & RS8_GLIDE_DITHER_TAG)) return 0;
    unsigned base = token & ~(RS8_GLIDE_DITHER_TAG | RS8_GLIDE_SMALL);
    if (base && !rs8_glide_mode(base) && !rs8_glide_selectors(base) &&
        !rs8_glide_tmu_valid(base) && !rs8_glide_fog_mode(base)) return 0;
    return (token & RS8_GLIDE_SMALL) ? RS8_GLIDE_2X2 : RS8_GLIDE_4X4;
}
