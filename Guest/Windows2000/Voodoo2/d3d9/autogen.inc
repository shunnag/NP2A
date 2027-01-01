// The final texel of each implicit mip chain must come from level 0.
// Refill a still-bound texture, switch filters and reuse a cube's
// handles with both implicit and application-provided sublevels.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static const D3DFORMAT auto16_formats[] = {D3DFMT_R5G6B5, D3DFMT_X1R5G5B5, D3DFMT_A1R5G5B5, D3DFMT_A4R4G4B4};
enum { AUTO_SIGNED_COUNT = BUMP_VERTICES + SIGNED_CASES + 1 };
static const TextureCase *auto_signed_case(unsigned i)
{
    if (i < BUMP_VERTICES) return &bump_vertices[i].first;
    return i == AUTO_SIGNED_COUNT-1 ? &cx_case : &snorm_cases[i-BUMP_VERTICES];
}

static D3DFORMAT auto_format;
static unsigned auto_bytes;

static unsigned auto_format_count(void)
{
    if (auto_signed) return AUTO_SIGNED_COUNT;
    if (auto_float) return 6;
    if (auto_unorm) return sizeof unorm_formats / sizeof *unorm_formats;
    return auto_channels ? CHANNEL_CASES : sizeof auto16_formats / sizeof *auto16_formats;
}

static D3DFORMAT auto_format_at(unsigned i)
{
    if (auto_signed) return auto_signed_case(i)->format;
    if (auto_float) return D3DFMT_R16F + i;
    if (auto_unorm) return unorm_formats[i];
    return auto_channels ? channel_cases[i].format : auto16_formats[i];
}

static IDirect3DTexture9 *auto_texture;
static IDirect3DCubeTexture9 *auto_cube;
static IDirect3DSurface9 *auto_surface;

static void release_autogen(void)
{
    if (auto_surface) IDirect3DSurface9_Release(auto_surface);
    if (auto_texture) IDirect3DTexture9_Release(auto_texture);
    if (auto_cube) IDirect3DCubeTexture9_Release(auto_cube);
    auto_surface = NULL;
    auto_texture = NULL;
    auto_cube = NULL;
}

static BOOL check_autogen(IDirect3D9 *api, D3DFORMAT desktop)
{
    DWORD cubes = D3DPTEXTURECAPS_CUBEMAP | D3DPTEXTURECAPS_MIPCUBEMAP;
    if (cubenpot && ((caps.TextureCaps & cubes) != cubes ||
                    (caps.TextureCaps & D3DPTEXTURECAPS_CUBEMAP_POW2))) return fail("NPOT cube caps");
    if (!(caps.Caps2 & D3DCAPS2_CANAUTOGENMIPMAP)) return fail("Autogen caps");
    if (no_auto_channels || no_auto_unorm || no_auto_float || no_auto_signed) {
        // A supported format without automatic generation returns
        // D3DOK_NOAUTOGEN, not an unavailable texture. Also run all
        // four RGB16 chains as a positive control on these hosts.
        unsigned count = no_auto_signed ? AUTO_SIGNED_COUNT :
                         no_auto_float ? 6 : no_auto_unorm ? sizeof unorm_formats / sizeof *unorm_formats : CHANNEL_CASES;
        for (unsigned i = 0; i < 2; ++i) for (unsigned j = 0; j < count; ++j) {
            D3DRESOURCETYPE kind = i ? D3DRTYPE_CUBETEXTURE : D3DRTYPE_TEXTURE;
            D3DFORMAT format = no_auto_signed ? auto_signed_case(j)->format :
                               no_auto_float ? D3DFMT_R16F + j :
                               no_auto_unorm ? unorm_formats[j] : channel_cases[j].format;
            TRY("Ordinary channel texture", IDirect3D9_CheckDeviceFormat(api, 0, D3DDEVTYPE_HAL, desktop,
                0, kind, format));
            hr = IDirect3D9_CheckDeviceFormat(api, 0, D3DDEVTYPE_HAL, desktop,
                D3DUSAGE_AUTOGENMIPMAP, kind, format);
            if (hr != D3DOK_NOAUTOGEN) return fail("Expected D3DOK_NOAUTOGEN");
        }
    }
    if (packed_mips) {
        if ((caps.TextureCaps & cubes) != cubes) return fail("Packed cube mip caps");
        for (unsigned i = 0; i < 2; ++i) for (unsigned j = 0; j < auto_format_count(); ++j) {
            TRY("Packed mip format", IDirect3D9_CheckDeviceFormat(api, 0, D3DDEVTYPE_HAL, desktop,
                D3DUSAGE_AUTOGENMIPMAP, i ? D3DRTYPE_CUBETEXTURE : D3DRTYPE_TEXTURE, auto_format_at(j)));
            if (hr != D3D_OK) return fail("Packed mip unavailable");
        }
    }
    for (unsigned i = 0; i < 2; ++i) for (unsigned j = 0; j < 2; ++j) {
        TRY("Autogen format", IDirect3D9_CheckDeviceFormat(api, 0, D3DDEVTYPE_HAL, desktop,
            D3DUSAGE_AUTOGENMIPMAP, i ? D3DRTYPE_CUBETEXTURE : D3DRTYPE_TEXTURE,
            j ? D3DFMT_A8R8G8B8 : D3DFMT_X8R8G8B8));
        if (hr != D3D_OK) return fail("D3DOK_NOAUTOGEN");
    }
    return TRUE;
}

