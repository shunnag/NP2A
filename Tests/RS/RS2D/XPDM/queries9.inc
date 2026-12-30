// Direct3D 9 queries are scoped to a single device context.
// The system runtime owns the command buffer and the query IDs.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
enum { CREATE_QUERY9 = 84, RESPONSE_CONTINUE9 = 87, RESPONSE_QUERY9 = 88,
       DELETE_QUERY9 = 90, ISSUE_QUERY9 = 91, ISSUE_END9 = 1, ISSUE_BEGIN9 = 2 };

#ifdef RS_XPDM_TIME9
static BOOL device_time9(DWORD type, unsigned long long *out);

static BOOL issue_time9(Frame *f, Query9 *q, DWORD flags)
{
    BOOL interval = q->type == QUERY_DISJOINT9;
    if (flags != ISSUE_END9 && (flags != ISSUE_BEGIN9 || !interval)) return FALSE;
    unsigned long long now;
    if (!device_time9(q->type, &now)) return FALSE;
    if (flags == ISSUE_BEGIN9) {
        f->issued -= q->issued;
        q->issued = FALSE;
        q->active = TRUE;
        q->start = now;
    } else {
        unsigned long long value = interval ? !q->active || q->start != now : now;
        q->value = (DWORD)value;
        q->high = (DWORD)(value >> 32);
        q->active = FALSE;
        if (!q->issued) ++f->issued;
        q->issued = TRUE;
    }
    return TRUE;
}
#endif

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
                (type != QUERY_EVENT9 && !(type == QUERY_OCCLUSION9 && f->occlusion_query)
#ifdef RS_XPDM_TIME9
                 && !(type >= QUERY_TIMESTAMP9 && type <= QUERY_FREQUENCY9 && f->time_query)
#endif
                ))
                return FALSE;
            f->query[f->queries++] = (Query9){.id = id, .type = type};
            continue;
        }
        if (k == f->queries) return FALSE;
        Query9 *q = f->query + k;
        if (op == DELETE_QUERY9) {
            f->issued -= q->issued;
#ifdef RS_XPDM_TIME9
            if (q->type == QUERY_OCCLUSION9)
#endif
                f->counting -= q->active;
            *q = f->query[--f->queries];
            continue;
        }
        if (op != ISSUE_QUERY9) return FALSE;
        DWORD flags = wide(data + *off + 4);
        if (!flags) continue;
#ifdef RS_XPDM_TIME9
        if (q->type >= QUERY_TIMESTAMP9) {
            if (!issue_time9(f, q, flags)) return FALSE;
            continue;
        }
#endif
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
// A response record carries a DWORD or UINT64. Keep records in query
// order and do not split one across continuations. The final response
// needs no continuation header, even when only the exact size fits.
static DWORD query_bytes9(const Query9 *q)
{
    return q->type == QUERY_TIMESTAMP9 || q->type == QUERY_FREQUENCY9 ? 16 : 12;
}

static DWORD response_space9(const Frame *f, DWORD offset, DWORD capacity)
{
    if (!f->issued || f->issued > f->queries || f->queries > QUERY_LIMIT9 || offset > capacity)
        return 0;
    DWORD space = capacity - offset, used = 8, pending = f->issued;
    for (unsigned i = 0; i < f->queries; ++i) if (f->query[i].issued) {
        DWORD bytes = query_bytes9(f->query + i);
        if (used + bytes + (pending > 1 ? 8 : 0) > space) return used > 8 ? used + 8 : 0;
        used += bytes;
        if (!--pending) return used;
    }
    return 0;
}

// Only overwrite consumed, pinned command bytes. An initial submission
// may have room for just RESPONSECONTINUE. An empty poll must progress.
static DWORD respond9(Frame *f, BYTE *data, DWORD length)
{
    if (!f->issued || length < 8) return 0;
    DWORD count = 0, out = 8;
    for (unsigned i = 0; i < f->queries; ++i) if (f->query[i].issued) {
        Query9 *q = f->query + i;
        DWORD bytes = query_bytes9(q);
        if (out + bytes + (f->issued > 1 ? 8 : 0) > length) break;
        DWORD item[] = {q->id, bytes - 8, q->value, q->high};
        vertex_copy8(data + out, item, bytes);
        out += bytes;
        q->issued = FALSE;
        --f->issued;
        ++count;
    }
    if (count) {
        DWORD header[] = {RESPONSE_QUERY9 | (count << 16), out};
        vertex_copy8(data, header, 8);
    } else out = 0;
    if (f->issued) {
        DWORD header[] = {RESPONSE_CONTINUE9, 8};
        vertex_copy8(data + out, header, 8);
        out += 8;
    }
    return out;
}
#endif
