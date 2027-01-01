// Neighbouring lanes take opposite paths, then take a finite difference
// of the value at the merge. A uniform decision for the quad gives zero.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static void ps_diverge20(void)
{
    enum { MOV=0x02000001, ADD=0x03000002, IF=0x01000028, ELSE=42, ENDIF=43,
           REP=0x01000026, ENDREP=39, BREAK=44, CALL=0x01000019, CALLNZ=0x0200001a,
           LABEL=0x0100001e, RET=28, I=0xf0e40000u, L=0xa0e41000u,
           T=0x800f001fu, R=0x80e4001fu, C=0xa0e40000u, OUT=0x800f0800u,
           X=0xb0000000u, U=0xb0e40000u, H=0xa0000000u, P=0xb0001000u,
           IFC=0x02010029u, BREAKC=0x0204002du, BREAKP=0x01000060u, DSX=0x0200005b };
    RS8PS20State s = {.base.model20 = 1};
    RS8PS2Controls c = {.count = {3}};
    RS8PS20Info info;
    RS8PSFace face = {0};
    RS8Color zero = {0}, w = {1,0,0,0};
    float z = 0.f;
    s.constants[0] = (RS8Color){.5f,.5f,.5f,.5f};
    s.constants[1] = (RS8Color){1,1,1,1};
    s.constants[3] = (RS8Color){.25f,.25f,.25f,.25f};
#define BEGIN_DYN 0x0200001f,0x80000000u,0xb00f0000u, MOV,T,C+2, 0x0301005e,0xb00f1000u,X,H
#define END_DYN DSX,T,R,MOV,OUT,R
    const unsigned cases[][52] = {
        {BEGIN_DYN, IFC,X,H, MOV,T,C+1, ELSE, MOV,T,C+2, ENDIF, END_DYN},
        {BEGIN_DYN, IF,P, MOV,T,C+1, ELSE, MOV,T,C+2, ENDIF, END_DYN},
        {BEGIN_DYN, REP,I, BREAKC,X,H, ADD,T,R,C+3, ENDREP, END_DYN},
        {BEGIN_DYN, REP,I, BREAKP,P|0x0d000000u, ADD,T,R,C+3, ENDREP, END_DYN},
        {BEGIN_DYN, REP,I, IF,P, ADD,T,R,C+3, ELSE, BREAK, ENDIF, ENDREP, END_DYN},
        {BEGIN_DYN, CALLNZ,L,P, END_DYN, RET, LABEL,L, MOV,T,C+1, RET},
        {BEGIN_DYN, IFC,X,H, IF,P, MOV,T,C+1, ELSE, MOV,T,C, ENDIF, ELSE, MOV,T,C+2, ENDIF, END_DYN},
        {BEGIN_DYN, IF,P, DSX,T,U, ENDIF, END_DYN},
        {BEGIN_DYN, REP,I, REP,I, BREAKP,P|0x0d000000u, ADD,T,R,C+3, BREAK, ENDREP, ENDREP, END_DYN},
        {BEGIN_DYN, IFC,X,H, CALL,L, ENDIF, END_DYN, RET, LABEL,L, CALLNZ,L+1,P, RET,
            LABEL,L+1, MOV,T,C+1, RET}
    };
    const float expected[] = {1,1,.75f,.75f,.75f,1,1,.5f,.75f,1};
#define DYN(p,n) rs8_ps20_parse(&info, s.inst, (p), (n), 3, &c)
    for (unsigned k = 0; k < sizeof cases / sizeof cases[0]; ++k) {
        unsigned len = 52;
        while (len && !cases[k][len-1]) --len;
        assert(!rs8_ps20_parse(&info, s.inst, cases[k], len, 2, &c));
        assert(DYN(cases[k],len) && info.dependent == RS8_PS2A_QUAD);
        s.helpers = info.dependent;
        s.base.program.count = info.count;
        for (unsigned phase = 0; phase < 4; ++phase) {
            float du = phase & 1 ? -.5f : .5f, dv = phase & 2 ? -.5f : .5f;
            RS8Color step = {du,0,0,dv};
            face.v[0].t[0] = (RS8Color){.5f-du*.5f,.5f-dv*.5f,0,1};
            face.v[1].t[0] = face.v[0].t[0] + (RS8Color){1,0,0,0};
            face.v[2].t[0] = face.v[0].t[0] + (RS8Color){0,1,0,0};
            RS8PS20Steps colors = {.phase=phase, .corner={du,dv}};
            RS8Color got = zero;
            assert(rs8_ps20_fragment(NULL,&s,&face,w,&got,zero,0,step,&z,colors));
            assert(got.x == expected[k] && got.y == (k == 7 ? 0 : expected[k]));
        }
    }
    const unsigned reject[][52] = {
        {BEGIN_DYN, IFC,X,H, DSX,T,R, ENDIF, END_DYN},
        {BEGIN_DYN, CALLNZ,L,P, END_DYN,RET, LABEL,L, DSX,T,R, RET},
        {BEGIN_DYN, IF,P, CALL,L, ENDIF, END_DYN,RET, LABEL,L, CALL,L+1,RET, LABEL,L+1, DSX,T,R, RET},
        {BEGIN_DYN, REP,I, DSX,T,R, BREAKC,X,H, ENDREP, END_DYN},
        {BEGIN_DYN, IFC,U,H, MOV,T,C, ENDIF, END_DYN},
        {BEGIN_DYN, IFC | 0x60000u,X,H, ENDIF, END_DYN},
        {BEGIN_DYN, IF,P|0xe40000u, ENDIF, END_DYN},
        {BEGIN_DYN, BREAKP,P, END_DYN},
        {BEGIN_DYN, REP,I, BREAKC,X,C, ENDREP, END_DYN},
        {BEGIN_DYN, IF,P, IF,P, ENDIF, END_DYN}
    };
    for (unsigned k = 0; k < sizeof reject / sizeof reject[0]; ++k)
        assert(!DYN(reject[k],52));
    const unsigned header[] = {BEGIN_DYN};
    for (unsigned depth = 24; depth <= 25; ++depth) {
        unsigned nested[160], n = sizeof header / 4;
        memcpy(nested, header, n*4);
        for (unsigned j = 0; j < depth; ++j) { nested[n++] = IF; nested[n++] = P; }
        nested[n++] = MOV; nested[n++] = T; nested[n++] = C;
        for (unsigned j = 0; j < depth; ++j) nested[n++] = ENDIF;
        nested[n++] = MOV; nested[n++] = OUT; nested[n++] = R;
        assert(DYN(nested,n) == (depth == 24));
    }
#undef DYN
#undef BEGIN_DYN
#undef END_DYN
    puts("RS-GPU ps_2_x: divergent lanes, calls, breaks, derivative restrictions and reconvergence OK");
}
