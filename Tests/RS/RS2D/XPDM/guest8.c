/* Compile the shipping DDI 8 parser profile without the Windows SDK.
 * Copyright (c) 2027 shunnag. MIT licence (see LICENSE). */
#define RS_XPDM_GUEST 1
#include "parser8-base.h"
#include "nd2_lfb.h"

// A rejected packet or a rebind of the current target must not reach the host.
static BOOL send_stream8(Frame *f, const StreamDraw8 *s) { (void)f; (void)s; abort(); }
static BOOL transfer9(const Upload9 *u, unsigned n) { (void)u; (void)n; abort(); }
static BOOL rectangle9(const ND2Rect *p) { (void)p; abort(); }
static BOOL generate_packet9(const RS8AutoMip *p) { (void)p; abort(); }
static BOOL send8(Frame *f, unsigned op) { (void)f; (void)op; abort(); }
static BOOL exchange8(Frame *f, DWORD op, const XpdmTarget *t) { (void)f; (void)op; (void)t; abort(); }

int main(void)
{
    // Re-select the current sampled surface, then change only its depth format.
    static Frame f;
    f.d24s8 = TRUE;
    f.surfaces = 2;
    f.surface[0] = (Surface8){.key=1, .base=3*FB_SIZE, .width=64, .height=64, .pitch=256,
                              .sample_type=2, .sample_base=5*FB_SIZE};
    f.surface[1] = (Surface8){.key=2, .base=4*FB_SIZE, .width=64, .height=64, .pitch=256, .sample_type=2};
    f.target.base = f.surface[0].base;
    f.target.depth = f.surface[1].base;
    f.target.draw.width = f.target.draw.height = 64;
    f.target.pitch = f.target.zPitch = 256;
    f.sampling = (Samples8){2, f.surface[0].sample_base, 64};
    f.packed_depth = f.surface[1].depth = SURFACE_D24S8;
    assert(select_target8(&f, 1, 2));
    f.packed_depth = f.surface[1].depth = SURFACE_D24FS8;
    assert(!select_target8(&f, 1, 2));
    f.packed_depth = f.surface[1].depth = SURFACE_D32F;
    assert(!select_target8(&f, 1, 2));

    ND2Lfb p = {.version=ND2_LFB_REPLY, .window=16<<20, .stride=4096, .format=5,
                .width=640, .height=480, .color=4<<20, .pitch=1280,
                .right=640, .bottom=480, .alpha=255, .compare=1, .test=7, .src=1,
                .dst=5, .write_rgb=1};
    assert(nd2_lfb_valid(&p, 640, 480, 0, FALSE, VRAM));
    p.version = ND2_LFB_WINDOW565;
    assert(!nd2_lfb_valid(&p, 640, 480, 0, FALSE, VRAM));

    assert(rs8_volume_format(RS8_565, RS8_VOLUME_ALL));
    assert(!rs8_volume_format(RS8_V8U8, RS8_VOLUME_ALL));
    puts("DDI 8 guest: sampled depth, full-screen LFB and volume formats OK");
    return 0;
}
