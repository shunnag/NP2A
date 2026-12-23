/* Include in the temporary NPDISP command handler only. No new
 * command in the production application or the upstream ABI.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
if ((op == XPDM_COPY || op == XPDM_Z) && !getenv("XPDM_SLOW")) {
    extern bool xpdm_copy(uint32_t *, const CopyRequest *);
    CopyRequest q;
    unsigned w, h;
    if (!d->pixels || !nd2_geometry(d, &w, &h) || !fetch(d, d->state.address, &q, sizeof q) || q.code != op ||
        !valid_copy(&q, w * h * 4, XPDM_BYTES))
        return INVALID;
    return xpdm_copy(d->pixels, &q) ? OK : UNSUPPORTED;
}
