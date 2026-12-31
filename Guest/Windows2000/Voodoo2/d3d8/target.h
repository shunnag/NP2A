// Exercise the retail D3D8 device, never a private driver call. The
// far draw changes the same texture after the near draw and must lose Z.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static BOOL texture_target;
static IDirect3DTexture8 *target_image;
static IDirect3DSurface8 *target_surface, *normal_color, *normal_z;

static BOOL setup_target(void)
{
    TRY("Render texture", IDirect3DDevice8_CreateTexture(dev, 128, 128, 1, D3DUSAGE_RENDERTARGET,
        pp.BackBufferFormat, D3DPOOL_DEFAULT, &target_image));
    TRY("Texture surface", IDirect3DTexture8_GetSurfaceLevel(target_image, 0, &target_surface));
    return TRUE;
}

static BOOL paint_target(unsigned slot)
{
    static const DWORD rgb[IMAGES] = {0xff0000, 0x00ff00, 0x0000ff, 0xffff00, 0xff00ff, 0x00ffff};
    TRY("Unbind texture", IDirect3DDevice8_SetTexture(dev, 0, NULL));
    TRY("Get current color", IDirect3DDevice8_GetRenderTarget(dev, &normal_color));
    TRY("Get current depth", IDirect3DDevice8_GetDepthStencilSurface(dev, &normal_z));
    TRY("Bind texture", IDirect3DDevice8_SetRenderTarget(dev, target_surface, NULL));
    TRY("Paint texture", IDirect3DDevice8_Clear(dev, 0, NULL, D3DCLEAR_TARGET, 0xff000000 | rgb[slot], 1, 0));
    TRY("Restore target", IDirect3DDevice8_SetRenderTarget(dev, normal_color, normal_z));
    IDirect3DSurface8_Release(normal_color);
    IDirect3DSurface8_Release(normal_z);
    normal_color = normal_z = NULL;
    return TRUE;
}

static void release_target(void)
{
    if (normal_color) IDirect3DSurface8_Release(normal_color);
    if (normal_z) IDirect3DSurface8_Release(normal_z);
    if (target_surface) IDirect3DSurface8_Release(target_surface);
    if (target_image) IDirect3DTexture8_Release(target_image);
    normal_color = normal_z = target_surface = NULL;
    target_image = NULL;
}
