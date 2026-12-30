// Test the real stream commands with synthetic addresses. The host
// never dereferences a guest VA here. Model and transformed draws are
// checked separately by the MMIO tests in model8.inc and check8.inc.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static StreamDraw8 sent;
static BOOL send_stream8(Frame *f, const StreamDraw8 *s)
{
    sent = *s;
    Vertices v = {.v = (const BYTE *)(uintptr_t)s->vertices, .bytes = s->bytes,
                  .stride = f->stream.stride, .type = f->stream.fvf};
#ifdef RS_XPDM_GPU
    if (s->packed_stride) {
        v.v = (const BYTE *)&f->gather;
        v.stride = s->packed_stride;
    }
#endif
    return submit8(f, &v, s->count, s->primitive, s->start, s->indices, s->step);
}

static BOOL token8(Frame *f, const Vertices *user, const DWORD *words, unsigned size)
{
    BYTE raw[68]; // one 64-byte CREATE_PS plus the unaligned prefix
    assert(size <= sizeof raw - 4);
    BOOL ok = FALSE;
    for (unsigned a = 0; a < 4; ++a) {
        DWORD offset = 777;
        memcpy(raw + a, words, size);
        unsigned before = pushes;
        for (unsigned n = 0; n < size; ++n)
            assert(!commands(f, raw + a, n, user, &offset));
        assert(before == pushes);
        BOOL done = commands(f, raw + a, size, user, &offset);
        if (a) assert(ok == done);
        ok = done;
    }
    return ok;
}

