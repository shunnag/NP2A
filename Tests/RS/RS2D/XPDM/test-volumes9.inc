// Exercise the D3D9 volume BLT at all byte alignments. The runtime
// sends the first level and the driver must derive the smaller boxes.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static void test_volume_rows9(void)
{
    RS8Image image = {.width=8,.height=8,.levels=1,.format=RS8_DXT1,.offset={FB_SIZE},.pitch={16}};
    const DWORD x = 4 | (4 << 16), y = 8 | (8 << 16);
    assert(volume_lock_offset9(&image,16,32,x,4,y,8) == FB_SIZE+152);
    assert(!volume_lock_offset9(&image,16,32,x+1,4,y,8));
    assert(!volume_lock_offset9(&image,16,32,x,4,y,6));
    assert(!volume_lock_offset9(&image,16,32,x,4,y+(9<<16),8));
    assert(!volume_lock_offset9(&image,16,32,x,4,y-(4<<16),8));
    assert(!volume_lock_offset9(&image,16,128,x,4,y,8));
    image.format = RS8_L16;
    assert(volume_lock_offset9(&image,16,128,x,4,y,8) == FB_SIZE+584);
    assert(volume_lock_offset9(&image,16,128,1,3,5|(1<<16),8) == FB_SIZE+50);
    image.width = image.height = 2;
    image.format = RS8_DXT5;
    image.offset[0] = VRAM-64;
    assert(volume_lock_offset9(&image,4,16,3<<16,0,2|(4<<16),2) == VRAM-16);
    image.offset[0] += 4;
    assert(!volume_lock_offset9(&image,4,16,3<<16,0,2|(4<<16),2));
    // Untyped system DXT surfaces can be wider than the maximum volume,
    // and the reported byte width stops halving at one whole block.
    for (unsigned block = 8; block <= 16; block *= 2) {
        Staging9 from = {.depth=128,.volume_layout=1|8|16};
        RS8Image *raw = &from.image;
        raw->width = block * 32;
        raw->height = 32;
        unsigned base = 0x10000;
        for (unsigned i = 0; i < 8; ++i) {
            unsigned blocks = i < 5 ? 32 >> i : 1;
            unsigned bytes = block * blocks;
            assert(rs8_append_level(raw, base, bytes));
            from.volume_layout &= volume_layout9(raw,i,bytes,blocks,bytes);
            base += bytes * blocks * (128 >> i);
        }
        assert(from.volume_layout == block);
        assert(!volume_layout9(raw,1,32*block,16,32*block));
        assert(!volume_layout9(raw,0,32*block,31,32*block));
        RS8Image im;
        unsigned fmt = block == 8 ? RS8_DXT1 : RS8_DXT5;
        assert(volume_source9(&im,&from,fmt) && im.width == 128 && im.height == 128 && im.levels == 8);
        assert(im.pitch[0] == 32*block && im.pitch[7] == block && im.offset[7] == base-block);
        assert(!volume_source9(&im,&from,block == 8 ? RS8_DXT5 : RS8_DXT1));
        assert(!volume_source9(&im,&from,RS8_L8));
        raw->offset[7] = 0x7fff0000-block+4;
        assert(!volume_source9(&im,&from,fmt));
    }
}

