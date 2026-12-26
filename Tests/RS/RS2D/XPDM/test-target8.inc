// Exercise the same driver code as D3DDP2OP_SETRENDERTARGET, including
// partial failures. No physical or virtual surface addresses leave NT.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static DWORD reject_exchange, stores, binds;

static BOOL exchange8(Frame *f, DWORD op, const XpdmTarget *t)
{
    assert(t->version == XPDM_VERSION && t->size == sizeof *t && t->code == op);
    assert(targets_valid(t->base, t->width, t->height, t->pitch, t->depth, t->z_pitch, f->target.rgb565));
    if (op == XPDM_STORE) {
        assert(f->target.base == t->base && f->target.depth == t->depth && f->dirty);
        ++stores;
    } else {
        assert(op == XPDM_BIND);
        ++binds;
    }
    return op != reject_exchange;
}

static void test_targets8(void)
{
    static Frame f;
    enum { back = 0x70301, zi = 0xb9037, tex = 0xfffac789u, flat = FB_SIZE, zb = 2 * FB_SIZE };
    f.handle = back;
    f.zHandle = zi;
    f.target.base = flat;
    f.target.pitch = 4096;
    f.target.draw.width = 1024;
    f.target.draw.height = 768;
    f.target.depth = zb;
    f.target.zPitch = 2048;
    f.dirty = f.inside = TRUE;
    attach_initial8(&f);
    assert(f.surfaces == 2 && select_target8(&f, back, zi) && !binds);
    assert(keep_surface8(&f, tex, 3 * FB_SIZE, 516, 128, 128, FALSE));
    DWORD cmd[] = {0x10029, tex, zi}, error;
    assert(!commands(&f, (BYTE *)cmd, sizeof cmd - 1, NULL, &error) && !error && !binds);
    reject_exchange = XPDM_STORE;
    assert(!commands(&f, (BYTE *)cmd, sizeof cmd, NULL, &error) && stores == 1 && !binds);
    reject_exchange = XPDM_BIND;
    assert(!commands(&f, (BYTE *)cmd, sizeof cmd, NULL, &error) && stores == 2 && binds == 1);
    assert(f.handle == back && f.target.base == flat && f.dirty);
    reject_exchange = 0;
    assert(commands(&f, (BYTE *)cmd, sizeof cmd, NULL, &error) && f.inside && !f.dirty);
    assert(f.target.base == 3 * FB_SIZE && f.target.pitch == 516 && f.zHandle == zi);
    assert(f.packet.width == 128 && f.packet.height == 128 && f.tl.width == 128 && f.tl.height == 128);
    assert(select_target8(&f, tex, 0) && !f.target.depth && !f.target.zPitch);
    assert(!select_target8(&f, zi, tex) && !select_target8(&f, 0, 0));
    assert(!keep_surface8(&f, 77, 4 * FB_SIZE, 508, 128, 128, FALSE));
    assert(keep_surface8(&f, 77, 3 * FB_SIZE + 4096, 256, 128, 128, TRUE));
    assert(!select_target8(&f, tex, 77) && !select_target8(&f, back, 77));
    release_surface8(&f, 77, zb);
    assert(surface8(&f, 77));
    release_surface8(&f, 77, 0);
    assert(!surface8(&f, 77));
    flip_surface8(&f, 0, flat);
    assert(!surface8(&f, back)->base && f.target.base == 3 * FB_SIZE);
    f.dirty = TRUE;
    assert(select_target8(&f, back, zi) && !f.target.base && f.target.depth == zb);
    release_surface8(&f, 0, 3 * FB_SIZE);
    assert(!select_target8(&f, tex, 0));
    for (unsigned i = 2; i < RS8_TARGETS; ++i)
        assert(keep_surface8(&f, i, 3 * FB_SIZE + 32 * i, 16, 4, 2, FALSE));
    assert(!keep_surface8(&f, 9000, 4 * FB_SIZE, 16, 4, 2, FALSE));
    assert(keep_surface8(&f, 3, 4 * FB_SIZE, 16, 4, 2, FALSE));
    puts("RS-GPU: target switches, larger shared Z, flips, handles and failed binds OK");
}
