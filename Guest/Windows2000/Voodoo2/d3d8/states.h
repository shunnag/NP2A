// State block test for the integrated driver.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Exercise the runtime's non-pure state tracking and the resulting
// driver command sequence. Each draw must still pass the pixel tests.
static BOOL state_blocks(unsigned level)
{
    static const D3DSTATEBLOCKTYPE groups[] = {D3DSBT_ALL, D3DSBT_VERTEXSTATE, D3DSBT_PIXELSTATE};
    static const float poison[4] = {7.f, 11.f, 13.f, 17.f};
    D3DSTATEBLOCKTYPE group = groups[level];
    DWORD token, depth, cull;
    TRY("State defaults", IDirect3DDevice8_SetRenderState(dev, D3DRS_ZFUNC, D3DCMP_LESSEQUAL));
    TRY("Create state block", IDirect3DDevice8_CreateStateBlock(dev, group, &token));
    TRY("Capture state block", IDirect3DDevice8_CaptureStateBlock(dev, token));
    TRY("Change depth", IDirect3DDevice8_SetRenderState(dev, D3DRS_ZFUNC, D3DCMP_NEVER));
    TRY("Change cull", IDirect3DDevice8_SetRenderState(dev, D3DRS_CULLMODE, D3DCULL_CW));
    if (group != D3DSBT_VERTEXSTATE)
        TRY("Change pixel constant", IDirect3DDevice8_SetPixelShaderConstant(dev, 0, poison, 1));
    if (group != D3DSBT_PIXELSTATE)
        TRY("Change vertex constant", IDirect3DDevice8_SetVertexShaderConstant(dev, 0, poison, 1));
    TRY("Apply state block", IDirect3DDevice8_ApplyStateBlock(dev, token));
    TRY("Delete state block", IDirect3DDevice8_DeleteStateBlock(dev, token));
    TRY("Read depth", IDirect3DDevice8_GetRenderState(dev, D3DRS_ZFUNC, &depth));
    TRY("Read cull", IDirect3DDevice8_GetRenderState(dev, D3DRS_CULLMODE, &cull));
    expected = (group == D3DSBT_VERTEXSTATE ? D3DCMP_NEVER : D3DCMP_LESSEQUAL) |
        ((group == D3DSBT_PIXELSTATE ? D3DCULL_CW : D3DCULL_NONE) << 8);
    actual = depth | (cull << 8);
    if (actual != expected) { operation = "State group"; hr = E_FAIL; return FALSE; }

    // Record only depth. Capture replaces its value, preserving the mask.
    TRY("Set depth", IDirect3DDevice8_SetRenderState(dev, D3DRS_ZFUNC, D3DCMP_LESSEQUAL));
    TRY("Change cull", IDirect3DDevice8_SetRenderState(dev, D3DRS_CULLMODE, D3DCULL_CW));
    TRY("Begin state block", IDirect3DDevice8_BeginStateBlock(dev));
    TRY("Record depth", IDirect3DDevice8_SetRenderState(dev, D3DRS_ZFUNC, D3DCMP_NEVER));
    TRY("End state block", IDirect3DDevice8_EndStateBlock(dev, &token));
    TRY("Capture depth", IDirect3DDevice8_CaptureStateBlock(dev, token));
    TRY("Restore cull", IDirect3DDevice8_SetRenderState(dev, D3DRS_CULLMODE, D3DCULL_NONE));
    TRY("Change depth", IDirect3DDevice8_SetRenderState(dev, D3DRS_ZFUNC, D3DCMP_NEVER));
    TRY("Apply depth", IDirect3DDevice8_ApplyStateBlock(dev, token));
    TRY("Release depth", IDirect3DDevice8_DeleteStateBlock(dev, token));
    TRY("Read depth", IDirect3DDevice8_GetRenderState(dev, D3DRS_ZFUNC, &depth));
    TRY("Read cull", IDirect3DDevice8_GetRenderState(dev, D3DRS_CULLMODE, &cull));
    expected = D3DCMP_LESSEQUAL | (D3DCULL_NONE << 8);
    actual = depth | (cull << 8);
    if (actual != expected) { operation = "Recorded states"; hr = E_FAIL; return FALSE; }
    return TRUE;
}