static BOOL keep_autogen(unsigned pass)
{
    return pass == AUTO_DYNAMIC || pass == AUTO_MANAGED || pass == CUBE_DYNAMIC || pass == CUBE_MANAGED;
}

// The shader maps t to .375 + .25*t. Expected display bytes were
// calculated separately from the codes in auto_signed_row. The low
// five-bit precision, the reconstructed Z and unsigned L/A all matter.
static unsigned auto_signed_color(unsigned face, BOOL point, BOOL update, BOOL alpha)
{
    BOOL ten = auto_format == D3DFMT_A2W10V10U10;
    BOOL quad = auto_format == D3DFMT_Q8W8V8U8 || auto_format == D3DFMT_Q16W16V16U16;
    BOOL wide = auto_format == D3DFMT_V16U16 || auto_format == D3DFMT_Q16W16V16U16;
    BOOL small = auto_format == D3DFMT_L6V5U5;
    if (alpha) {
        unsigned a = ten ? (point ? 96 : 138) : quad ? (point ? 32 : 96) : 159;
        return a * 0x010101u;
    }
    static const BYTE red5[2][6] = {{66,70,74,79,83,87}, {100,108,117,125,134,142}};
    static const BYTE normal_z[6] = {153,155,156,157,158,159};
    unsigned red = small ? red5[!!point][face] : point ? 103 + 8*face + (wide && face < 3) : 68 + 4*face;
    unsigned green = point || update ? 32 : 96;
    unsigned blue = 159;
    if (ten || quad) blue = point ? 159 : 96;
    else if (small || auto_format == D3DFMT_X8L8V8U8) blue = point ? 96 : 128;
    else if (auto_format == D3DFMT_CxV8U8) blue = point || update ? 96 : normal_z[face];
    return (red << 16) | (green << 8) | blue;
}