static void stream_draws(void)
{
    static Frame f;
    f.fill = 3;
    const Vertices *v = NULL;
    DWORD vb = 0xf0012000u, ib = 0xf0012001u;
    enum { va = 0x770000, ia = 0x810000, n = 32, pitch = 32 };
    register_buffer8(&f, vb, va, 39936);
    register_buffer8(&f, ib, ia, 2376);
    assert(!binding8(&f, 0, vb, 2, &f.packet.image));
#define TOKEN(...) token8(&f, v, (DWORD[]){__VA_ARGS__}, sizeof((DWORD[]){__VA_ARGS__}))
    assert(TOKEN(0x1002f, 0x112));                 // XYZ, normal, one UV set
    assert(TOKEN(0x10031, 0, vb, pitch));
    assert(TOKEN(0x10033, ib, 2));
    assert(TOKEN(0x10035, 4, 109, 3, 25, 102, n));
    RS8Packet *q = &f.packet;
    assert(sent.vertices == va + 112 * pitch && sent.bytes == 25 * pitch && !sent.user);
    assert(sent.indices == ia + 204 && sent.index_bytes == n * 6 && sent.start == 0u - 3);
    assert(q->op == RS8_MODEL && q->vertices == sent.vertices && q->bytes == sent.bytes &&
           q->indices == sent.indices && q->index_stride == 6 && q->start == sent.start);
    assert(TOKEN(0x1003c, 4, 109 * pitch, 3, 25, 204, n));
    assert(sent.vertices == va + 112 * pitch && sent.indices == ia + 204);
    assert(TOKEN(0x1003a, 13, 0xffffffffu, 6));
    assert(sent.vertices == va + 13 && sent.bytes == 8 * pitch && !sent.user &&
           sent.primitive == RS8_FAN && !sent.indices && sent.start == 0);
    unsigned previous = pushes;
    assert(TOKEN(0x2003a, 0, 7, 1, 39936 - 4*pitch, 0, 2));
    assert(pushes == previous + 8 && sent.vertices == va + 39936 - 4*pitch);
    assert(!TOKEN(0x1003a, 39937 - 4*pitch, 0, 2));
    assert(!TOKEN(0x1003a, 0, 0, 0) && !TOKEN(0x1003a, UINT32_MAX, 0, 1));
#ifdef RS_XPDM_GPU
    q->width = 640;
    q->height = 480;
    assert(TOKEN(0x1004f, 11, 14, 615, 470));
    assert(!TOKEN(0x1004f, 11, 14, 641, 470));
    assert(!TOKEN(0x1004f, 11, UINT32_MAX, 640, 470));
    assert(!TOKEN(0x1004f, 11, 14, 10, 470));
    assert(!TOKEN(0x4f));
    assert(TOKEN(0x10008, 174, 1));
    assert(TOKEN(0x10034, 4, 1, n) && q->op == (RS8_MODEL | RS8_SCISSOR));
    assert(q->left == 11 && q->top == 14 && q->right == 615 && q->bottom == 470);
    assert(TOKEN(0x1002a, 3, 0x123456, 0, 0, 25, 10, 630, 240) && q->op == RS8_CLEAR);
    assert(q->left == 25 && q->top == 14 && q->right == 615 && q->bottom == 240);
    unsigned prior = pushes;
    f.dirty = FALSE;
    assert(TOKEN(0x1002a, 1, 0, 0, 0, 0, 0, 11, 480) && !f.dirty);
    assert(TOKEN(0x1004f, 22, 23, 22, 26));
    assert(TOKEN(0x10034, 4, 1, n) && pushes == prior && !f.dirty);
    assert(TOKEN(0x2004f, 23, 24, 26, 50, 0, 0, 640, 480));
    assert(TOKEN(0x10034, 4, 1, n) && q->op == RS8_MODEL && f.dirty);
    assert(TOKEN(0x10008, 174, 0));
    // Guard-band vertices retain the viewport, including when it
    // intersects a scissor or covers no samples after intersection.
    assert(TOKEN(0x1002f, 0x144));
    assert(TOKEN(0x1001c, 67, 73, 43, 45));
    assert(TOKEN(0x10034, 4, 1, n) && q->op == (RS8_DRAW | RS8_SCISSOR));
    assert(q->left == 67 && q->top == 73 && q->right == 110 && q->bottom == 118);
    assert(TOKEN(0x10008, 174, 1) && TOKEN(0x1004f, 80, 23, 220, 101));
    assert(TOKEN(0x10034, 4, 1, n) && q->left == 80 && q->top == 73 && q->right == 110 && q->bottom == 101);
    prior = pushes;
    assert(TOKEN(0x1004f, 110, 73, 220, 101) && TOKEN(0x10034, 4, 1, n) && pushes == prior);
    assert(TOKEN(0x1001c, 1, 1, UINT32_MAX, 123) && !TOKEN(0x10034, 4, 1, n));
    assert(TOKEN(0x10008, 174, 0) && TOKEN(0x1001c, 0, 0, 640, 480));
    assert(TOKEN(0x10034, 4, 1, n) && q->op == RS8_DRAW);
    assert(TOKEN(0x1002f, 0x112));
    // SETSTREAMSOURCE2 adds a byte offset even when the subsequent
    // draw counts vertices. Include sub-stride and signed offsets.
    assert(TOKEN(0x10050, 0, vb, pitch + 4, pitch));
    assert(TOKEN(0x10034, 4, 1, n) && sent.vertices == va + 2*pitch + 4);
    assert(TOKEN(0x1003b, 4, 1, n) && sent.vertices == va + pitch + 5);
    assert(TOKEN(0x10035, 4, 0u - 4, 3, 25, 0, n) && sent.vertices == va + 4);
    assert(TOKEN(0x1003c, 4, 0u - (4*pitch + 4), 3, 25, 0, n) && sent.vertices == va);
    assert(!TOKEN(0x1003c, 4, 0u - (4*pitch + 5), 3, 25, 0, n));
    assert(!TOKEN(0x10035, 4, 0x80000000u, 3, 25, 0, n));
    assert(!TOKEN(0x10050, 0, vb, UINT32_MAX, pitch));
    assert(!TOKEN(0x10050, 1, vb, 0, pitch));
    assert(!TOKEN(0x10050, 0, vb, 0, RS8_MAX_STRIDE + 1));
    assert(f.stream.offset == pitch + 4);
    assert(TOKEN(0x10050, 0, vb, 39936 - 3*pitch, pitch));
    assert(TOKEN(0x10034, 4, 0, 1) && sent.vertices == va + 39936 - 3*pitch);
    assert(!TOKEN(0x1003b, 4, 1, 1));
    assert(TOKEN(0x10050, 0, 0, 0, 0) && !f.stream.offset && !TOKEN(0x10034, 4, 0, 1));
    assert(TOKEN(0x10050, 0, vb, 3, pitch) && TOKEN(0x10032, 0, pitch) && !f.stream.offset);
    assert(TOKEN(0x10050, 0, vb, 3, pitch) && TOKEN(0x10031, 0, vb, pitch) && !f.stream.offset);
    // A previous core does not accept these primitives. Negotiate the
    // feature first; LASTPIXEL is independent of indexed submission.
    assert(!TOKEN(0x10034, 2, 1, n) && !TOKEN(0x10035, 3, 0, 0, 1, 0, 1));
    f.lines = TRUE;
    assert(TOKEN(0x10008, 16, 1) && f.last_pixel);
    assert(TOKEN(0x10034, 2, 7, n) && q->primitive == RS8_LINES_LAST);
    assert(sent.vertices == va+7*pitch && sent.bytes == 2*n*pitch && !sent.indices);
    assert(TOKEN(0x1003b, 3, 13, n) && q->primitive == RS8_LINE_STRIP_LAST);
    assert(sent.vertices == va+13 && sent.bytes == (n+1)*pitch);
    assert(TOKEN(0x10008, 16, 0) && !f.last_pixel);
    assert(TOKEN(0x10035, 2, 0u-3, 3, 25, 7, n) && q->primitive == RS8_LINES);
    assert(sent.vertices == va && sent.indices == ia+14 && sent.index_bytes == n*4 && sent.step == 4);
    assert(TOKEN(0x1003c, 3, 0, 0, 25, 5, n) && q->primitive == RS8_LINE_STRIP);
    assert(sent.indices == ia+5 && sent.index_bytes == (n+1)*2 && sent.step == 2);
    assert(!TOKEN(0x10034, 2, 0, UINT32_MAX) && !TOKEN(0x10034, 3, 0, 0));
    assert(!TOKEN(0x1003c, 3, 0, 0, 25, 2376-(n+1)*2+1, n));
    f.lines = FALSE;
    assert(TOKEN(0x10034, 1, 112, n));
    assert(sent.vertices == va + 112 * pitch && sent.bytes == n * pitch && sent.primitive == RS8_POINTS);
    assert(TOKEN(0x1003b, 1, 112 * pitch + 2, n));
    assert(sent.vertices == va + 112 * pitch + 2 && sent.bytes == n * pitch);
    assert(!TOKEN(0x10035, 1, 0, 0, 1, 0, 1));
    assert(TOKEN(0x20008, 156, 1, 160, 0x3f800000) && f.point.sprite && f.point.c == 0x3f800000);
#endif
    assert(TOKEN(0x10034, 4, 112, n));
    assert(sent.vertices == va + 112 * pitch && sent.bytes == 3 * n * pitch && !sent.indices);
    assert(TOKEN(0x1003b, 6, 112 * pitch + 2, n));
    assert(sent.vertices == va + 112 * pitch + 2 && sent.bytes == (n + 2) * pitch &&
           sent.primitive == RS8_FAN);
    // Negative base vertex and negative byte offset. A byte offset
    // need not be divisible by the stride of the new stream.
    assert(TOKEN(0x10035, 5, 0u - 3, 3, 25, 0, n));
    assert(sent.vertices == va && sent.primitive == RS8_STRIP && sent.index_bytes == (n + 2) * 2);
    assert(TOKEN(0x1003c, 6, 0u - (pitch * 3 - 4), 3, 25, 2, n));
    assert(sent.vertices == va + 4 && sent.indices == ia + 2 && sent.step == 2);
    unsigned before = pushes;
    assert(!TOKEN(0x10035, 4, 0u - 4, 3, 25, 0, n));
    assert(!TOKEN(0x1003c, 4, 0u - (pitch * 3 + 1), 3, 25, 0, n));
    assert(!TOKEN(0x10035, 4, 0x80000000u, 3, 25, 0, n));
    assert(!TOKEN(0x10035, 4, 0x7fffffffu, 3, 25, 0, n));
    assert(!TOKEN(0x10035, 4, 0, 65535, 2, 0, n));
    assert(!TOKEN(0x10035, 4, 0, 0, 0, 0, n));
    assert(!TOKEN(0x10035, 4, 0, 0, 1, UINT32_MAX, n));
    assert(!TOKEN(0x1003c, 4, 0, 0, 1, 2376 - n * 6 + 1, n));
    assert(!TOKEN(0x10034, 4, 39936 / pitch - 3 * n + 1, n));
    assert(!TOKEN(0x10034, 4, UINT32_MAX, 1));
    assert(!TOKEN(0x10034, 4, 0, UINT32_MAX));
    assert(!TOKEN(0x10034, 3, 0, 1));
    assert(!TOKEN(0x1002f, 0x113));
    assert(!TOKEN(0x10038, 5));
    assert(!TOKEN(0x10031, 1, vb, pitch));
    assert(!TOKEN(0x10031, 0, vb, RS8_MAX_STRIDE + 1));
    assert(!TOKEN(0x10033, ib, 4));
    assert(pushes == before && TOKEN(0x10038, 0));
#ifdef RS_XPDM_INDEX32
    f.index32 = TRUE;
    assert(TOKEN(0x10033, ib, 4));
    assert(!TOKEN(0x10033, ib, 3));
    assert(TOKEN(0x10035, 4, 0u - 70000, 70003, 25, 102, n));
    assert(sent.vertices == va + 3*pitch && sent.bytes == 25*pitch);
    assert(sent.indices == ia + 408 && sent.index_bytes == n*12 && sent.step == 12);
    assert(q->start == 0u - 70003 && q->index_stride == 12);
    assert(TOKEN(0x1003c, 4, 0u - 70000*pitch, 70003, 25, 409, n));
    assert(sent.vertices == va + 3*pitch && sent.indices == ia + 409 && sent.index_bytes == n*12);
    for (DWORD kind = 5; kind <= 6; ++kind) {
        assert(TOKEN(0x10035, kind, 0, 7, 25, 12, n));
        assert(sent.indices == ia+48 && sent.step == 4 && sent.index_bytes == (n+2)*4);
    }
    f.lines = TRUE;
    assert(TOKEN(0x10035, 2, 0, 7, 25, 12, n));
    assert(sent.indices == ia+48 && sent.step == 8 && sent.index_bytes == n*8);
    assert(TOKEN(0x1003c, 3, 0, 7, 25, 13, n));
    assert(sent.indices == ia+13 && sent.step == 4 && sent.index_bytes == (n+1)*4);
    f.lines = FALSE;
    DWORD high = RS8_INDEX32_VERTICES - 25;
    assert(TOKEN(0x10035, 4, 0u - high, high, 25, 0, n));
    assert(sent.vertices == va && sent.start == 0u - high);
    unsigned wide_before = pushes;
    assert(!TOKEN(0x10035, 4, 0u - high, high, 26, 0, n));
    assert(!TOKEN(0x10035, 4, 0u - high - 1, high, 25, 0, n));
    assert(!TOKEN(0x10035, 4, 0, 0, 25, 0x40000000u, n));
    assert(!TOKEN(0x1003c, 4, 0, 0, 25, 2376 - n*12 + 1, n));
    f.index32 = FALSE;
    assert(!TOKEN(0x10035, 4, 0, 0, 25, 0, n) && pushes == wide_before);
    assert(TOKEN(0x10033, ib, 2));
#endif
    assert(TOKEN(0x10035, 4, 0, 0, 1, 1188 - n * 3, n));
    assert(TOKEN(0x10034, 4, 39936 / pitch - 3 * n, n));
    // Release of the previous allocation cannot remove its replacement.
    register_buffer8(&f, vb, va + 256, 3 * pitch);
    release_buffer8(&f, vb, va);
    assert(TOKEN(0x10034, 4, 0, 1) && sent.vertices == va + 256);
    release_buffer8(&f, vb, va + 256);
    assert(!TOKEN(0x10034, 4, 0, 1));
    register_buffer8(&f, vb, va, 3 * pitch);
    assert(!TOKEN(0x10034, 4, 0, 1)); // new handle needs a fresh bind
    assert(TOKEN(0x10031, 0, vb, pitch) && TOKEN(0x10034, 4, 0, 1));
    register_buffer8(&f, vb, 0x7fff0000, 3 * pitch);
    assert(!TOKEN(0x10034, 4, 0, 1));
    assert(TOKEN(0x10032, 0, 28) && TOKEN(0x1002f, 0x144));
    assert(!TOKEN(0x10034, 4, 0, 1));
    Vertices um = {.v = (const BYTE *)(uintptr_t)va, .bytes = 112, .stride = 28};
    v = &um;
    assert(TOKEN(0x1003a, 28, 0, 1) && sent.user && sent.vertices == va + 28);
    assert(!TOKEN(0x1003a, 29, 0, 1));
    assert(TOKEN(0x10034, 4, 1, 1) && sent.vertices == va + 28 && sent.bytes == 84 && sent.user);
    assert(!TOKEN(0x10034, 4, 2, 1));
    assert(TOKEN(0x1003c, 4, 0, 1, 3, 10, 1) && sent.vertices == va + 28);
    assert(!TOKEN(0x1003c, 4, 1, 1, 3, 10, 1));
    register_buffer8(&f, ib, 0, 0);
    assert(!TOKEN(0x1003c, 4, 0, 1, 3, 10, 1));
    assert(TOKEN(0x1002f, 0) && !f.stream.stride && !f.stream.user);
    assert(TOKEN(0x1002f, 0x144) && !TOKEN(0x10034, 4, 0, 1));
    register_buffer8(&f, vb, va, 3 * pitch);
    assert(TOKEN(0x10031, 0, vb, pitch) && TOKEN(0x10034, 4, 0, 1));
    assert(TOKEN(0x1002f, 0) && !f.stream.vb);
    assert(TOKEN(0x1002f, 0x112) && !TOKEN(0x10034, 4, 0, 1));
    assert(TOKEN(0x10019, 18u << 16, 0) && q->style.stage.mip == 1);
    assert(TOKEN(0x10019, 18u << 16, 1) && q->style.stage.mip == 2);
    assert(TOKEN(0x10019, (18u << 16) | 2, 2) && f.third.layer.stage.mip == 3);
    assert(!TOKEN(0x10019, 18u << 16, 3));
#undef TOKEN
    pushes = 0;
    puts("Direct3D 8 DDI: VB, IB, UM, clipped fans, byte and element offsets, signed bases and mip enums OK");
}