static void test_volume_formats9(Frame *f)
{
    test_volume_rows9();
    enum { IN = 0x360000, OUT = FB_SIZE + 4096 };
    const DWORD full[] = {0x1003f,11,10, 0,0,0, 0,0,8,8,0,16, 0};
    const DWORD box[] = {0x1003f,11,10, 4,4,12, 4,4,8,8,12,14, 0};
    unsigned formats = 0;
    for (unsigned fmt = 0; fmt < RS8_SNORM_END; ++fmt) {
        int legacy = fmt == RS8_8888 || fmt == RS8_X8888;
        assert(rs8_volume_format(fmt, 0) == legacy);
        if (!rs8_volume_format(fmt, RS8_VOLUME_ALL)) continue;
        if (rs8_signed_uv(fmt)) {
            assert(!rs8_volume_format(fmt, RS8_VOLUME_EXTENDED));
            assert(!rs8_volume_format(fmt, RS8_VOLUME_SIGNED));
            assert(!rs8_matches_image(2, fmt));
        }
        ++formats;
        DWORD local = 0;
        memset(f,0,sizeof *f);
        f->dd_local = &local;
        f->ps20 = f->address_modes = f->volume = TRUE;
        unsigned block = fmt == RS8_DXT1 ? 8 : fmt >= RS8_DXT2 && fmt <= RS8_DXT5 ? 16 : 0;
        unsigned step = block ? block : rs8_pixel_bytes(fmt);
        RS8Image src = {.width=8,.height=8,.levels=5,.format=fmt};
        unsigned end = IN;
        for (unsigned i = 0; i < 5; ++i) {
            unsigned n = i < 3 ? 8 >> i : 1, units = block ? (n+3)/4 : n;
            src.offset[i] = end;
            src.pitch[i] = units * step + 16;
            end += src.pitch[i] * units * (16 >> i);
        }
        assert(rs8_volume_valid(&src,16,IN,end) && !rs8_volume_valid(&src,16,IN,end-1));
        RS8Image bad = src;
        bad.pitch[3] = step-1;
        assert(!rs8_volume_valid(&bad,16,IN,end));
        bad = src;
        if (step > 1) {
            ++bad.offset[1];
            assert(!rs8_volume_valid(&bad,16,IN,end));
        }
        assert(stage_image9(&local,10,&src));
        (*staged9(&local,10))->depth = 16;
        RS8Image *dest = replace8(f,11);
        unsigned pitch = !block && step > 8 ? 8*step : 64;
        *dest = (RS8Image){.width=8,.height=8,.format=fmt,.levels=1,.offset={OUT},.pitch={pitch}};
        unsigned slot = dest - f->images;
        f->volume_depth[slot] = 16;
        f->volume_count = 1;
        RS8Image layout = *dest;
        unsigned bytes = volume_storage9(&layout,16);
        unsigned tail = step < 4 ? 4 : step;
        assert(bytes && layout.levels == 5 && layout.offset[4] == OUT + bytes - tail);
        if (block) assert(bytes == 64*2*16 + step*(8+4+2+1));
        f->mip_bytes[slot] = bytes;
        transfers9 = 0;
        if (!legacy) assert(!block_send8(f,full,sizeof full,0) && !transfers9 && dest->levels == 1);
        f->volume_formats = RS8_VOLUME_EXTENDED;
        if (rs8_signed_uv(fmt)) {
            assert(!block_send8(f,full,sizeof full,0) && !transfers9 && dest->levels == 1);
            f->volume_formats |= RS8_VOLUME_SIGNED;
        }
        assert(block_send8(f,full,sizeof full,1) && transfers9 == 5 && dest->levels == 5);
        assert(copies9[0].rows == (block ? 2 : 8) && copies9[0].slices == 16);
        assert(copies9[0].out_slice == pitch * (block ? 2 : 8));
        assert(copies9[4].bytes == step && copies9[4].destination == OUT + bytes - tail);
        assert(block_send8(f,box,sizeof box,3) && transfers9 == 5);
        unsigned start = block ? 1 : 4;
        assert(copies9[0].source == IN + 12*copies9[0].in_slice + start*(src.pitch[0]+step));
        assert(copies9[0].destination == OUT + 12*copies9[0].out_slice + start*(pitch+step));
        assert(copies9[0].bytes == start*step && copies9[0].rows == start && copies9[0].slices == 2);
        assert(copies9[3].source == src.offset[3] + src.pitch[3] && copies9[3].slices == 1);
        if (block) {
            assert(copies9[1].source == src.offset[1] + 6*src.pitch[1]);
            Staging9 *entry = *staged9(&local,10);
            RS8Image *raw = &entry->image;
            raw->format = 0;
            raw->width = 2*block;
            raw->height = 2;
            entry->volume_layout = 1|8|16;
            for (unsigned i = 0; i < 5; ++i) {
                raw->pitch[i] = i ? block : block*2;
                entry->volume_layout &= volume_layout9(raw,i,raw->pitch[i],i ? 1 : 2,raw->pitch[i]);
            }
            assert(entry->volume_layout == block);
            assert(block_send8(f,box,sizeof box,2) && transfers9 == 5);
            assert(copies9[0].source == IN + 12*4*block + 3*block && copies9[0].in_slice == 4*block);
            assert(copies9[2].rows == 1 && copies9[2].bytes == block && raw->width == 2*block);
            DWORD shifted[sizeof box/sizeof *box];
            memcpy(shifted,box,sizeof box);
            shifted[3] = 1;
            transfers9 = 0;
            assert(!block_send8(f,shifted,sizeof shifted,0) && !transfers9);
        }
        forget8(f,11,OUT);
        release_staging9(&local);
    }
    assert(formats == 39 && !staged_count9);
    puts("Direct3D 9 volume formats: 39 padded chains, partial uploads and legacy capability OK");
}

