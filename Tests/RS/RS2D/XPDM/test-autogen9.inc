// XPDM receives GENERATEMIPSUBLEVELS before TEXBLT for an explicit
// GenerateMipSubLevels on managed textures, and after it for the
// first automatic use. Exercise both orders with unaligned packets.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static void test_generate9(void)
{
    static Frame f;
    enum { IN = 0x350000, OUT = FB_SIZE + 8192 };
    DWORD local = 0;
    RS8Image input = {.width=8, .height=8, .levels=4,
                      .offset={IN,IN+512,IN+640,IN+728}, .pitch={36,20,8,4}};
    assert(stage_image9(&local, 10, &input));
    for (unsigned a = 0; a < 4; ++a) {
        memset(&f, 0, sizeof f);
        f.dd_local = &local;
        RS8Image *tex = replace8(&f, 11);
        *tex = (RS8Image){.width=8, .height=8, .format=RS8_8888,
                          .levels=1, .offset={OUT}, .pitch={40}};
        assert(mip_storage9(tex) == 404 && tex->levels == 4);
        unsigned slot = tex - f.images;
        const DWORD point[] = {0x10059, 11, 1};
        const DWORD full[] = {0x10026, 11,10, 0,0, 0,0,8,8, 0};
        DWORD batch[] = {0x20059, 11,2, 11,0};
#define AUTO9(q) block_send8(&f, q, sizeof(q), a)
        assert(!AUTO9(point));
        f.autogen = TRUE;
        assert(!AUTO9(point));
        f.automatic = 1;
        f.mip_filter[slot] = 2;
        for (unsigned i = 1; i < sizeof point; ++i) assert(!block_send8(&f,point,i,a));
        assert(binding8(&f, 0, 11, 2, &f.packet.image));
        assert(!AUTO9(batch));
        batch[4] = 3;
        assert(!AUTO9(batch));
        batch[3] = 12;
        batch[4] = 1;
        assert(!AUTO9(batch) && f.mip_filter[slot] == 2 && f.copied[0] == 11);
        assert(AUTO9(point) && !f.copied[0]);
        assert(AUTO9(full) && transfers9 == 1 && copies9[0].destination == OUT);
        fail_generate9 = TRUE;
        assert(!binding8(&f, 0, 11, 2, &f.packet.image) && !f.copied[0]);
        fail_generate9 = FALSE;
        assert(binding8(&f, 0, 11, 2, &f.packet.image) && f.packet.image.levels == 4);
        assert(mip_packet9.filter == 1 && mip_packet9.count == 1 && mip_packet9.face[0].base == OUT);
        assert(mip_packet9.face[0].pitch == 40 && f.mip_filter[slot] == 1);
        mip_packet9.filter = 0;
        assert(binding8(&f, 0, 11, 2, &f.packet.image) && !mip_packet9.filter);
        assert(AUTO9(full) && !f.copied[0] && transfers9 == 1);
        batch[3] = 11;
        batch[4] = 2;
        assert(AUTO9(batch) && binding8(&f, 0, 11, 2, &f.packet.image));
        assert(mip_packet9.filter == 2 && f.mip_filter[slot] == 2);
        f.anisotropy = TRUE;
        batch[4] = 3;
        assert(AUTO9(batch) && binding8(&f, 0, 11, 2, &f.packet.image));
        assert(mip_packet9.filter == 3);
        f.mip_filter[slot] = 2 | AUTO_WRITE9;
        DWORD rebind[] = {0x10019, 0, 11};
        assert(AUTO9(rebind) && (f.mip_filter[slot] & AUTO_DIRTY9));
        assert(binding8(&f, 0, 11, 2, &f.packet.image) && mip_packet9.filter == 2);
        f.cube[slot] = calloc(1, sizeof(Cube8));
        assert(f.cube[slot]);
        ++f.cubes;
        for (unsigned j = 0; j < 6; ++j) {
            f.cube[slot]->handle[j] = j ? 87u + 4097u*j : 11u;
            f.cube[slot]->map.face[j] = *tex;
            for (unsigned k = 0; k < tex->levels; ++k) f.cube[slot]->map.face[j].offset[k] += 512*j;
        }
        assert(!AUTO9(batch));
        assert(AUTO9(point) && generate9(&f,slot));
        assert(mip_packet9.count == 6 && mip_packet9.face[5].base == OUT + 5*512);
        assert(!AUTO9(full)); // A flat source must not overwrite any cube face.
        DWORD move[] = {0x10026, 0,90, 0,0, 0,0,8,8, 0};
        DWORD face_hint[] = {0x10059, 0,2};
        assert(stage_image9(&local, 90, &input));
        for (unsigned j = 0; j < 6; ++j) {
            move[1] = face_hint[1] = f.cube[slot]->handle[j];
            Staging9 *src = *staged9(&local, 90);
            src->cube_face = (j+1)%6 + 1;
            transfers9 = 0;
            assert(!AUTO9(move) && !transfers9);
            src->cube_face = j+1;
            assert(AUTO9(move) && transfers9 == 1 && copies9[0].destination == OUT + 512*j);
            assert(f.mip_filter[slot] & AUTO_DIRTY9);
            assert(AUTO9(face_hint) && generate9(&f, slot) && mip_packet9.filter == 2);
        }
        dirty_image9(&f, move[1], OUT + 2*512);
        assert(!(f.mip_filter[slot] & AUTO_DIRTY9));
        f.handle = move[1];
        f.target.base = OUT + 5*512;
        dirty_targets9(&f);
        assert((f.mip_filter[slot] & AUTO_DIRTY9) && generate9(&f, slot));
        f.target.base = 0;
        f.handle = 0;
        f.extra_bound = TRUE;
        f.extra_handle[2] = move[1];
        f.surface[0] = (Surface8){.key=move[1],.base=OUT+5*512};
        f.surfaces = 1;
        dirty_targets9(&f);
        assert((f.mip_filter[slot] & AUTO_DIRTY9) && generate9(&f, slot));
        f.extra_bound = FALSE;
        forget8(&f, move[1], OUT + 6*512); // late release from an older allocation
        assert(f.cubes && f.automatic && f.surfaces);

        // The lightweight managed chain is populated by TEXBLT. Expose
        // level zero until even the last face has a complete upload.
        f.automatic = f.mip_filter[slot] = 0;
        f.mip_bytes[slot] = 404;
        tex->levels = 1;
        for (unsigned j = 0; j < 6; ++j) f.cube[slot]->map.face[j].levels = 1;
        for (unsigned k = 0; k < 6; ++k) {
            unsigned j = (7-k)%6;
            move[1] = face_hint[1] = f.cube[slot]->handle[j];
            (*staged9(&local, 90))->cube_face = j+1;
            if (k == 5) {
                (*staged9(&local, 90))->image.pitch[3] = 1;
                transfers9 = 0;
                assert(!AUTO9(move) && !transfers9 && tex->levels == 1);
                (*staged9(&local, 90))->image.pitch[3] = 4;
            }
            assert(AUTO9(move) && transfers9 == 4 && copies9[3].destination == OUT + j*512 + 400);
            assert(tex->levels == (k == 5 ? 4u : 1u));
            for (unsigned n = 0; n < 6; ++n) assert(f.cube[slot]->map.face[n].levels == tex->levels);
        }
        assert(f.cube[slot]->uploaded == 63);
        f.automatic = 1;
        f.mip_filter[slot] = 2;

        f.cube[slot]->handle[1] = move[1];
        assert(f.cubes == 1 && f.surfaces == 1);

        assert(!AUTO9(face_hint) && !AUTO9(move));
        f.cube[slot]->handle[1] = 0;

        assert(replace8(&f,11) == tex && !f.mip_filter[slot] && !f.automatic && !f.cubes && !f.surfaces);
        assert(!AUTO9(face_hint) && !AUTO9(move));
        assert(stage_image9(&local, 90, NULL));

        f.mip_filter[slot] = 1;
        ++f.automatic;
        forget8(&f,11,0);
        assert(!f.automatic && !f.mip_filter[slot] && !AUTO9(point));
#undef AUTO9
    }
    transfers9 = 0;
    release_staging9(&local);
    puts("Direct3D 9: implicit mip levels, managed uploads, filter changes, retries and handle reuse OK");
}