static unsigned auto_color(unsigned pass, unsigned x, unsigned y)
{
    unsigned face = pass >= CUBE_DYNAMIC ? ((x + 1)*6 - 1)/SIDE : 0;
    if (packed_mips) {
        BOOL point = pass == AUTO_POINT || pass == CUBE_POINT;
        BOOL update = pass == AUTO_WRITE || pass == CUBE_WRITE;
        if (auto_signed) return auto_signed_color(face, point, update, y >= SIDE/2);
        if (auto_float) {
            unsigned channels = 1u << ((auto_format - D3DFMT_R16F) % 3);
            if (y >= SIDE/2) return channels == 4 ? (point ? 0 : 0x606060) : 0xffffff;
            unsigned red = point ? (face >= 4 ? 255 : (1020 + 255*face + 4)/8)
                                 : ((2 + face + 2*update)*255 + 8)/16;
            unsigned green = channels == 1 ? 255 : point ? 0 : 159;
            unsigned blue = channels == 4 && !point ? 64 : 255;
            return (red << 16) | (green << 8) | blue;
        }
        if (auto_unorm) {
            BOOL rg = auto_format == D3DFMT_G16R16;
            if (y >= SIDE/2) {
                if (rg) return 0xffffff;
                if (point) return 0;
                // Half of a 2-bit opaque value rounds up to 2, not 1.
                return auto_format == D3DFMT_A16B16G16R16 ? 0x808080 : 0xaaaaaa;
            }
            unsigned red = point ? 0 : (face+1)*16;
            if (rg) return (red << 16) | (point ? 0xc0ff : update ? 0x40ff : 0x60ff);
            return (red << 16) | (point ? 192 : update ? 0x6000 : 96);
        }
        if (auto_channels) {
            // Expected UNORM values in the final display, independent
            // of the packed data written below. Show alpha in grey.
            unsigned l = point ? 0 : 16*(face+1) + (update ? 32 : 0);
            if (y >= SIDE/2) {
                switch (auto_format) {
                case D3DFMT_A8: return l*0x010101;
                case D3DFMT_A4L4: return point ? 0 : 0x888888;
                case D3DFMT_A8L8:
                case D3DFMT_A8R3G3B2:
                case D3DFMT_A8B8G8R8: return point ? 0 : 0x808080;
                default: return 0xffffff;
                }
            }
            if (auto_format == D3DFMT_A8) return 0;
            if (auto_format == D3DFMT_L8 || auto_format == D3DFMT_L16 ||
                auto_format == D3DFMT_A8L8) return l*0x010101;
            if (auto_format == D3DFMT_A4L4) return (l>>4)*0x111111;
            if (auto_format == D3DFMT_R3G3B2 || auto_format == D3DFMT_A8R3G3B2) {
                if (point) return 0x0000ff;
                unsigned red = ((face%3+1)*255+3)/7;
                return (red << 16) | (face >= 3 ? 0x6d00 : 0) | (update ? 0 : 0xaa);
            }
            unsigned unit = auto_format == D3DFMT_X4R4G4B4 ? 17 : 16;
            unsigned red = point ? 0 : (face+1)*unit, low = (point ? 12 : 6)*unit;
            return (red << 16) | (low << (update ? 8 : 0));
        }
        BOOL nibble = auto_format == D3DFMT_A4R4G4B4;
        if (y >= SIDE/2) {
            if (auto_format == D3DFMT_R5G6B5 || auto_format == D3DFMT_X1R5G5B5) return 0xffffff;
            if (point || update) return 0;
            return nibble ? 0x888888 : 0xffffff;
        }
        unsigned red = point ? 0 : face+1, low = point ? 12 : 6;
        red = nibble ? 17*red : 8*red + red/4;
        low = nibble ? 17*low : update && auto_format == D3DFMT_R5G6B5 ? 4*low : 8*low + low/4;
        return (red << 16) | (low << (update ? 8 : 0));
    }
    if (pass == CUBE_MIP) return 0x603020 + face*0x100000;
    if (pass == AUTO_POINT || pass == CUBE_POINT) return 0x0000c0;
    BOOL updated = pass == AUTO_WRITE || pass == CUBE_WRITE || pass == AUTO_FILL || pass == CUBE_FILL;
    return (face+1)*0x100000 + (updated ? 0x006000 : 0x000060);
}

// Average HDR and negative values *before* display clamping. Vary
// the right half on each face and on a rewrite of the bound texture.
// The left U is the most negative code. V changes sign on refill.
// The top X byte is deliberately different from both L and alpha.
static void auto_signed_row(BYTE *row, unsigned size, unsigned face, BOOL update)
{
    unsigned width = auto_format == D3DFMT_L6V5U5 ? 5 : auto_format == D3DFMT_A2W10V10U10 ? 10 :
                     auto_format == D3DFMT_V16U16 || auto_format == D3DFMT_Q16W16V16U16 ? 16 : 8;
    unsigned sign = 1u << (width-1);
    unsigned long long left = sign | ((update ? sign : sign-1) << width);
    unsigned long long right = ((face+1)*(sign/8)-1) | (sign << width);
    switch (auto_format) {
    case D3DFMT_L6V5U5: left |= 0xfc00; break;
    case D3DFMT_X8L8V8U8: left |= 0x40ff0000u; right |= 0xa0000000u; break;
    case D3DFMT_Q8W8V8U8: left |= 0x7f800000u; right |= 0x807f0000u; break;
    case D3DFMT_Q16W16V16U16: left |= 0x7fff800000000000ull; right |= 0x80007fff00000000ull; break;
    case D3DFMT_A2W10V10U10: left |= 0xe0000000u; right |= 0x1ff00000u; break;
    default: break;
    }
    for (unsigned x = 0; x < size; ++x) {
        unsigned long long texel = x < size/2 ? left : right;
        if (auto_bytes == 2) ((WORD *)row)[x] = (WORD)texel;
        else if (auto_bytes == 4) ((DWORD *)row)[x] = (DWORD)texel;
        else ((unsigned long long *)row)[x] = texel;
    }
}

