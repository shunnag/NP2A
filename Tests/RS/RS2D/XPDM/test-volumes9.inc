// Exercise the D3D9 volume BLT at all byte alignments. The runtime
// sends the first level and the driver must derive the smaller boxes.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static void test_volumes9(void)
{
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
}
