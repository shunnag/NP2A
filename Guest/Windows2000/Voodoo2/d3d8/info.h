/* Query only what the Direct3D 8 HAL exposes for the current desktop.
 * No device creation, driver-specific escape, file or network I/O.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
static const WCHAR *presence(BOOL value)
{
    return value ? L"OK" : L"-";
}

static const WCHAR *texture_type(IDirect3D8 *api, D3DFORMAT desktop, D3DFORMAT format)
{
    return presence(SUCCEEDED(IDirect3D8_CheckDeviceFormat(api, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL,
                                                        desktop, 0, D3DRTYPE_TEXTURE, format)));
}

static const WCHAR *depth_type(IDirect3D8 *api, D3DFORMAT desktop, D3DFORMAT format)
{
    return presence(SUCCEEDED(IDirect3D8_CheckDeviceFormat(api, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL,
                                          desktop, D3DUSAGE_DEPTHSTENCIL, D3DRTYPE_SURFACE, format)) &&
                    SUCCEEDED(IDirect3D8_CheckDepthStencilMatch(api, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL,
                                                               desktop, desktop, format)));
}

static const WCHAR *shader_version(WCHAR *text, DWORD version)
{
    if (!(version & 0xffff)) return L"-";
    wsprintfW(text, L"%u.%u", (version >> 8) & 255, version & 255);
    return text;
}

static BOOL describe8(IDirect3D8 *api)
{
    static D3DADAPTER_IDENTIFIER8 id;
    static WCHAR message[768], name[80], vs[12], ps[12];
    D3DDISPLAYMODE mode;
    D3DCAPS8 caps;
    TRY("GetAdapterDisplayMode", IDirect3D8_GetAdapterDisplayMode(api, D3DADAPTER_DEFAULT, &mode));
    TRY("GetDeviceCaps", IDirect3D8_GetDeviceCaps(api, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, &caps));
    if (SUCCEEDED(IDirect3D8_GetAdapterIdentifier(api, D3DADAPTER_DEFAULT, D3DENUM_NO_WHQL_LEVEL, &id))) {
        id.Description[sizeof(id.Description) - 1] = 0;
        if (!MultiByteToWideChar(CP_ACP, 0, id.Description, -1, name, 80)) name[0] = 0;
    }
    D3DFORMAT f = mode.Format;
    const WCHAR *color = f == D3DFMT_X8R8G8B8 ? L"X8R8G8B8" : f == D3DFMT_R5G6B5 ? L"R5G6B5" :
                         f == D3DFMT_X1R5G5B5 ? L"X1R5G5B5" : L"";
    BOOL ja = PRIMARYLANGID(GetUserDefaultLangID()) == LANG_JAPANESE;
    wsprintfW(message,
              L"%s\r\n%u x %u  %s\r\n\r\n"
              L"T&L  %s     D16  %s     D24S8  %s\r\n"
              L"D16_LOCKABLE  %s     %s  %s\r\n"
              L"%s     2x  %s     4x  %s\r\n"
              L"%s  %u x %u     %s  %u\r\n"
              L"%s  %u     %s  %u\r\n"
              L"DOT3  %s     BUMP  %s     BUMP + L  %s\r\n"
              L"V8U8  %s     L6V5U5  %s     X8L8V8U8  %s\r\n"
              L"DXT1  %s     DXT2  %s     DXT3  %s     DXT4  %s     DXT5  %s\r\n"
              L"Vertex Shader  %s     Pixel Shader  %s\r\n\r\n%s",
              name[0] ? name : L"Direct3D 8 HAL", mode.Width, mode.Height, color,
              presence(caps.DevCaps & D3DDEVCAPS_HWTRANSFORMANDLIGHT),
              depth_type(api, f, D3DFMT_D16), depth_type(api, f, D3DFMT_D24S8),
              depth_type(api, f, D3DFMT_D16_LOCKABLE),
              ja ? L"動的テクスチャ" : L"Dynamic textures",
              presence(caps.Caps2 & D3DCAPS2_DYNAMICTEXTURES),
              ja ? L"全画面アンチエイリアス" : L"Full-screen AA",
              presence(SUCCEEDED(IDirect3D8_CheckDeviceMultiSampleType(api, 0, D3DDEVTYPE_HAL, f, FALSE, 2))),
              presence(SUCCEEDED(IDirect3D8_CheckDeviceMultiSampleType(api, 0, D3DDEVTYPE_HAL, f, FALSE, 4))),
              ja ? L"最大テクスチャ" : L"Max texture", caps.MaxTextureWidth, caps.MaxTextureHeight,
              ja ? L"同時使用枚数" : L"Simultaneous", caps.MaxSimultaneousTextures,
              ja ? L"合成段数" : L"Blend stages", caps.MaxTextureBlendStages,
              ja ? L"テクスチャ座標数" : L"Texture coordinates", caps.FVFCaps & D3DFVFCAPS_TEXCOORDCOUNTMASK,
              presence(caps.TextureOpCaps & D3DTEXOPCAPS_DOTPRODUCT3),
              presence(caps.TextureOpCaps & D3DTEXOPCAPS_BUMPENVMAP),
              presence(caps.TextureOpCaps & D3DTEXOPCAPS_BUMPENVMAPLUMINANCE),
              texture_type(api, f, D3DFMT_V8U8), texture_type(api, f, D3DFMT_L6V5U5),
              texture_type(api, f, D3DFMT_X8L8V8U8), texture_type(api, f, D3DFMT_DXT1),
              texture_type(api, f, D3DFMT_DXT2), texture_type(api, f, D3DFMT_DXT3),
              texture_type(api, f, D3DFMT_DXT4), texture_type(api, f, D3DFMT_DXT5),
              shader_version(vs, caps.VertexShaderVersion), shader_version(ps, caps.PixelShaderVersion),
              ja ? L"現在の画面で HAL が報告した機能です。描画試験は別に行ってください。"
                 : L"HAL capabilities for this desktop. Run the pixel test separately.");
    MessageBoxW(NULL, message, L"NP2A-RS Direct3D 8 HAL", MB_OK | MB_ICONINFORMATION);
    return TRUE;
}