// Dirty the last column, row and slice of an odd-sized 3D texture.
// Every lower level has the same dirty corner even if a side is one.
static void test_odd_volumes9(Frame *f)
{
    enum { IN = 0x360000, OUT = FB_SIZE + 4096 };
    const DWORD full[] = {0x1003f,11,10, 0,0,0, 0,0,11,7,0,19, 0};
    const DWORD edge[] = {0x1003f,11,10, 10,6,18, 10,6,11,7,18,19, 0};
    const unsigned width[] = {11,5,2,1,1}, height[] = {7,3,1,1,1}, depth[] = {19,9,4,2,1};
    DWORD local = 0;
    memset(f,0,sizeof *f);
    f->dd_local = &local;
    f->ps20 = f->address_modes = f->volume = TRUE;
    RS8Image src = {.width=11,.height=7,.levels=5,.format=RS8_8888};
    unsigned end = IN;
    for (unsigned i = 0; i < 5; ++i) {
        src.offset[i] = end;
        src.pitch[i] = width[i]*4 + 12;
        end += src.pitch[i]*height[i]*depth[i];
    }
    assert(rs8_volume_valid(&src,19,IN,end) && !rs8_volume_valid(&src,19,IN,end-1));
    assert(!rs8_volume_valid(&src,0,IN,end) && !rs8_volume_valid(&src,129,IN,VRAM));
    assert(stage_image9(&local,10,&src));
    (*staged9(&local,10))->depth = 19;
    RS8Image *dst = replace8(f,11);
    *dst = (RS8Image){11,7,RS8_8888,1,.offset={OUT},.pitch={48}};
    unsigned slot = dst - f->images;
    f->volume_depth[slot] = 19;
    f->volume_count = 1;
    RS8Image layout = *dst;
    f->mip_bytes[slot] = volume_storage9(&layout,19);
    assert(f->mip_bytes[slot] == 48*7*19 + 20*3*9 + 8*4 + 4*2 + 4);
    transfers9 = 0;
    assert(!block_send8(f,edge,sizeof edge,1) && !transfers9 && dst->levels == 1);
    assert(block_send8(f,full,sizeof full,2) && transfers9 == 5 && dst->levels == 5);
    for (unsigned i = 0; i < 5; ++i) {
        assert(copies9[i].bytes == 4*width[i] && copies9[i].rows == height[i]);
        assert(copies9[i].slices == depth[i] && copies9[i].out_slice == height[i]*dst->pitch[i]);
    }
    assert(block_send8(f,edge,sizeof edge,3) && transfers9 == 5);
    for (unsigned i = 0; i < 5; ++i) {
        unsigned last = height[i]*depth[i] - 1, x = (width[i]-1)*4;
        assert(copies9[i].source == src.offset[i] + last*src.pitch[i] + x);
        assert(copies9[i].destination == dst->offset[i] + last*dst->pitch[i] + x);
        assert(copies9[i].bytes == 4 && copies9[i].rows == 1 && copies9[i].slices == 1);
    }
    // A smaller destination starts at a matching level. Do not let
    // rounding down hide an invalid top-level destination.
    forget8(f,11,OUT);
    dst = replace8(f,11);
    *dst = (RS8Image){5,3,RS8_8888,1,.offset={OUT},.pitch={32}};
    f->volume_depth[dst - f->images] = 9;
    f->volume_count = 1;
    assert(block_send8(f,edge,sizeof edge,0) && transfers9 == 1);
    assert(copies9[0].destination == OUT + 32*(3*9-1) + 16);
    transfers9 = 0;
    for (unsigned axis = 3; axis <= 5; ++axis) {
        DWORD bad[sizeof full / sizeof *full];
        memcpy(bad,full,sizeof full);
        bad[axis] = 1;
        assert(!block_send8(f,bad,sizeof bad,0) && !transfers9);
    }
    forget8(f,11,OUT);
    release_staging9(&local);

    // A 12x20x9 DXT volume reports 3x5 blocks then 2x3, 1x2,
    // 1x1 and 1x1. Do not halve the byte pitch to infer the next row.
    for (unsigned block = 8; block <= 16; block *= 2) {
        Staging9 from = {.depth=9,.volume_layout=1|8|16};
        RS8Image *raw = &from.image;
        raw->width = block * 3;
        raw->height = 5;
        const unsigned cols[] = {3,2,1,1,1}, rows[] = {5,3,2,1,1};
        for (unsigned i = 0; i < 5; ++i) {
            unsigned bytes = cols[i]*block;
            assert(rs8_append_level(raw,IN+4096*i,bytes));
            from.volume_layout &= volume_layout9(raw,i,bytes,rows[i],bytes);
        }
        assert(from.volume_layout == block);
        assert(!(volume_layout9(raw,1,block,2,block) & block));
        RS8Image decoded;
        assert(volume_source9(&decoded,&from,block == 8 ? RS8_DXT1 : RS8_DXT5));
        assert(decoded.width == 12 && decoded.height == 20 && decoded.levels == 5);
    }
}

