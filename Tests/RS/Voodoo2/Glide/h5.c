/* Independent checks of the byte multipliers and the two signed inputs
 * of the Napalm combiner. Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include "voodoo2/glide_h5.h"

static int operand(unsigned mode, int value)
{
    const int converted[] = {0, value, 255-value, -value, value-128};
    return converted[mode];
}

static unsigned reference(int sum, unsigned factor, int addend, unsigned shift, int invert)
{
    int value = ((int)floor(sum*((factor+1)/256.0)) + addend) * (1 << shift);
    value = value > 255 ? 255 : value < 0 ? 0 : value;
    return (unsigned)(invert ? 255 - value : value);
}

static void check_words(void)
{
    const RS8H5Inputs s = {0x48bc4321,0x8081fe7e,0x7f0281d0,0x38628c3f,19,37,213};
    const unsigned input[] = {0,~0u,0x48bc4321,0x48484848,0x8081fe7e,0x80808080,0x38628c3f,
                              0x38383838,0x13131313,0x7f0281d0,0x7f7f7f7f,0x25252525,0xd5d5d5d5,0x38628c3f};
    for (unsigned i = 0; i < 14; ++i) assert(rs8_h5_source(i,s) == input[i]);
    RS8H5Inputs dark = s;
    dark.texel = 0x7fffffff;
    assert(rs8_h5_source(RS8_H5_LIGHT,dark) == dark.iterated);
    unsigned total = 0;
    for (unsigned n = 0; n < 14; ++n) for (unsigned m = 0; m < 14; ++m)
    for (unsigned ma = 0; ma < 5; ++ma) for (unsigned mb = 0; mb < 5; ++mb)
    for (unsigned flags = 0; flags < 24; ++flags) {
        unsigned c = (n+mb+flags)%14, d = (m+ma+flags)%14;
        unsigned ci = flags&1, di = (flags>>1)&1, invert = (flags>>2)&1, shift = flags>>3;
        unsigned rgb = rs8_h5_channel_word(n,ma,m,mb,c,ci,d,di,shift,invert);
        unsigned alpha = rs8_h5_channel_word(m,mb,n,ma,d,di,c,ci,shift,!invert);
        unsigned actual = rs8_h5_stage(rgb, alpha, s), expect = 0;
        for (unsigned i = 0; i < 4; ++i) {
            unsigned bit = i*8;
            int sum = operand(ma, (input[n] >> bit)&255) + operand(mb, (input[m] >> bit)&255);
            unsigned x = ((input[c] >> bit)&255) ^ (ci ? 255 : 0);
            unsigned y = ((input[d] >> bit)&255) ^ (di ? 255 : 0);
            unsigned v = i == 3 ? reference(sum,y,x,shift,!invert) : reference(sum,x,y,shift,invert);
            expect |= v << bit;
        }
        assert(actual == expect);
        ++total;
    }
    printf("H5 combiner: %u ARGB words with independent RGB and alpha, inversion and 1x/2x/4x OK\n", total);
}

static void check_transport(void)
{
    RS8H5State state = {.stage = {{0,0,0x7fc12345}, {0,0,0x80000000}, {0,0,0xffffffff}},
                        .key = {16 | RS8_H5_TEX, 0x123456, 0xffffff}}, copy;
    unsigned words[8][4];
    rs8_h5_encode(&state, words);
    assert(rs8_h5_decode(&copy, RS8_H5_FACTOR, words));
    for (unsigned j = 0; j < 3; ++j) {
        assert(state.key[j] == copy.key[j]);
        for (unsigned i = 0; i < 3; ++i) assert(state.stage[j][i] == copy.stage[j][i]);
    }
    assert(!rs8_h5_decode(&copy, 0, words));
    for (unsigned i = 0; i < 32; ++i) {
        unsigned *p = &words[i/4][i%4];
        assert(*p >> 16 == RS8_H5_DATA >> 16);
        *p ^= 0x10000;
        assert(!rs8_h5_decode(&copy, RS8_H5_FACTOR, words));
        *p ^= 0x10000;
    }
    unsigned bad[] = {14, 15<<4, 14<<8, 15<<12, 5<<16, 7<<19, 3<<24, 1<<27, 1u<<31};
    for (unsigned j = 0; j < 3; ++j) for (unsigned i = 0; i < 2; ++i) {
        for (unsigned k = 0; k < sizeof bad/sizeof *bad; ++k) {
            state.stage[j][i] = bad[k];
            rs8_h5_encode(&state, words);
            assert(!rs8_h5_decode(&copy, RS8_H5_FACTOR, words));
        }
        state.stage[j][i] = 0;
    }
    for (unsigned i = 0; i < 3; ++i) {
        state.key[i] ^= 1u<<24;
        rs8_h5_encode(&state, words);
        assert(!rs8_h5_decode(&copy, RS8_H5_FACTOR, words));
        state.key[i] ^= 1u<<24;
    }
}

int main(void)
{
    check_transport();
    unsigned count = 0;
    // Every signed sum from -510 through +510 and every multiplier,
    // including negative fractional products that truncate downward.
    for (int sum = -510; sum <= 510; ++sum) for (unsigned k = 0; k < 256; ++k) {
        unsigned mode = sum < 0 ? 3 : 1, magnitude = (unsigned)(sum < 0 ? -sum : sum);
        for (unsigned i = 0; i < 6; ++i) {
            unsigned v = rs8_h5_channel_word(0,mode,0,mode,0,0,0,0,i/2,i%2);
            unsigned d = (sum < 0 ? 255 : 0);
            assert(rs8_h5_byte(v,magnitude/2,(magnitude+1)/2,k,d) == reference(sum,k,d,i/2,i%2));
            ++count;
        }
    }
    printf("H5 combiner: %u signed products, shifts, clamps and final inversion OK\n", count);
    check_words();
}
