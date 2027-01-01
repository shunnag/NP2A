// Per-component predicates, branch targets and temporary registers.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static void vs2x_math(void)
{
    const unsigned pos = 0xc00f0000, vin = 0x90e40000, c = 0xa0e40000, q = 0xb00f1000;
    const unsigned r31 = 0x800f001f, t31 = 0x80e4001f, mov = 0x02000001;
    const unsigned end = 0x0000002b, alu = 0x13000001;
    RS8VS20 s = {0};
    s.c[0] = (RS8Vec){2,2,2,2};
    s.c[1] = (RS8Vec){9,7,6,8};
    s.c[2] = (RS8Vec){1,3,5,4};
    unsigned cases = 0;
#define VS2X(code) rs8_vs20_decode_mode(&s.program,code,sizeof(code)/sizeof(unsigned),1,1)
    // Compare <, =, > and a negative component against 2. Preserve
    // untouched bits of p0 across a second masked SETP.
    const unsigned result[] = {4,2,6,9,13,11};
    for (unsigned cmp = 1; cmp <= 6; ++cmp) for (unsigned mask = 1; mask < 16; ++mask)
    for (unsigned wr = 1; wr < 16; ++wr) for (unsigned inv = 0; inv < 2; ++inv)
    for (unsigned sw = 0; sw < 5; ++sw) {
        unsigned p = 0xb0001000 | ((sw == 4 ? 0xe4 : 85*sw) << 16) | inv*0x0d000000;
        unsigned words[] = {mov, r31, c+1,
            0x0302005e, q, c, c,
            0x0300005e + (cmp<<16), 0xb0001000+(mask<<16), vin, c,
            alu, 0x8000001f+(wr<<16), p, c+2, mov, pos, t31};
        assert(VS2X(words) && s.program.slots == 6);
        RS8Vec r[RS8_VS2X_END] = {[RS8_VS_V]={1,2,3,-1}};
        assert(rs8_vs20_run(&s, r));
        unsigned bits = (result[cmp-1] | (15 ^ mask)) ^ (inv ? 15 : 0);
        for (unsigned j = 0; j < 4; ++j) {
            unsigned bit = sw == 4 ? j : sw;
            bool use = ((bits >> bit) & 1) && ((wr >> j) & 1);
            assert(r[RS8_VS_POS][j] == s.c[use ? 2 : 1][j]);
        }
        ++cases;
    }
    assert(cases == 13500);
    // IF_GT, IF !p0.y, CALLNZ p0.z and BREAKP are evaluated again
    // for every vertex with the same predecoded instruction stream.
    unsigned branches[] = {
        0x0301005e,q,vin,c, mov,r31,c+1,
        0x02010029,0x90000000,0xa0000000,
            0x01000028,0xbd551000, mov,r31,c+2,42,mov,r31,c,end,
        42,
            0x0200001a,0xa0e41000,0xb0aa1000,
        end,mov,pos,t31,28,
        0x0100001e,0xa0e41000,
        0x01000026,0xf0e40000,
            0x01000060,0xb0ff1000,
            0x03000002,r31,t31,c,44,
        39,28
    };
    s.control.integers[0][0] = 255;
    assert(!rs8_vs20_decode(&s.program,branches,sizeof branches/4,1) && VS2X(branches));
    for (unsigned f = 0; f < 16; ++f) {
        RS8Vec r[RS8_VS2X_END] = {0};
        for (unsigned j = 0; j < 4; ++j) r[RS8_VS_V][j] = (f>>j & 1) ? 3.f : 2.f;
        assert(rs8_vs20_run(&s,r));
        RS8Vec want = f & 1 ? s.c[f&2 ? 0 : 2] : (f & 12) == 4 ? s.c[1]+s.c[0] : s.c[1];
        assert(!memcmp(r + RS8_VS_POS, &want, sizeof want));
    }
    // Break out of the inner LOOP only. Its aL must revert to the outer
    // value before the relative constant read. 1 + 3 + 5 = 9.
    unsigned loop[] = {
        mov,r31,c+3,0x0200001b,0xf0e40800,0xf0e40000,
        0x0200001b,0xf0e40800,0xf0e40001,
        0x0203002d,0x90000000,0xa0000000,mov,r31,c+1,29,
        0x04000002,r31,t31,c+0x2000,0xf0e40800,29,mov,pos,t31
    };
    s.control.integers[0][0]=3; s.control.integers[0][1]=4; s.control.integers[0][2]=1;
    s.control.integers[1][0]=4; s.control.integers[1][1]=15; s.control.integers[1][2]=1;
    s.c[4].x=1; s.c[5].x=3; s.c[6].x=5;
    RS8Vec r[RS8_VS2X_END] = {[RS8_VS_V]={2,0,0,0}};
    assert(VS2X(loop) && rs8_vs20_run(&s,r) && r[RS8_VS_POS].x == 9);
    r[RS8_VS_V].x=1;
    assert(rs8_vs20_run(&s,r) && r[RS8_VS_POS].x == 14);
    unsigned matrix[] = {mov,0x800f000b,c+1,mov,0x800f000c,c+2,
                         0x03000018,pos,vin,0x80e4000b};
    assert(VS2X(matrix) && rs8_vs20_run(&s,r));
    assert(r[RS8_VS_POS].x == 9 && r[RS8_VS_POS].y == 1);
    matrix[9] = t31;
    assert(!VS2X(matrix));
    unsigned deep[110] = {mov,pos,vin};
    for (unsigned n = 24; n <= 25; ++n) {
        unsigned count = 3;
        for (unsigned j=0;j<n;++j) {
            deep[count++] = 0x02050029;
            deep[count++] = 0x90000000;
            deep[count++] = 0xa0000000;
        }
        for (unsigned j=0;j<n;++j) deep[count++] = end;
        assert(rs8_vs20_decode_mode(&s.program,deep,count,1,1) == (n==24));
    }
    unsigned invalid[] = {mov,pos,vin,44};
    assert(!VS2X(invalid));
    unsigned bad[] = {mov,pos,vin,0x0307005e,q,vin,c};
    assert(!VS2X(bad));
    bad[3] = 0x0300005e;
    assert(!VS2X(bad));
    bad[3] = alu; bad[4] = r31; bad[5] = 0xb0e51000;
    assert(!VS2X(bad)); // arbitrary predicate swizzle
    bad[5] = 0xb0e41001;
    assert(!VS2X(bad)); // p1
    bad[5] = 0xb0e41000;
    assert(VS2X(bad) && !rs8_vs20_decode(&s.program,bad,7,1));
    bad[4] = r31+1;
    assert(!VS2X(bad)); // r32
    unsigned recursive[] = {mov,pos,vin,0x01000019,0xa0e41000,28,
                            0x0100001e,0xa0e41000,0x01000019,0xa0e41000,28};
    assert(VS2X(recursive) && !rs8_vs20_run(&s,r));
    unsigned many[] = {mov,pos,vin,0x01000026,0xf0e40000,0x01000026,0xf0e40000,39,39};
    s.control.integers[0][0] = 255;
    assert(VS2X(many) && !rs8_vs20_run(&s,r));
#undef VS2X
    puts("Direct3D 9: vs_2_x, 13500 predicates, nested branches, breaks and calls OK");
}
