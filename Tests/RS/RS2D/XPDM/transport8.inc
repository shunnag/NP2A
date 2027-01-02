/* Synchronous NT5 display-driver transport for transformed draws.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
static BOOL packet8(volatile ULONG *port, DWORD op, const void *p)
{
    if (!port) return FALSE;
#ifdef RS_XPDM_GPU
    // The first packet after the page switch needs the shared planes.
    // While the previous GPU pass owns them, let the guest take timer
    // interrupts. The normal command still fences on timeout or failure.
    if (primary && primary->pending_flip && port == primary->registers) {
        primary->pending_flip = FALSE;
        for (unsigned n = 0; n < 65536; ++n)
            if (port[ND2_FLIP_POLL / 4] != ND2_GPU_FLIP) break;
    }
#endif
    __asm__ volatile("" ::: "memory");
    port[13] = (ULONG)p;
    port[14] = op;
    ULONG status = port[15];
    __asm__ volatile("" ::: "memory");
    if (status != 1) xpdm_report(186, status);
    return status == 1;
}

static BOOL send8(Frame *f, unsigned op)
{
    RS8Packet *q = &f->packet;
    q->op = op;
#ifdef RS_XPDM_GPU
    // The runtime may leave ZENABLE set when detaching the Z surface.
    DWORD z = q->style.z;
    if (!f->target.depth) q->style.z = 0;
#ifdef RS_XPDM_DDI9
    unsigned cards = q->cards, version = q->version;
    if ((op & RS8_AA) && f->fp_target == RS8_565) q->version = RS8_VERSION_AA565;
    q->cards = rs8_sample_cards(op, cards, f->sample_mask);
    if ((op & RS8_D24S8) && f->packed_depth == SURFACE_D32F) q->cards |= RS8_FLOAT_DEPTH;
    if ((op & RS8_D24S8) && f->packed_depth == SURFACE_D32) q->cards |= RS8_D32;
    if ((op & RS8_D24S8) && f->packed_depth == SURFACE_D24FS8) q->cards |= RS8_D24FS8;
    if (f->glide_samples && (op & (RS8_AA2 | RS8_AA4))) {
        q->cards |= RS8_GLIDE_SS;
        if (f->glide_samples == 8 && (op & RS8_AA4)) q->cards |= RS8_GLIDE_EIGHT;
    }
#endif
    BOOL ok = packet8(primary->registers, RS8_COMMAND, q);
#ifdef RS_XPDM_DDI9
    q->cards = cards;
    q->version = version;
#endif
    if (ok && (op & RS8_COUNT_SAMPLES)) f->samples += primary->registers[13];
    q->style.z = z;
    return ok;
#else
    return packet8(primary->registers, RS8_COMMAND, q);
#endif
}

#ifdef RS_XPDM_GPU
static BOOL exchange8(Frame *f, DWORD op, const XpdmTarget *t)
{
    (void)f;
    return packet8(primary->registers, op, t);
}
#endif

static BOOL open8(Frame *f, Display *p)
{
    RS8Packet *q = &f->packet;
    q->version = RS8_VERSION;
#ifdef RS_XPDM_GPU
    if (!f->target.rgb565) q->version = RS8_VERSION_XRGB;
#endif
    q->size = sizeof(*q);
    q->cards = p->cards;
    q->right = q->width = f->target.draw.width;
    q->bottom = q->height = f->target.draw.height;
    RS8Style *s = &q->style;
    s->z = s->write_z = !!f->target.depth;
    s->compare_z = 4;
    s->shade = 2;
    s->cull = 3;
    s->source = 2;
    s->destination = 1;
    s->compare = 8;
    s->factor = 0xffffffffu;
    RS8Stage *st = &s->stage;
    st->color = 4;
    st->alpha = 2;
    st->color1 = st->alpha1 = 2;
    st->color2 = st->alpha2 = 1;
    st->u = st->v = st->mag = st->min = st->mip = 1;
#ifdef RS_XPDM_TL
    vertex_init8(f);
#endif
#ifdef RS_XPDM_GPU
    attach_initial8(f);
#endif
    RS3DMode mode = {q->width, q->height};
    if (!request(p->port, TEST_BEGIN8, &mode, sizeof(mode), NULL, 0)) return FALSE;
#ifdef RS_XPDM_GPU
    return send8(f, RS8_SKIN_PROBE);
#elif defined(RS_XPDM_PS)
    return send8(f, RS8_PS_PROBE);
#elif defined(RS_XPDM_VS)
    return send8(f, RS8_VS_PROBE);
#elif defined(RS_XPDM_DDI8)
    return send8(f, RS8_STREAM_PROBE);
#elif defined(RS_XPDM_TL)
    return send8(f, RS8_COLOR_PROBE);
#else
    return send8(f, RS8_PROBE);
#endif
}

static BOOL present8(Frame *f)
{
    const Render *r = &f->target;
#ifdef RS_XPDM_GPU
    // EndScene may flush an offscreen FP target before the next
    // SETRENDERTARGET. Only exchange its depth plane. A conventional
    // scan-format copy would overwrite the shader's floating output.
    BOOL exchange = f->glide_front || f->sampling.type || f->fp_target;
#ifdef RS_XPDM_DDI9
    exchange |= f->glide_samples != 0 || current_front7(f) != 0;
#endif
    if (exchange) {
        if (f->glide_front) {
#ifdef RS_XPDM_GLIDE_8888
            if (f->glide_rgba) {
                if (r->rgb565 || f->fp_target || f->sampling.type) return FALSE;
            } else
#endif
            {
                if (!r->rgb565 || f->packed_depth || f->sampling.type) return FALSE;
            }
        }
        XpdmTarget t = {target_version8(f), sizeof t, XPDM_STORE, target_format9(f, f->fp_target),
                        r->base, r->pitch, r->depth, r->zPitch, r->draw.width, r->draw.height};
        if (!send8(f, RS8_END) || !exchange_target8(f, &t, f->sampling, TRUE)) return FALSE;
        f->dirty = FALSE;
        f->reload_target = TRUE;
        return TRUE;
    }
#endif
    CopyRequest q = {XPDM_VERSION, sizeof(q), r->rgb565 ? XPDM_565 : XPDM_COPY, primary->cards,
                     r->base, r->pitch, r->draw.width, r->draw.height};
#ifdef RS_XPDM_GPU
    if (!r->rgb565) q.code = XPDM_XRGB;
#endif
    if (!send8(f, RS8_END) || !packet8(primary->registers, q.code, &q)) return FALSE;
    if (r->depth) {
#ifdef RS_XPDM_GPU
        q.version = target_version8(f);
#endif
        q.code = XPDM_Z;
        q.base = r->depth;
        q.pitch = r->zPitch;
        if (!packet8(primary->registers, q.code, &q)) return FALSE;
    }
    f->dirty = FALSE;
#ifdef RS_XPDM_GPU
    f->reload_target = TRUE;
#endif
    return TRUE;
}
