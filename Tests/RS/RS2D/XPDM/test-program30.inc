// Shader model 3 vertex declaration, control flow and guest transport.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static void vs30_math(void)
{
    enum { dcl=0x0200001f, mov=0x02000001, vin=0x90e40000, o=0xe00f0000,
           pos=0x80000000, tex=0x80000005, color=0x8000000a, al=0xf0e40800, integer=0xf0e40000 };
    RS8VS20 s = {0};
    RS8Vec r[RS8_VS30_END] = {[RS8_VS_V]={-2,.25f,0,1},[RS8_VS_V+1]={5,-3,2,1}};
#define VS30(code) rs8_vs20_decode_mode(&s.program,code,sizeof(code)/sizeof(unsigned),3,RS8_VS30_MODE)
    // vs_3_0 TEXLDL may only target a temporary register, even when
    // sampling a value that goes directly to the next stage.
    unsigned taps[] = {
        dcl,pos,o, dcl,tex,o+2, dcl,0x90000000,0xa00f0800,
        mov,o,vin, 0x0300005f,0x800f0000,vin+1,0xa0e40800,
        mov,o+2,0x80e40000
    };
    assert(VS30(taps));
    taps[13] = o+2;
    assert(!rs8_vs20_decode_mode(&s.program,taps,16,3,RS8_VS30_MODE));

    // Position need not be o0. Two distinct semantics occupy o11.
    unsigned packed[] = {
        dcl,color,0xe003000b, dcl,tex,0xe00c000b, dcl,pos,o+4,
        mov,o+4,vin, mov,0xe013000b,vin+0x0b000000, mov,0xe00c000b,vin+1+0x0c000000
    };
    assert(VS30(packed) && s.program.slots == 3);
    assert(rs8_vs20_run(&s,r));
    rs8_vs30_outputs(&s.program.output,r);
    assert(r[RS8_VS_POS].x == -2 && r[RS8_VS_COLOR].x == 1 && r[RS8_VS_COLOR].y == .25f);
    assert(r[RS8_VS_UV].z == -2 && r[RS8_VS_UV].w == -1);
    assert(!rs8_vs20_decode_mode(&s.program,packed,sizeof packed/4,3,1));
    packed[4] = color;
    assert(!VS30(packed)); // same semantic twice
    packed[4] = tex;
    packed[5] |= 0x10000;
    assert(!VS30(packed)); // overlapping declaration
    packed[5] = 0xe00c000c;
    assert(!VS30(packed)); // no o12
    packed[5] = 0xe00c000b;
    packed[10] = 0xc00f0000;
    assert(!VS30(packed)); // legacy oPos
    packed[10] = o+4;
    for (unsigned n = 0; n < sizeof packed/4; ++n) {
        int valid = rs8_vs20_decode_mode(&s.program,packed,n,3,RS8_VS30_MODE);
        assert(valid == (n == 12 || n == 15));
    }
    // Read v[aL] and write o[aL+1]. The range cannot wrap onto position.
    unsigned indexed[] = {
        dcl,pos,o, dcl,tex,o+1, dcl,tex+65536,o+2, mov,o,vin,
        0x0200001b,al,integer, 0x04000001,o+0x2001,al,vin+0x2000,al,29
    };
    s.control.integers[0][0] = 2;
    s.control.integers[0][2] = 1;
    assert(VS30(indexed) && rs8_vs20_run(&s,r));
    rs8_vs30_outputs(&s.program.output,r);
    assert(r[RS8_VS_UV].x == -2 && r[RS8_VS_UV+1].x == 5);
    s.control.integers[0][0] = 3;
    assert(!rs8_vs20_run(&s,r));
    s.control.integers[0][2] = UINT32_MAX;
    assert(!rs8_vs20_run(&s,r));
    indexed[16] = o+0x2000;
    assert(!VS30(indexed));
    indexed[16] = o+0x2001;
    indexed[17] = 0xb0000000;
    assert(!VS30(indexed));
    // a0 input indexing, SGN and SINCOS both use a single source in SM3.
    unsigned one[] = {
        dcl,pos,o+2, dcl,color,o, dcl,tex,o+1,
        mov,o+2,vin, 0x0200002e,0xb0010000,0x90ff0000,
        0x03000022,o,vin+0x2000,0xb0000000,
        0x02000025,0xe0030001,0x90aa0000
    };
    assert(VS30(one) && rs8_vs20_run(&s,r));
    rs8_vs30_outputs(&s.program.output,r);
    assert(r[RS8_VS_COLOR].x == 1 && r[RS8_VS_COLOR].y == -1);
    assert(r[RS8_VS_UV].x == 1 && r[RS8_VS_UV].y == 0);
    one[14] = 0x90550001; // a0.x = -3
    assert(VS30(one) && rs8_vs20_run(&s,r));
    assert(r[RS8_VS30_O].x == 0 && r[RS8_VS30_O].w == 0);
#undef VS30
}