static void auto_float_row(BYTE *row, unsigned size, unsigned face, BOOL update)
{
    unsigned n = face + (update ? 2 : 0);
    const WORD fp16[2][4] = {{0xb400, 0x3e00, 0xb800, 0x3d00},
                             {n < 4 ? 0x3800 + n*256 : 0x3c00 + (n-4)*128, 0xb400, 0x3c00, 0xb800}};
    const float fp32[2][4] = {{-.25f, 1.5f, -.5f, 1.25f}, {.5f + n*.125f, -.25f, 1, -.5f}};
    for (unsigned x = 0; x < size; ++x) {
        unsigned side = x >= size/2;
        BYTE *pixel = row+x*auto_bytes;
        if (auto_format < D3DFMT_R32F) {
            for (unsigned k = 0; k < auto_bytes/2; ++k) ((WORD *)pixel)[k] = fp16[side][k];
        } else {
            for (unsigned k = 0; k < auto_bytes/4; ++k) ((float *)pixel)[k] = fp32[side][k];
        }
    }
}

static BOOL prepare_autogen(unsigned pass)
{
    BOOL cube = pass >= CUBE_DYNAMIC, explicit_mips = pass == CUBE_MIP;
    // 13 -> 6 -> 3 -> 1. For linear filtering the middle of the
    // 3-wide level is a 50/50 mix. Point samples the right half.
    unsigned edge = cube && cubenpot ? 13 : 8;
    BOOL update = pass == AUTO_WRITE || pass == CUBE_WRITE;
    BOOL dynamic = update || pass == AUTO_DYNAMIC || pass == CUBE_DYNAMIC;
    BOOL fill = pass == AUTO_FILL || pass == CUBE_FILL;
    BOOL target = fill && bits == 32;
    if (pass == AUTO_POINT || pass == CUBE_POINT) {
        IDirect3DBaseTexture9 *t = cube ? (IDirect3DBaseTexture9 *)auto_cube : (IDirect3DBaseTexture9 *)auto_texture;
        TRY("Autogen point", IDirect3DBaseTexture9_SetAutoGenFilterType(t, D3DTEXF_POINT));
        IDirect3DBaseTexture9_GenerateMipSubLevels(t);
        return TRUE;
    }
    if (!update) {
        DWORD usage = explicit_mips ? 0 : D3DUSAGE_AUTOGENMIPMAP;
        usage |= dynamic ? D3DUSAGE_DYNAMIC : target ? D3DUSAGE_RENDERTARGET : 0;
        D3DPOOL pool = dynamic || target ? D3DPOOL_DEFAULT : D3DPOOL_MANAGED;
        D3DFORMAT format = packed_mips ? auto_format : dynamic ? D3DFMT_X8R8G8B8 : D3DFMT_A8R8G8B8;
        if (cube) {
            TRY("Autogen cube", IDirect3DDevice9_CreateCubeTexture(dev, edge, 0, usage, format, pool, &auto_cube, NULL));
        } else {
            TRY("Autogen texture", IDirect3DDevice9_CreateTexture(dev, 8, 8, 0, usage, format, pool, &auto_texture, NULL));
        }
        IDirect3DBaseTexture9 *t = cube ? (IDirect3DBaseTexture9 *)auto_cube : (IDirect3DBaseTexture9 *)auto_texture;
        if (IDirect3DBaseTexture9_GetLevelCount(t) != (explicit_mips ? 4u : 1u)) return fail("Autogen levels");
        if (!explicit_mips && IDirect3DBaseTexture9_GetAutoGenFilterType(t) != D3DTEXF_LINEAR)
            return fail("Autogen default filter");
        if (cubeaniso && pass == CUBE_MANAGED) {
            TRY("Cube autogen filter", IDirect3DBaseTexture9_SetAutoGenFilterType(t, D3DTEXF_ANISOTROPIC));
            if (IDirect3DBaseTexture9_GetAutoGenFilterType(t) != D3DTEXF_ANISOTROPIC)
                return fail("Cube autogen state");
        }
    }
    for (unsigned i = 0; i < (cube ? 6u : 1u); ++i) {
        DWORD left = 0xff000000 | (i+1)*0x200000;
        DWORD right = fill || update ? 0xff00c000 : 0xff0000c0;
        DWORD left_high = 0, right_high = 0;
        if (auto_unorm) {
            // Use odd red values so averaging includes the low bit.
            if (auto_format == D3DFMT_G16R16 || auto_format == D3DFMT_A16B16G16R16) {
                left = 32*(i+1)*257-1;
                if (auto_format == D3DFMT_G16R16) right = update ? 0x80800000u : 0xc0c00000u;
                else {
                    left_high = 0xffff0000u;
                    right = update ? 0xc0c00000u : 0;
                    right_high = update ? 0 : 0xc0c0;
                }
            } else {
                BOOL bgr = auto_format == D3DFMT_A2B10G10R10;
                left = 0xc0000000u | ((128*(i+1)-1) << (bgr ? 0 : 20));
                right = 770u << (update ? 10 : bgr ? 20 : 0);
            }
        } else if (auto_channels) {
            // Every last texel is either an equal mixture of two
            // columns or just the right one with point filtering.
            unsigned value = 32*(i+1);
            switch (auto_format) {
            case D3DFMT_L8:
            case D3DFMT_A8: left = value; right = update ? 64 : 0; break;
            case D3DFMT_A4L4: left = 0xf0 | (value>>4); right = update ? 4 : 0; break;
            case D3DFMT_A8L8: left = 0xff00 | value; right = update ? 64 : 0; break;
            case D3DFMT_L16: left = value*257-1; right = update ? 0x4040 : 0; break;
            case D3DFMT_A8R3G3B2:
            case D3DFMT_R3G3B2:
                left = ((i%3 + 1) << 6) | (i >= 3 ? 24 : 0);
                if (auto_format == D3DFMT_A8R3G3B2) left |= 0xff00;
                right = update ? 0 : 3;
                break;
            case D3DFMT_X4R4G4B4:
                left = value << 4;
                right = update ? 0xc0 : 12;
                break;
            default: // A8B8G8R8 and X8B8G8R8
                left = 0xff000000 | value;
                right = update ? 0xc000 : 0xc00000;
                break;
            }
        } else if (packed_mips) {
            // The last mip combines equally wide halves. Its red channel
            // distinguishes all six faces. Only the left half has alpha.
            unsigned shift = auto_format == D3DFMT_R5G6B5 ? 11 : auto_format == D3DFMT_A4R4G4B4 ? 8 : 10;
            left = (2*(i+1)) << shift;
            if (!update && auto_format == D3DFMT_A1R5G5B5) left |= 0x8000;
            if (!update && auto_format == D3DFMT_A4R4G4B4) left |= 0xf000;
            right = update ? (auto_format == D3DFMT_A4R4G4B4 ? 0xc0 : 0x180) : 12;
        }
        if (target) {
            TRY("Autogen surface", cube ? IDirect3DCubeTexture9_GetCubeMapSurface(auto_cube, i, 0, &auto_surface)
                                         : IDirect3DTexture9_GetSurfaceLevel(auto_texture, 0, &auto_surface));
            RECT rect = {0,0,(LONG)(edge/2),(LONG)edge};
            TRY("Autogen fill", IDirect3DDevice9_ColorFill(dev, auto_surface, NULL, right));
            TRY("Autogen rectangle", IDirect3DDevice9_ColorFill(dev, auto_surface, &rect, left));
            IDirect3DSurface9_Release(auto_surface);
            auto_surface = NULL;
            continue;
        }
        // DISCARD on the first face releases all six, including their tails.
        DWORD flags = dynamic && !i ? D3DLOCK_DISCARD : 0;
        for (unsigned k = 0; k < (explicit_mips ? 4u : 1u); ++k) {
            D3DLOCKED_RECT r;
            TRY("Autogen lock", cube ? IDirect3DCubeTexture9_LockRect(auto_cube, i, k, &r, NULL, flags)
                                     : IDirect3DTexture9_LockRect(auto_texture, k, &r, NULL, flags));
            unsigned size = edge >> k;
            unsigned step = packed_mips ? auto_bytes : 4;
            BOOL ok = r.pBits && r.Pitch >= (int)(size*step) && r.Pitch <= 8192 && !(r.Pitch & (step-1));
            for (unsigned y = 0; ok && y < size; ++y) {
                BYTE *row = (BYTE *)r.pBits + y*r.Pitch;
                if (auto_signed) {
                    auto_signed_row(row, size, i, update);
                    continue;
                }
                if (auto_float) {
                    auto_float_row(row, size, i, update);
                    continue;
                }
                for (unsigned x = 0; x < size; ++x) {
                    DWORD c = k ? 0xff600020 + k*0x1000 + i*0x100000 : x < edge/2 ? left : right;
                    if (step == 1) row[x] = (BYTE)c;
                    else if (step == 2) ((WORD *)row)[x] = (WORD)c;
                    else if (step == 4) ((DWORD *)row)[x] = c;
                    else {
                        ((DWORD *)row)[2*x] = c;
                        ((DWORD *)row)[2*x+1] = x < edge/2 ? left_high : right_high;
                    }
                }
            }
            TRY("Autogen unlock", cube ? IDirect3DCubeTexture9_UnlockRect(auto_cube, i, k)
                                       : IDirect3DTexture9_UnlockRect(auto_texture, k));
            if (!ok) return fail("Autogen pitch");
        }
    }
    return TRUE;
}

