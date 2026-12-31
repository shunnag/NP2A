// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Glide API selectors and dependencies are resolved before sampling.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "h5combine.h"

static unsigned pass(unsigned x)
{
    return h5_pack(x,1,0,0,0,1,0,0,0,0);
}

static void aliases(void)
{
    // ALOCAL/AOTHER refer to the alpha controls, B to the unmodified
    // local input. An explicit ZERO function cannot erase those taps.
    unsigned raw = h5_pack(H5_ITER,1,H5_CONST,0,H5_AOTHER,0,H5_B,0,0,0);
    unsigned flags = h5_channel(raw,1,RS8_H5_COLOR_A,RS8_H5_TEX_A);
    assert(flags == rs8_h5_channel_word(RS8_H5_RGB,1,RS8_H5_COLOR,0,
                                         RS8_H5_TEX_A,0,RS8_H5_COLOR,0,0,0));
    raw = h5_pack(0,0,H5_LOCAL,0,H5_B,1,H5_B,0,0,0);
    assert(h5_sources(h5_channel(raw,0,0,0)) == (1u << RS8_H5_TEX));
    raw = h5_pack(H5_ITER,3,H5_TMU,1,H5_FRAC,1,H5_B,1,2,1);
    GlideH5 h = {.channel={{0,pass(H5_LOCAL_A)}, {raw,0}, {pass(H5_TEXTURE),0}}};
    assert(h5_active(&h) && h5_valid(&h));
    assert(!h5_pack(18,0,0,0,0,0,0,0,0,0) && !h5_pack(0,5,0,0,0,0,0,0,0,0));
    assert(!h5_pack(0,0,0,0,0,0,0,0,3,0));
    unsigned invalid[] = {1, H5_ACTIVE | 18, H5_ACTIVE | (31<<15), H5_ACTIVE | (7<<23),
                          H5_ACTIVE | (5<<20), H5_ACTIVE | (3<<28)};
    for (unsigned i = 0; i < sizeof invalid / sizeof *invalid; ++i) {
        h.channel[1][1] = invalid[i];
        assert(!h5_valid(&h));
    }
}

static void sources(void)
{
    TexturePipe pipe;
    RS8H5State out;
    TexOp op[2] = {{.rgb=1, .alpha=1}, {.rgb=1, .alpha=1}};
    Combine rgb = {3,8,0,1,0}, a = {3,8,0,1,0};
    GlideH5 h = {.channel={{pass(H5_LOCAL),pass(H5_LOCAL_A)},
                            {pass(H5_OTHER),pass(H5_LOCAL_A)},
                            {pass(H5_TEXTURE),pass(H5_TEX_A)}}};
#define INPUTS(n,k) h5_prepare(&out,&pipe,&h,op,&rgb,&a,0x7f402010u,0,n,0x183048,k)
    // TMU0 forwards TMU1 RGB. Its own texture first becomes live when
    // alpha testing starts to consume its *local* alpha as well.
    assert(INPUTS(0,0) == (HAVE_INPUTS | USE_SECOND));
    assert(!out.stage[0][1] && !out.stage[1][1] && !pipe.factors);
    assert(INPUTS(1,0) == (HAVE_INPUTS | USE_BOTH));
    h.channel[1][1] = pass(H5_ITA);
    assert(INPUTS(1,0) == (HAVE_INPUTS | USE_SECOND | USE_ALPHA));
    // A raw constant in the upper stage is not a texture dependency.
    h.constant[1] = 0x90445566;
    h.channel[0][0] = pass(H5_TMU);
    assert(INPUTS(1,0) == (HAVE_INPUTS | USE_ALPHA));
    assert(out.stage[0][2] == h.constant[1] && !pipe.textures);
    h.channel[0][0] = h5_pack(H5_TMU,1,0,0,H5_FRAC,1,0,0,0,0);
    assert(INPUTS(0,0) == (HAVE_INPUTS | USE_SECOND));
    assert(pipe.factors == 2 && h5_fraction(&out,1) == 13);
    h.channel[1][0] = h5_pack(H5_ITER,1,H5_TMU,3,H5_DETAIL,0,H5_B,0,1,1);
    assert(INPUTS(0,0) == (HAVE_INPUTS | USE_IMAGE | USE_RGB));
    assert(pipe.factors == 1 && !out.stage[0][0]);
    h.channel[2][0] = h5_pack(H5_TEXTURE,0,H5_CONST,0,H5_ALOCAL,0,H5_B,0,0,0);
    assert(INPUTS(0,0) == HAVE_INPUTS);
    assert(INPUTS(0,KEY_ON) == (HAVE_INPUTS | USE_IMAGE | USE_RGB));
    assert(out.key[0] == (16 | RS8_H5_TEX) && out.key[1] == 0x183048 && out.key[2] == out.key[1]);
    h.channel[2][0] = h5_pack(H5_ITER,1,0,0,H5_ALOCAL,0,0,0,0,0);
    h.channel[2][1] = h5_pack(0,0,H5_ITA,0,0,1,0,0,0,0);
    assert(INPUTS(0,0) == (HAVE_INPUTS | USE_RGB | USE_ALPHA));
    h.channel[2][1] = 0;
    a.local = 2;
    assert(INPUTS(0,0) == (HAVE_INPUTS | USE_RGB | USE_DEPTH));
    h.channel[2][0] = 0;
    h.channel[1][0] = 0;
    op[0].inverse_rgb = 1;
    assert(INPUTS(0,0) == (HAVE_INPUTS | USE_IMAGE));
    assert(!pipe.factors);
    RS8H5Inputs s = {.texel=0x81112233};
    assert(rs8_h5_channel(out.stage[1][0],s,0) == 0xeeddcc);
    op[0].rgb = 7;
    op[0].rf = 5;
    op[0].inverse_rgb = 0;
    assert(INPUTS(0,0) == (HAVE_INPUTS | USE_BOTH));
    assert(pipe.factors == 3 && h5_fraction(&out,0) == 5);
#undef INPUTS
}

int main(void)
{
    aliases();
    sources();
    puts("Glide 3 COMBINE: aliases, legacy channels, keying and sparse TMU inputs OK");
}