static void test_volume_filters9(void)
{
    static Frame f;
    PixelFunction8 shader = {.ps14=TRUE};
    for (unsigned flags = 0; flags < 4; ++flags) {
        memset(&f,0,sizeof f);
        f.volume_anisotropy = flags & 1;
        f.active_ps = flags & 2 ? &shader : NULL;
        f.pixel.cubes = rs8_volume_bit(0) | rs8_volume_bit(5) | rs8_volume_bit(15) | 2;
        f.packet.style.stage.min = 18;
        f.second.layer.stage.min = 10;
        f.third.layer.stage.min = 6;
        f.high.extra[1].layer.stage.min = 8;
        shader.full.upper.extra[1].layer.stage.min = 12;
        unsigned saved[RS8_PS14_SAMPLERS];
        volume_stages9(&f,saved,FALSE);
        assert(f.packet.style.stage.min == (f.volume_anisotropy ? 18u : 2u));
        assert(f.second.layer.stage.min == 10 && f.third.layer.stage.min == 6);
        assert(f.high.extra[1].layer.stage.min == (f.volume_anisotropy || f.active_ps ? 8u : 2u));
        assert(shader.full.upper.extra[1].layer.stage.min == (f.volume_anisotropy || !f.active_ps ? 12u : 2u));
        volume_stages9(&f,saved,TRUE);
        assert(f.packet.style.stage.min == 18 && f.high.extra[1].layer.stage.min == 8 &&
               shader.full.upper.extra[1].layer.stage.min == 12);
        RS8Stage s = {.min=18};
        volume_min9(&f,15,&s);
        assert(s.min == (f.volume_anisotropy ? 18u : 2u));
        s.min = 1;
        volume_min9(&f,15,&s);
        assert(s.min == 1);
    }
}

