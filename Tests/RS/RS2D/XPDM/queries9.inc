// Direct3D 9 event queries are scoped to a single device context.
// The system runtime owns the command buffer and the query IDs.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
enum { CREATE_QUERY9 = 84, RESPONSE_CONTINUE9 = 87, RESPONSE_QUERY9 = 88,
       DELETE_QUERY9 = 90, ISSUE_QUERY9 = 91, ISSUE_END9 = 1 };

static BOOL query9(Frame *f, DWORD op, DWORD count, const BYTE *data, DWORD *off, DWORD length)
{
    unsigned step = op == DELETE_QUERY9 ? 4 : 8;
    if (!f->event_query || !count || count > 65535 || !allow(*off, count * step, length))
        return FALSE;
    for (unsigned i = 0; i < count; ++i, *off += step) {
        DWORD id = wide(data + *off);
        unsigned k = 0;
        while (k < f->events && f->event[k].id != id) ++k;
        if (op == CREATE_QUERY9) {
            if (k != f->events || k >= QUERY_LIMIT9 || wide(data + *off + 4) != QUERY_EVENT9)
                return FALSE;
            f->event[f->events++] = (Event9){id, FALSE};
        } else {
            if (k == f->events) return FALSE;
            if (op == DELETE_QUERY9) {
                f->issued -= f->event[k].issued;
                f->event[k] = f->event[--f->events];
            } else {
                if (op != ISSUE_QUERY9 || wide(data + *off + 4) != ISSUE_END9) return FALSE;
                if (!f->event[k].issued) ++f->issued;
                f->event[k].issued = TRUE;
            }
        }
    }
    return TRUE;
}

// After RESPONSECONTINUE, the runtime can ask for the remaining
// responses with an empty command stream. A continuation must make
// progress. Reserve a second header if any results still won't fit.
static DWORD response_space9(DWORD pending, DWORD offset, DWORD capacity)
{
    if (!pending || pending > QUERY_LIMIT9 || offset > capacity) return 0;
    DWORD space = capacity - offset, need = 8 + 12 * pending;
    if (space >= need) return need;
    return space < 28 ? 0 : 16 + 12 * ((space - 16) / 12);
}

// D3DNTHAL_DP2RESPONSE followed by (id, byte count, BOOL) records.
// Only overwrite consumed, pinned command bytes. Leave unreported
// queries pending when a continuation is necessary.
static DWORD respond9(Frame *f, BYTE *data, DWORD length)
{
    if (!f->issued || length < 8) return 0;
    DWORD n = f->issued, room = (length - 8) / 12;
    if (n > room) n = length < 16 ? 0 : (length - 16) / 12;
    DWORD out = 0;
    if (n) {
        DWORD header[] = {RESPONSE_QUERY9 | (n << 16), 8 + 12*n};
        vertex_copy8(data, header, sizeof header);
        out += sizeof header;
        for (unsigned i = 0; i < f->events && n; ++i) if (f->event[i].issued) {
            DWORD item[] = {f->event[i].id, sizeof(DWORD), TRUE};
            vertex_copy8(data + out, item, sizeof item);
            out += sizeof item;
            f->event[i].issued = FALSE;
            --f->issued;
            --n;
        }
    }
    if (f->issued) {
        DWORD header[] = {RESPONSE_CONTINUE9, 8};
        vertex_copy8(data + out, header, sizeof header);
        out += sizeof header;
    }
    return out;
}
