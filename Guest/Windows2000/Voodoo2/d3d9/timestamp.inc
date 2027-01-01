// Check the NT5 command stream and the runtime's 64-bit query results.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static BOOL timestamp_test;
enum { ST_INTERVAL, ST_BEGIN, ST_EVENT, ST_END, ST_HZ, ST_COUNT };
static IDirect3DQuery9 *stamps[ST_COUNT];
static UINT64 previous_stamp;

static void release_stamps(void)
{
    for (unsigned i = 0; i < ST_COUNT; ++i) {
        if (stamps[i]) IDirect3DQuery9_Release(stamps[i]);
        stamps[i] = NULL;
    }
}

static BOOL create_stamps(void)
{
    static const D3DQUERYTYPE types[] = {
        D3DQUERYTYPE_TIMESTAMPDISJOINT, D3DQUERYTYPE_TIMESTAMP, D3DQUERYTYPE_EVENT,
        D3DQUERYTYPE_TIMESTAMP, D3DQUERYTYPE_TIMESTAMPFREQ
    };
    for (unsigned i = 0; i < ST_COUNT; ++i) {
        TRY("Timestamp support", IDirect3DDevice9_CreateQuery(dev, types[i], NULL));
        TRY("Create timestamp", IDirect3DDevice9_CreateQuery(dev, types[i], &stamps[i]));
        unsigned size = i == ST_INTERVAL || i == ST_EVENT ? sizeof(BOOL) : sizeof(UINT64);
        if (IDirect3DQuery9_GetType(stamps[i]) != types[i] ||
            IDirect3DQuery9_GetDataSize(stamps[i]) != size) return fail("Timestamp metadata");
    }
    return TRUE;
}

static BOOL start_stamps(void)
{
    TRY("Interval begin", IDirect3DQuery9_Issue(stamps[ST_INTERVAL], D3DISSUE_BEGIN));
    TRY("First timestamp", IDirect3DQuery9_Issue(stamps[ST_BEGIN], D3DISSUE_END));
    return TRUE;
}

static BOOL read_stamp(unsigned i, void *data, DWORD size)
{
    IDirect3DQuery9 *q = stamps[i];
    TRY("Poll timestamp", IDirect3DQuery9_GetData(q, NULL, 0, 0));
    for (unsigned attempt = 0; hr == S_FALSE && attempt < 100; ++attempt) {
        TRY("Flush timestamp", IDirect3DQuery9_GetData(q, NULL, 0, D3DGETDATA_FLUSH));
        if (hr == S_FALSE) Sleep(1);
    }
    if (hr != S_OK) return fail("Timestamp timeout");
    TRY("Read timestamp", IDirect3DQuery9_GetData(q, data, size, 0));
    return hr == S_OK || fail("Timestamp pending");
}

static BOOL stop_stamps(void)
{
    TRY("Timestamp event", IDirect3DQuery9_Issue(stamps[ST_EVENT], D3DISSUE_END));
    TRY("Last timestamp", IDirect3DQuery9_Issue(stamps[ST_END], D3DISSUE_END));
    TRY("Frequency", IDirect3DQuery9_Issue(stamps[ST_HZ], D3DISSUE_END));
    TRY("Interval end", IDirect3DQuery9_Issue(stamps[ST_INTERVAL], D3DISSUE_END));

    // Results are returned in creation order, possibly across several
    // responses. Read the last one first, then revisit the earlier ones.
    BOOL done = FALSE, disjoint = TRUE;
    UINT64 first = 0, last = 0, hz = 0;
    if (!read_stamp(ST_HZ, &hz, sizeof hz) || !read_stamp(ST_END, &last, sizeof last) ||
        !read_stamp(ST_EVENT, &done, sizeof done) || !read_stamp(ST_BEGIN, &first, sizeof first) ||
        !read_stamp(ST_INTERVAL, &disjoint, sizeof disjoint)) return FALSE;
    if (!done || disjoint) return fail("Unstable interval");
    if (hz != 1000000000) return fail("Timestamp frequency");
    if (first < previous_stamp || last <= first) return fail("Timestamp order");
    previous_stamp = last;
    return TRUE;
}
