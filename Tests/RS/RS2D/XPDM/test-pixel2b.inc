// ps_2_b shares a 512-slot budget. Exercise the last temporary, short
// and full programs, and copies crossing both control-page boundaries.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static void ps_math2b(ND2 *d)
{
    enum { R = 0x80e40000u, T = 0x800f0000u, C = 0xa0e40000u, OUT = 0x800f0800u };
    unsigned words[RS8_PS2X_WORDS] = {0};
    RS8PS20Info info;
    RS8PS20State state = {0};
    unsigned n = 0;
    for (unsigned k = 0; k < 511; ++k) {
        unsigned mad[] = {0x04000004, T + 31, C + 31, C, k ? R + 31 : C + 1};
        memcpy(words + n, mad, sizeof mad);
        n += 5;
    }
    words[n++] = 0x02000001;
    words[n++] = OUT;
    words[n++] = R + 31;
    assert(n > 2*RS8_PS2X_PAGE && n < RS8_PS2X_WORDS);
    assert(!rs8_ps20_stream(&info, state.inst, words, n, 0));
    assert(!rs8_ps20_stream(&info, state.inst, words, n-1, 1));
    assert(!rs8_ps20_stream(&info, state.inst, words, n+1, 1));
    assert(!rs8_ps20_stream(&info, state.inst, words, RS8_PS2X_WORDS+1, 1));
    words[n-1] = R + 32;
    assert(!rs8_ps20_stream(&info, state.inst, words, n, 1));
    words[n-1] = R + 31;
    words[1] = T + 32;
    assert(!rs8_ps20_stream(&info, state.inst, words, n, 1));
    words[1] = T + 31;
    assert(rs8_ps20_stream(&info, state.inst, words, n, 1));
    assert(info.count == 512 && info.slots == 512 && info.outputs == 1);
    RS8PS20Code code = {.size = RS8_PS2X};
    assert(!rs8_ps20_decode(&info, state.inst, &code));

    // Map contiguous program words into three nonconsecutive unaligned
    // guest ranges. Keep the source bytes out of the resulting state.
    BYTE pages[4*ND2_PAGE] = {0};
    Machine *m = d->context;
    m->shader_pages = pages;
    RS8PS2XHeader h = {.words = n, .address = {0x7003,0x8105,0x6007}};
    for (unsigned i = 0; i < 3; ++i) {
        unsigned k = i * RS8_PS2X_PAGE;
        unsigned amount = n-k > RS8_PS2X_PAGE ? RS8_PS2X_PAGE : n-k;
        memcpy(pages + (h.address[i]-0x6000), words + k, 4*amount);
    }
    RS8PSBinding bind = {.program = 0x4001};
    for (unsigned i = 0; i < 4; ++i) {
        code.constants[0][i] = 0x3f800000;
        code.constants[31][i] = 0x3a800000; // 1 / 1024
    }
    for (unsigned i = 0; i < 6; ++i) {
        RS8PS2XHeader test = h;
        if (i < 3) test.address[i] = 0x9fff;
        if (i == 3) test.words = 0;
        if (i == 4) test.words = RS8_PS2X_WORDS + 1;
        memcpy(code.code, &test, sizeof test);
        memcpy(m->pages[0]+1, &code, sizeof code);
        memset(&state, 0, sizeof state);
        assert(rs8_ps20_open(d, &bind, &state) == (i == 5));
    }
    m->shader_pages = NULL;
    memset(pages, 0xcc, sizeof pages);
    assert(rs8_ps_bytes(&state.base) == __builtin_offsetof(RS8PS20State, high));
    state.base.model20 = 2;
    assert(rs8_ps_bytes(&state.base) == __builtin_offsetof(RS8PS20State, input));
    state.base.model20 = 1;
    RS8PSFace face = {0};
    RS8Color color = {0}, zero = {0};
    float depth = -1;
    assert(rs8_ps20_fragment(NULL, &state, &face, zero, &color, zero, false, zero, &depth,
                             (RS8PS20Steps){0}));
    for (unsigned i = 0; i < 4; ++i) assert(color[i] == 511.f/1024);
    assert(depth == -1);

    // Matrix sources must be contiguous even at the original r11 limit.
    unsigned matrix[] = {0x03000014,T,C,R+10,0x02000001,OUT,R};
    assert(!rs8_ps20_stream(&info, state.inst, matrix, 7, 0));
    assert(rs8_ps20_stream(&info, state.inst, matrix, 7, 1) && info.slots == 5);
    matrix[3] = R + 29;
    assert(!rs8_ps20_stream(&info, state.inst, matrix, 7, 1));

    // 33 texture instructions are legal in ps_2_b. The per-op costs
    // change for cube, bias, projective and kill instructions.
    unsigned setup[] = {0x0200001f,0x80000000,0xb00f0007,0x0200001f,0x90000000,0xa00f080f};
    memcpy(words, setup, sizeof setup);
    n = 6;
    for (unsigned i = 0; i < 33; ++i) {
        unsigned tex[] = {0x03000042,T,0xb0e40007,0xa0e4080f};
        memcpy(words + n, tex, sizeof tex);
        n += 4;
    }
    unsigned tail[] = {0x01000041,T,0x02000001,OUT,R};
    memcpy(words + n, tail, sizeof tail);
    n += 5;
    assert(!rs8_ps20_stream(&info, state.inst, words, n, 0));
    for (unsigned cube = 0; cube < 2; ++cube) for (unsigned control = 0; control < 3; ++control) {
        words[4] = cube ? 0x98000000u : 0x90000000u;
        for (unsigned j = 0; j < 33; ++j) words[6+4*j] = 0x03000042u | control<<16;
        assert(rs8_ps20_stream(&info, state.inst, words, n, 1));
        unsigned cost = control == 2 ? 6 : cube ? 4 : control ? 3 : 1;
        assert(info.slots == 33*cost + 3 && info.count == 35);
    }
    puts("RS-GPU ps_2_b: r31, 512 slots, page copies, masks and texture budgets OK");
}
