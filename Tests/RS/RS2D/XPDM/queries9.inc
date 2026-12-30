// Direct3D 9 queries are scoped to a single device context.
// The system runtime owns the command buffer and the query IDs.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
enum { CREATE_QUERY9 = 84, RESPONSE_CONTINUE9 = 87, RESPONSE_QUERY9 = 88,
       DELETE_QUERY9 = 90, ISSUE_QUERY9 = 91, ISSUE_END9 = 1, ISSUE_BEGIN9 = 2 };

static BOOL query9(Frame *f, DWORD op, DWORD count, const BYTE *data, DWORD *off, DWORD length)
{
    unsigned step = op == DELETE_QUERY9 ? 4 : 8;
    if (!f->event_query || !count || count > 65535 || !allow(*off, count * step, length))
        return FALSE;
    for (unsigned i = 0; i < count; ++i, *off += step) {
        DWORD id = wide(data + *off);
        unsigned k = 0;
        while (k < f->queries && f->query[k].id != id) ++k;
        if (op == CREATE_QUERY9) {
            DWORD type = wide(data + *off + 4);
            if (k != f->queries || k >= QUERY_LIMIT9 ||
                (type != QUERY_EVENT9 && !(type == QUERY_OCCLUSION9 && f->occlusion_query)))
                return FALSE;
            f->query[f->queries++] = (Query9){.id = id, .type = type};
            continue;
        }
        if (k == f->queries) return FALSE;
        Query9 *q = f->query + k;
        if (op == DELETE_QUERY9) {
            f->issued -= q->issued;
            f->counting -= q->active;
            *q = f->query[--f->queries];
            continue;
        }
        if (op != ISSUE_QUERY9) return FALSE;
        DWORD flags = wide(data + *off + 4);
        if (!flags) continue;
        if (flags == ISSUE_BEGIN9 && q->type == QUERY_OCCLUSION9) {
            // BEGIN restarts a running interval and discards an old
            // result, even if it was waiting for response space.
            f->issued -= q->issued;
            q->issued = FALSE;
            if (!q->active) ++f->counting;
            q->active = TRUE;
            q->start = f->samples;
        } else if (flags == ISSUE_END9) {
            unsigned long long n = q->active ? f->samples - q->start : 0;
            q->value = q->type == QUERY_EVENT9 ? TRUE : n > 0xffffffffu ? 0xffffffffu : (DWORD)n;
            f->counting -= q->active;
            q->active = FALSE;
            if (!q->issued) ++f->issued;
            q->issued = TRUE;
        } else {
            return FALSE;
        }
    }
    return TRUE;
}

#if defined(RS_XPDM_DDI9) || !defined(RS_XPDM_GUEST)
// Only the DDI 9 callback and the host parser tests emit responses.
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

// D3DNTHAL_DP2RESPONSE followed by (id, byte count, DWORD) records.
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
        for (unsigned i = 0; i < f->queries && n; ++i) if (f->query[i].issued) {
            DWORD item[] = {f->query[i].id, sizeof(DWORD), f->query[i].value};
            vertex_copy8(data + out, item, sizeof item);
            out += sizeof item;
            f->query[i].issued = FALSE;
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
#endif
