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
    DWORD list[6];
    for (unsigned i = 0; i < (shape ? 4u : 6u); ++i) {
        unsigned j = order[shape][i];
        list[i] = rebased ? first + j : sparse[j];
    }
    if (index32_up) {
        // UP takes a pointer to vertex zero. MinVertexIndex bounds the range
        // that may be read, without shifting the base of the caller's array.
        // Both existing bindings must be cleared before the call returns.
        TRY("Prebind VB", IDirect3DDevice9_SetStreamSource(dev, 0, vb, sizeof(Model), sizeof(Model)));
        TRY("Prebind IB", IDirect3DDevice9_SetIndices(dev, ib));
        Model *src = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (first + count) * sizeof(Model));
        if (!src) TRY("Index32 array", E_OUTOFMEMORY);
        for (unsigned i = 0; i < 4; ++i) src[rebased ? first + i : sparse[i]] = model[i];
        HRESULT result = IDirect3DDevice9_DrawIndexedPrimitiveUP(dev, kind, first, count, 2,
                                                                 list, D3DFMT_INDEX32, src, sizeof(Model));
        HeapFree(GetProcessHeap(), 0, src);  // UP has consumed both arrays.
        TRY("Index32 UP", result);
        IDirect3DVertexBuffer9 *stream = NULL;
        IDirect3DIndexBuffer9 *indices = NULL;
        UINT offset, stride;
        TRY("Check VB", IDirect3DDevice9_GetStreamSource(dev, 0, &stream, &offset, &stride));
        if (stream) {
            IDirect3DVertexBuffer9_Release(stream);
            return fail("Stream still bound");
        }
        TRY("Check IB", IDirect3DDevice9_GetIndices(dev, &indices));
        if (indices) {
            IDirect3DIndexBuffer9_Release(indices);
            return fail("Indices still bound");
        }
        return TRUE;
    }
    Model *v;
    TRY("Index32 lock VB", IDirect3DVertexBuffer9_Lock(vb, 0, 0, (void **)&v, D3DLOCK_DISCARD));
    for (unsigned i = 0; i <= count; ++i) v[i] = (Model){0,0,.5f,0xffff00ff,0,0};
    for (unsigned i = 0; i < 4; ++i) v[1 + (rebased ? i : sparse[i])] = model[i];
    TRY("Index32 unlock VB", IDirect3DVertexBuffer9_Unlock(vb));
    DWORD *index;
    TRY("Index32 lock IB", IDirect3DIndexBuffer9_Lock(ib, 0, 0, (void **)&index, D3DLOCK_DISCARD));
    index[0] = 0xffffffff;
    for (unsigned i = 0; i < (shape ? 4u : 6u); ++i) index[1+i] = list[i];
    TRY("Index32 unlock IB", IDirect3DIndexBuffer9_Unlock(ib));
    TRY("Index32 stream", IDirect3DDevice9_SetStreamSource(dev, 0, vb, sizeof(Model), sizeof(Model)));
    TRY("Index32 bind", IDirect3DDevice9_SetIndices(dev, ib));
    TRY("Index32 draw", IDirect3DDevice9_DrawIndexedPrimitive(dev, kind, -(INT)first, first, count, 1, 2));
    TRY("Index32 detach IB", IDirect3DDevice9_SetIndices(dev, NULL));
    TRY("Index32 detach VB", IDirect3DDevice9_SetStreamSource(dev, 0, NULL, 0, 0));
    return TRUE;
}
