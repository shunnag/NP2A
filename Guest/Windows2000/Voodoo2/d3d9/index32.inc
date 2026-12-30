// Direct3D 9 DWORD indices through both fixed and programmable T&L.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static BOOL draw_index32(const Model model[4], BOOL rebased)
{
    // A WORD read aliases 65536 to zero. For the second pass a negative
    // base brings the largest advertised index back into a four-item VB.
    static const DWORD sparse[] = {0, 65535, 65536, 65537};
    static const unsigned order[][6] = {{0,1,2,2,1,3}, {0,1,2,3}, {0,1,3,2}};
    unsigned shape = width == 640 ? 0 : width == 800 ? 1 : 2;
    D3DPRIMITIVETYPE kind = shape == 0 ? D3DPT_TRIANGLELIST :
                            shape == 1 ? D3DPT_TRIANGLESTRIP : D3DPT_TRIANGLEFAN;
    DWORD first = rebased ? 262140 : 0;
    DWORD count = rebased ? 4 : 65538;
    DWORD flags = D3DUSAGE_DYNAMIC | D3DUSAGE_WRITEONLY;
    if (software) flags |= D3DUSAGE_SOFTWAREPROCESSING;
    if (!vb) {
        TRY("Index32 vertices", IDirect3DDevice9_CreateVertexBuffer(dev, (count+1)*sizeof(Model), flags,
                                                                  0, D3DPOOL_DEFAULT, &vb, NULL));
        TRY("Index32 indices", IDirect3DDevice9_CreateIndexBuffer(dev, 7*sizeof(DWORD), flags,
                                                                 D3DFMT_INDEX32, D3DPOOL_DEFAULT, &ib, NULL));
    }
    Model *v;
    TRY("Index32 lock VB", IDirect3DVertexBuffer9_Lock(vb, 0, 0, (void **)&v, D3DLOCK_DISCARD));
    for (unsigned i = 0; i <= count; ++i) v[i] = (Model){0,0,.5f,0xffff00ff,0,0};
    for (unsigned i = 0; i < 4; ++i) v[1 + (rebased ? i : sparse[i])] = model[i];
    TRY("Index32 unlock VB", IDirect3DVertexBuffer9_Unlock(vb));
    DWORD *index;
    TRY("Index32 lock IB", IDirect3DIndexBuffer9_Lock(ib, 0, 0, (void **)&index, D3DLOCK_DISCARD));
    index[0] = 0xffffffff;
    for (unsigned i = 0; i < (shape ? 4u : 6u); ++i) {
        unsigned j = order[shape][i];
        index[1+i] = rebased ? first+j : sparse[j];
    }
    TRY("Index32 unlock IB", IDirect3DIndexBuffer9_Unlock(ib));
    TRY("Index32 stream", IDirect3DDevice9_SetStreamSource(dev, 0, vb, sizeof(Model), sizeof(Model)));
    TRY("Index32 bind", IDirect3DDevice9_SetIndices(dev, ib));
    TRY("Index32 draw", IDirect3DDevice9_DrawIndexedPrimitive(dev, kind, -(INT)first, first, count, 1, 2));
    TRY("Index32 detach IB", IDirect3DDevice9_SetIndices(dev, NULL));
    TRY("Index32 detach VB", IDirect3DDevice9_SetStreamSource(dev, 0, NULL, 0, 0));
    return TRUE;
}
