// Check uniform pixel control independently of vertex processing and
// Metal, including graph errors in statically untaken branches.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static void ps_flow20(ND2 *d)
{
    enum { MOV=0x02000001, ADD=0x03000002, IF=0x01000028, ELSE=42, ENDIF=43,
           REP=0x01000026, ENDREP=39, BREAK=44, CALL=0x01000019, CALLNZ=0x0200001a,
           LABEL=0x0100001e, RET=28, B=0xe0e40800u, I=0xf0e40000u, L=0xa0e41000u,
           T=0x800f001fu, R=0x80e4001fu, C=0xa0e40000u, OUT=0x800f0800u };
    RS8PS20State s = {.base.model20 = 1};
    RS8PS2Controls c = {0};
    RS8PS20Info info;
    RS8PSFace face = {0};
    RS8Color zero = {0}, w = {1,0,0,0}, got;
    float z = 0;
    s.constants[1] = (RS8Color){.125f,0,0,0};
    s.constants[2] = (RS8Color){0,.25f,0,0};
    s.constants[3] = (RS8Color){0,0,.5f,0};
    const unsigned code[] = {
        MOV,T,C, REP,I+15, CALL,L+2047, IF,B+15, BREAK, ENDIF, ENDREP,
        CALLNZ,L+1,B+14, MOV,OUT,R, RET,
        LABEL,L+2047, IF,B|0x0d000000u, ADD,T,R,C+1, ELSE, ADD,T,R,C+2, ENDIF, RET,
        LABEL,L+1, ADD,T,R,C+3, RET
    };
#define P2F(a, n) rs8_ps20_parse(&info, s.inst, (a), (n), 2, &c)
#define P2RUN() rs8_ps20_fragment(NULL, &s, &face, w, &got, zero, 0, zero, &z, (RS8PS20Steps){0})
    unsigned size = sizeof code / 4;
    assert(!rs8_ps20_stream(&info, s.inst, code, size, 2));
    assert(!rs8_ps20_parse(&info, NULL, code, size, 2, &c));
    for (unsigned k = 0; k < 32; ++k) {
        c.booleans = (k & 1) | ((k & 6) << 13);
        c.count[15] = k >> 3;
        assert(P2F(code, size) && info.slots == 28 && info.count == 18);
        s.base.program.count = info.count;
        got = zero;
        assert(P2RUN());
        unsigned steps = (k & 4) && k >> 3 ? 1 : k >> 3;
        assert(got.x == (k & 1 ? 0.f : steps * .125f));
        assert(got.y == (k & 1 ? steps * .25f : 0.f));
        assert(got.z == (k & 2 ? .5f : 0.f));
    }
    c.count[15] = 256;
    assert(!P2F(code, size));
    c.count[15] = 0;
    c.booleans = 0;
    for (unsigned i = 0; i < size; ++i) assert(!P2F(code, i));
    unsigned bad[256];
    for (unsigned j = 0; j < 8; ++j) {
        memcpy(bad, code, sizeof code);
        if (!j) bad[6] = L+2;
        if (j == 1) bad[8] = B+16;
        if (j == 2) bad[10] = ENDREP;
        if (j == 3) bad[11] = ENDIF;
        if (j == 4) bad[13] = L+2; // missing label, false callnz
        if (j == 5) bad[14] = I;
        if (j == 6) bad[19] = ENDIF;
        if (j == 7) bad[20] = L+1; // duplicate
        assert(!P2F(bad, size));
    }
    for (unsigned rep = 0; rep < 2; ++rep) for (unsigned over = 0; over < 2; ++over) {
        unsigned n = (rep ? 4 : 24) + over, len = 0;
        for (unsigned i = 0; i < n; ++i) {
            bad[len++] = rep ? REP : IF;
            bad[len++] = rep ? I : B;
        }
        bad[len++] = MOV; bad[len++] = T; bad[len++] = C;
        for (unsigned i = 0; i < n; ++i) bad[len++] = rep ? ENDREP : ENDIF;
        bad[len++] = MOV; bad[len++] = OUT; bad[len++] = R;
        assert(P2F(bad, len) == !over);
    }
    for (unsigned depth = 1; depth <= 5; ++depth) {
        const unsigned head[] = {MOV,T,C, CALL,L, MOV,OUT,R, RET};
        unsigned n = sizeof head / 4;
        memcpy(bad, head, sizeof head);
        for (unsigned i = 0; i < depth; ++i) {
            bad[n++] = LABEL; bad[n++] = L+i;
            if (i+1 < depth) { bad[n++] = CALL; bad[n++] = L+i+1; }
            else { bad[n++] = MOV; bad[n++] = T; bad[n++] = C+1; }
            bad[n++] = RET;
        }
        assert(P2F(bad,n) == (depth <= 4));
        bad[n-4] = CALL; bad[n-3] = L;
        bad[n-2] = RET;
        assert(!P2F(bad,n-1)); // direct and indirect recursion
    }
    // Nested limits apply across calls as well as inside a routine.
    for (unsigned rep = 0; rep < 2; ++rep) for (unsigned over = 0; over < 2; ++over) {
        unsigned n = (rep ? 4 : 24) - 1 + over, len = 0;
        for (unsigned i = 0; i < n; ++i) {
            bad[len++] = rep ? REP : IF;
            bad[len++] = rep ? I : B;
        }
        bad[len++] = CALL; bad[len++] = L;
        for (unsigned i = 0; i < n; ++i) bad[len++] = rep ? ENDREP : ENDIF;
        unsigned tail[] = {MOV,OUT,R, RET, LABEL,L, rep ? REP : IF, rep ? I : B,
                           MOV,T,C, rep ? ENDREP : ENDIF, RET};
        memcpy(bad+len, tail, sizeof tail);
        assert(P2F(bad,len+sizeof tail/4) == !over);
    }
    const unsigned work[] = {REP,I,REP,I, MOV,T,C+1, ENDREP,ENDREP, MOV,OUT,R};
    c.count[0] = 255;
    assert(P2F(work, sizeof work/4));
    s.base.program.count = info.count;
    assert(!P2RUN()); // stop even valid loops at the execution cap
    c.count[0] = 1;
    assert(P2F(work, sizeof work/4) && P2RUN() && got.x == .125f);
    // Deliver unaligned header and body separately. A legacy marker
    // cannot opt into control flow. Revalidate loop counts on the host.
    BYTE pages[4*ND2_PAGE] = {0};
    Machine *machine = d->context;
    machine->shader_pages = pages;
    RS8PS20Code page = {0};
    page.constants[1][0] = 0x3e000000; // 1/8
    RS8PS2FlowHeader h = {.program = {.words = size, .address = {0x6fff}}};
    RS8PSBinding bind = {.program = 0x4001};
    memcpy(pages + 0xfff, code, sizeof code);
    for (unsigned test = 0; test < 3; ++test) {
        h.constants.count[15] = test == 1 ? 256 : 3;
        page.size = test ? RS8_PS2F_BLOCK : RS8_PS2A_BLOCK;
        memcpy(page.code, &h, sizeof h);
        memcpy(machine->pages[0]+1, &page, sizeof page);
        memset(&s, 0, sizeof s);
        assert(rs8_ps20_open(d, &bind, &s) == (test == 2));
    }
    machine->shader_pages = NULL;
    memset(pages, 0xcc, sizeof pages);
    memset(machine->pages[0]+1, 0xcc, sizeof page);
    assert(P2RUN() && got.x == .375f && !got.y && !got.z);
#undef P2F
#undef P2RUN
    puts("RS-GPU ps_2_x: static paths, independent limits, missing labels and cycles OK");
}