static void vs30_draw(ND2 *d, RS8VSDraw *call)
{
    // Build exactly 512 slots with a final word on the fifth page.
    enum { al=0xf0e40800, c5=0xa0e42005 };
    unsigned words[RS8_VS30_WORDS] = {
        0x0200001f,0x80000000,0xe00f0000, 0x0200001f,0x8000000a,0xe00f0001,
        0x02000001,0xe00f0000,0x90e40000, 0x0200001b,al,0xf0e40000
    };
    const unsigned mad[] = {0x08000004,0xe01f2001,al,c5,al,c5,al,c5,al};
    unsigned n = 12;
    for (unsigned j=0; j<506; ++j) {
        memcpy(words+n,mad,sizeof mad);
        n += sizeof mad/4;
    }
    words[n++] = 29;
    assert(n > 4*RS8_VS20_PAGE && n < RS8_VS30_WORDS);
    Machine *m = d->context;
    m->vertex_pages = (BYTE *)words;
    RS8VSCode code = {.input={3},.size=RS8_VS30};
    RS8VS30Header header = {.base={.words=n,.address={0xa000,0xb000},.integers={{1}}},
                             .more={0xc000,0xd000,0xe000}};
    for (unsigned k=0; k<8; ++k) {
        RS8VS30Header h = header;
        if (k < 2) h.base.address[k] = 0xf000;
        else if (k < 5) h.more[k-2] = 0xf000;
        if (k == 5) h.base.words = RS8_VS30_WORDS+1;
        if (k == 6) ++h.base.words; // append a NOP in excess of the slot budget
        memcpy(code.code,&h,sizeof h);
        memcpy((BYTE *)m->pages+0xdff,&code,sizeof code);
        assert(vs_issue(d,call) == (k == 7 ? ND2_OK : ND2_INVALID));
        for (unsigned y=0; y<8; ++y) for (unsigned x=0; x<8; ++x) {
            unsigned address = y*ND2_GPU_PITCH+x;
            bool inside = x && y && x<7 && y<7;
            assert(d->gpu[address] == (inside ? k == 7 ? 0x07e0 : 0xf800 : 31));
            assert(d->gpu[ND2_GPU_WORDS+address] == (inside ? 16384 : 0));
        }
    }
    m->vertex_pages = NULL;
    // Read a constant coordinate from c10, then select a mip, a cube
    // face or a slice. Use all four vertex samplers independently of s0.
    const unsigned program[] = {
        0x0200001f,0x80000000,0xe00f0009,
        0x0200001f,0x8000000a,0xe00f0007,
        0x0200001f,0x90000000,0xa00f0800,
        0x02000001,0xe00f0009,0x90e40000,
        0x0300005f,0x800f001f,0xa0e4000a,0xa0e40800,
        0x02000001,0xe00f0007,0x80e4001f
    };
    unsigned data[sizeof program/4];
    const unsigned addr = XPDM_BYTES-1024;
    unsigned pixels[] = {0xffff0000,0xff00ff00,0xff0000ff,0xffffffff,0xff00ffff,0xffff00ff};
    memcpy((BYTE *)d->pixels + addr, pixels, sizeof pixels);
    for (unsigned i=0; i<4; ++i) for (unsigned k=0; k<10; ++k) {
        memcpy(data,program,sizeof data);
        unsigned type = k==8 ? 3 : k==9 ? 4 : 2;
        data[7] = 0x80000000u | (type<<27);
        data[8] += i;
        data[15] += i;
        RS8VS30Header h = {.base={.words=sizeof data/4,.address={0x6005}}};
        h.maps[i] = 0x7001;
        h.stages[i] = (RS8Stage){.u=3,.v=3,.mag=1,.min=1,.mip=2};
        RS8Vec uv = {.1f,.1f,.75f,k==1 ? 1.f : -1.f};
        RS8Image img = {.width=2,.height=1,.levels=2,.format=RS8_8888,
                        .offset={addr,addr+8},.pitch={8,4}};
        if (k==2) rs8_set_levels(h.stages+i,0x40000000u,0);
        if (k==3) rs8_set_levels(h.stages+i,0,1);
        if (k==4) data[15] ^= 0x220000; // BGRA swizzle of red
        if (k==5) data[15] ^= 1;        // undeclared sampler
        if (k==6) ++img.offset[1];
        if (k==7) h.stages[i].min=3;    // no derivatives in a vertex shader
        if (k==8) {
            RS8Image faces[6];
            for (unsigned j=0; j<6; ++j)
                faces[j] = (RS8Image){1,1,RS8_8888,1,.offset={addr+4*j},.pitch={4}};
            memcpy(m->shader_pages+0x1001,faces,sizeof faces);
        } else if (k==9) {
            RS8Volume v = {.image={1,1,RS8_8888,1,.offset={addr},.pitch={4}},.depth=2,.address_w=3};
            memcpy(m->shader_pages+0x1001,&v,sizeof v);
        } else memcpy(m->shader_pages+0x1001,&img,sizeof img);
        memcpy(m->shader_pages+5,data,sizeof data);
        memcpy(m->shader_pages+0x2f01+10*16,&uv,sizeof uv);
        memcpy(code.code,&h,sizeof h);
        memcpy((BYTE *)m->pages+0xdff,&code,sizeof code);
        assert(vs_issue(d,call) == (k>=5 && k<8 ? ND2_INVALID : ND2_OK));
        unsigned expected = k==0 ? 0xf800 : k==8 ? 0x07ff : k==9 ? 0x07e0 : 0x001f;
        assert(d->gpu[3*ND2_GPU_PITCH+3] == expected);
    }
    puts("RS-GPU vs_3_0: packed outputs, indexing, modifiers, five pages and 512 slots OK");
    puts("RS-GPU vs_3_0: four vertex samplers, LOD, bias, cube, volume and swizzle OK");
}
