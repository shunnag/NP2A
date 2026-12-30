// Exercise EVENT without any additional draw or present.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static IDirect3DQuery9 *events[4];

static void release_events(void)
{
    for (unsigned i = 0; i < 4; ++i) {
        if (events[i]) IDirect3DQuery9_Release(events[i]);
        events[i] = NULL;
    }
}

static BOOL create_events(void)
{
    TRY("Event support", IDirect3DDevice9_CreateQuery(dev, D3DQUERYTYPE_EVENT, NULL));
    for (unsigned i = 0; i < 4; ++i) {
        TRY("Create event", IDirect3DDevice9_CreateQuery(dev, D3DQUERYTYPE_EVENT, &events[i]));
        if (IDirect3DQuery9_GetType(events[i]) != D3DQUERYTYPE_EVENT ||
            IDirect3DQuery9_GetDataSize(events[i]) != sizeof(BOOL)) return fail("Event metadata");
    }
    return TRUE;
}

static BOOL wait_events(unsigned n)
{
    for (unsigned i = 0; i < n; ++i)
        TRY("Issue event", IDirect3DQuery9_Issue(events[i], D3DISSUE_END));
    for (unsigned i = n; i-- > 0;) {
        TRY("Poll event", IDirect3DQuery9_GetData(events[i], NULL, 0, 0));
        for (unsigned attempt = 0; hr == S_FALSE && attempt < 100; ++attempt) {
            TRY("Flush event", IDirect3DQuery9_GetData(events[i], NULL, 0, D3DGETDATA_FLUSH));
            if (hr == S_FALSE) Sleep(1);
        }
        if (hr != S_OK) return fail("Event timeout");
        BOOL done = FALSE;
        TRY("Read event", IDirect3DQuery9_GetData(events[i], &done, sizeof(done), 0));
        if (hr != S_OK || !done) return fail("Event result");
    }
    return TRUE;
}