static void test_volumes9(void)
{
    test_volume_filters9();
    static Frame f;
    enum { IN = 0x360000, OUT = FB_SIZE + 4096 };
    DWORD local = 0, other = 0;
    const DWORD full[] = {0x1003f,11,10, 0,0,0, 0,0,8,4,0,16, 0};
    const DWORD box[] = {0x1003f,11,10, 4,1,8, 4,1,5,3,8,10, 0};
    RS8Image source = {.width=8,.height=4,.levels=5,
        .offset={IN,IN+4096,IN+4500,IN+4900,IN+5000},.pitch={36,20,12,4,4}};
    for (unsigned a = 0; a < 4; ++a) {
        memset(&f,0,sizeof f);
        f.dd_local = &local;
        f.ps20 = f.address_modes = TRUE;
        assert(stage_image9(&local,10,&source));
        Staging9 *entry = *staged9(&local,10);
        entry->depth = 16;
        assert(!staged_mips9(&local,8,4,RS8_8888));
        RS8Image *dest = replace8(&f,11);
        *dest = (RS8Image){.width=8,.height=4,.format=RS8_8888,.levels=1,.offset={OUT},.pitch={48}};
        unsigned slot = dest - f.images;
        f.volume_depth[slot] = 16;
        f.volume_count = 1;
        RS8Image layout = *dest;
        unsigned bytes = volume_storage9(&layout,16);
        assert(bytes == 48*4*16 + 16*2*8 + 8*4 + 4*2 + 4 && layout.levels == 5);
        f.mip_bytes[slot] = bytes;
        transfers9 = 0;
#define VBLT9(v) block_send8(&f, v, sizeof(v), a)
        assert(!VBLT9(full));
        f.volume = TRUE;
        for (unsigned i = 0; i < sizeof full; ++i) assert(!block_send8(&f,full,i,a));
        f.dd_local = &other;
        assert(!VBLT9(full));
        f.dd_local = &local;
        assert(!VBLT9(box) && !transfers9 && dest->levels == 1);
        --f.mip_bytes[slot];
        assert(!VBLT9(full) && !transfers9);
        ++f.mip_bytes[slot];
        fail_upload9 = TRUE;
        assert(!VBLT9(full) && dest->levels == 1);
        fail_upload9 = FALSE;
        assert(VBLT9(full) && dest->levels == 5 && transfers9 == 5);
        assert(copies9[0].in_slice == 144 && copies9[0].out_slice == 192 && copies9[0].slices == 16);
        assert(copies9[3].slices == 2 && copies9[4].slices == 1 && copies9[4].destination == OUT+bytes-4);
        assert(VBLT9(box) && transfers9 == 5);
        assert(copies9[0].source == IN+8*144+36+16 && copies9[0].destination == OUT+8*192+48+16);
        assert(copies9[0].rows == 2 && copies9[0].bytes == 4 && copies9[0].slices == 2);
        assert(copies9[1].source == IN+4096+4*40+8 && copies9[1].rows == 2 && copies9[1].slices == 1);
        assert(copies9[3].source == IN+4900+4 && copies9[3].slices == 1);
        transfers9 = 0;
        for (unsigned i = 1; i < sizeof full / 4; ++i) {
            DWORD bad[sizeof full / 4];
            memcpy(bad,full,sizeof full);
            bad[i] = ~0u;
            assert(!VBLT9(bad) && !transfers9);
        }
        entry->image.offset[4] = 0x7ffefffe;
        assert(!VBLT9(full) && !transfers9);
        entry->image = source;
        entry->image.format = RS8_X8888;
        assert(!VBLT9(full) && !transfers9);
        entry->image = source;
        const DWORD flat[] = {0x10026,11,10,0,0,0,0,8,4,0};
        assert(!VBLT9(flat) && !transfers9);
        // A single image may be bound at both ends of the sampler bank.
        const DWORD state[] = {0x10027,0,2,0, 0x30019,25<<16,2,(25<<16)|15,4,(15<<16)|15,0xf0e0c0a0,
                               0x10027,1,2,0, 0x10027,3,2,0};
        assert(VBLT9(state));
        assert(pixel_map8(&f,slot,0) == address8(&f.volume_map[0]));
        assert(pixel_map8(&f,slot,15) == address8(&f.volume_map[15]));
        assert(f.pixel.cubes == 0x80010000u && f.volume_map[0].address_w == 2);
        assert(f.volume_map[15].address_w == 4 && f.volume_map[15].border == 0xf0e0c0a0);
        const DWORD invalid_w[] = {0x10019,(25<<16)|15,6};
        assert(!VBLT9(invalid_w) && f.address_w[15] == 4);
        free_blocks8(&f);
        forget8(&f,11,OUT+8);
        assert(f.volume_count == 1 && f.volume_depth[slot] == 16);
        forget8(&f,11,OUT);
        assert(!f.volume_count && !f.volume_depth[slot] && !VBLT9(full));
        assert(replace8(&f,11) == dest && !f.mip_bytes[slot]);
        assert(stage_image9(&local,10,&source) && !entry->depth);
        release_staging9(&local);
        assert(!staged_count9);
#undef VBLT9
    }
    puts("Direct3D 9 volume uploads, 1x1xN tails, W state blocks and partial slices OK");
    test_volume_formats9(&f);
    test_odd_volumes9(&f);
}
