/* Include in the temporary NPDISP command handler only. No new
 * command in the production application or the upstream ABI.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
if (op == XPDM_COPY && !getenv("XPDM_SLOW")) {
    extern bool xpdm_copy(uint32_t *, const CopyRequest *);
    CopyRequest q;
    unsigned w, h;
    if (!d->pixels || !nd2_geometry(d, &w, &h) || !fetch(d, d->state.address, &q, sizeof q) ||
        !valid_copy(&q, w * h * 4, ND2_SIZE))
        return INVALID;
    return xpdm_copy(d->pixels, &q) ? OK : UNSUPPORTED;
}