static BOOL draw_autogen(unsigned pass)
{
    BOOL cube = pass >= CUBE_DYNAMIC;
    if (pass != AUTO_WRITE && pass != CUBE_WRITE) {
        IDirect3DBaseTexture9 *t = cube ? (IDirect3DBaseTexture9 *)auto_cube : (IDirect3DBaseTexture9 *)auto_texture;
        TRY("Autogen bind", IDirect3DDevice9_SetTexture(dev, 0, t));
    }
    TRY("Autogen FVF", IDirect3DDevice9_SetFVF(dev, D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1 |
        D3DFVF_TEXCOORDSIZE3(0)));
    TRY("Autogen mip", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MIPFILTER, D3DTEXF_POINT));
    TRY("Autogen last", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MAXMIPLEVEL, cube ? 3 : 0));
    unsigned count = cube ? 6 : 1;
    unsigned rows = packed_mips ? 2 : 1;
    for (unsigned strip = 0; strip < count*rows; ++strip) {
        unsigned i = strip % count, row = strip / count;
        if (auto_signed && !i) {
            if (!fp_set_reader(cube ? 1 : 0, row)) return FALSE;
        } else if (packed_mips && !i)
            TRY("Packed mip channel", IDirect3DDevice9_SetTextureStageState(dev, 0, D3DTSS_COLORARG1,
                D3DTA_TEXTURE | (row ? D3DTA_ALPHAREPLICATE : 0)));
        struct { float x,y,z,rhw; DWORD color; float tex[3]; } v[4];
        for (unsigned j = 0; j < 4; ++j) {
            v[j].x = (width - SIDE)/2.f + ((i + (j&1))*SIDE / count) - .5f;
            v[j].y = (height - SIDE)/2.f + (row + (j>>1))*SIDE/rows - .5f;
            v[j].z = .5f;
            v[j].rhw = 1.f;
            v[j].color = 0xffffffff;
            v[j].tex[0] = v[j].tex[1] = v[j].tex[2] = 0.f;
            if (cube) v[j].tex[i/2] = (i & 1) ? -1.f : 1.f;
            else {
                v[j].tex[0] = (float)((j&1)*SIDE);
                v[j].tex[1] = (float)((j>>1)*SIDE);
            }
        }
        TRY("Autogen strip", IDirect3DDevice9_DrawPrimitiveUP(dev, D3DPT_TRIANGLESTRIP, 2, v, sizeof v[0]));
    }
    if (auto_signed) {
        TRY("Signed mip reset", IDirect3DDevice9_SetPixelShader(dev, NULL));
    } else if (packed_mips)
        TRY("Restore RGB", IDirect3DDevice9_SetTextureStageState(dev, 0, D3DTSS_COLORARG1, D3DTA_TEXTURE));
    if (pass != AUTO_DYNAMIC && pass != CUBE_DYNAMIC)
        TRY("Autogen unbind", IDirect3DDevice9_SetTexture(dev, 0, NULL));
    TRY("Reset mip", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MIPFILTER, D3DTEXF_NONE));
    TRY("Reset max mip", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MAXMIPLEVEL, 0));
    return TRUE;
}
