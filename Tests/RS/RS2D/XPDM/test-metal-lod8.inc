// Check the mip selection against a rational texture coordinate, not
// against another renderer. Each level has its own solid grey value.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// The base coordinates of the environment are either constant or
// advance by two texels per pixel. In the right half the bump either
// creates or cancels this slope across each 2x2 pixel quad.
static void bump_mips(unsigned mode, unsigned path)
{
    enum { W=16, H=16, Faces=192 };
    bool middle = mode & 1, vertical = mode & 2, cancel = mode & 4, luminance = mode & 8;
    bool model = path >= 4, repeated = (mode & 32) != 0, linear = (mode & 16) || repeated;
    uint8_t *ram = calloc(1, XPDM_BYTES), *input = calloc(1, MESH8_DATA);
    ND2 d = {.pixels = (uint32_t *)ram, .page = mesh_page, .context = input,
             .gpu = calloc(1, ND2_GPU_BYTES), .gpu_capacity = 1};
    assert(input && ram && d.gpu && !rs8_pending());
    d.state.address = 0x100001;
    d.state.active = ND2_XRGB;
    RS8Triple call = {0};
    RS8Model *m = &call.env.dual.model;
    RS8Packet *q = &m->packet;
    RS8Stage stage = {.color=2, .color1=2, .color2=1, .alpha=2, .alpha1=2,
                      .u=3, .v=3, .min=1, .mag=1, .mip=1};
    RS8Layer bump = {.image={.width=W, .height=H, .levels=1, .format=RS8_X8L8V8U8,
                             .offset={XPDM_HEAP}, .pitch={4*W}}, .stage=stage};
    bump.stage.color = luminance ? RS8_BUMP_LUMINANCE : RS8_BUMP;
    if (linear) bump.stage.mag = bump.stage.min = 2;
    if (repeated) bump.stage.u = bump.stage.v = 1;
    RS8Layer env = {.image={.width=8, .height=8, .levels=1, .format=RS8_8888,
                            .offset={XPDM_HEAP+1024}, .pitch={32}}, .stage=stage};
    env.stage.coord = 1;
    env.stage.mip = repeated ? 3 : 2;
    assert(rs8_append_level(&env.image, XPDM_HEAP+1280, 16));
    for (unsigned j=0; j<W*H; ++j) {
        unsigned i = vertical ? j/W : j%W;
        ((uint32_t *)(ram+XPDM_HEAP))[j] = 0xff0000u | (j%W >= W/2 && (i&1) ? 127 : 0);
    }
    for (unsigned j=0; j<80; ++j)
        ((uint32_t *)(ram+XPDM_HEAP+1024))[j] = j<64 ? 0xffff0000 : 0xff00ff00;
    RS8Layer base = bump;
    if (middle) {
        base = (RS8Layer){.image={.width=1, .height=1, .levels=1, .format=RS8_8888,
                                  .offset={XPDM_HEAP+1344}, .pitch={4}}, .stage=stage};
        memset(ram+XPDM_HEAP+1344, 0xff, 4);
        call.env.dual.second.layer = bump;
        call.third.layer = env;
    } else call.env.dual.second.layer = env;
    float matrix[6] = {0,0,0,0,.5f,0};
    matrix[vertical] = cancel ? -.25f : linear && !repeated ? .24f : .25f;
    memcpy(middle ? call.middle_bump : call.env.bump, matrix, sizeof matrix);
    unsigned stride = model ? 28 : 32;
    *q = (RS8Packet){.op=middle ? (model ? RS8_TRIPLE_MODEL : RS8_TRIPLE) : (model ? RS8_ENV_MODEL : RS8_ENV),
        .version=RS8_VERSION_XRGB, .cards=1, .size=sizeof *q, .width=W, .height=H,
        .primitive=RS8_SINGLE, .vertices=0x101000, .indices=0x102000, .index_stride=6,
        .count=model ? Faces : 2, .stride=stride, .bytes=4*stride, .fvf=model ? 0x202 : 0x204,
        .style={.cull=1, .shade=2, .stage=base.stage}, .image=base.image};
    m->tl = (RS8Transform){.width=W, .height=H, .far_z=0x3f800000};
    for (unsigned i=0; i<4; ++i)
        m->tl.world[5*i] = m->tl.view[5*i] = m->tl.projection[5*i] = 0x3f800000;
    assert(sizeof call + 1 <= 4096);
    memcpy(input+1, &call, sizeof call);
    const uint16_t indices[] = {0,1,2, 2,1,3};
    memcpy(input+8192, indices, sizeof indices);
    for (unsigned i=0; i<4; ++i) {
        float x = (i&1) ? W : 0, y = (i&2) ? H : 0;
        float p[] = {model ? x*(2.f/W)-1 : x, model ? 1-y*(2.f/H) : y, .25f, 1.f};
        float uv[] = {(x+.5f)/W, (y+.5f)/H, cancel && !vertical ? x*.25f : .25f,
                       cancel && vertical ? y*.25f : .25f};
        if (linear) {
            // Keep the projected edge in the same 1/256-pixel cell.
            // A 1/8 texel shift makes the interior bump step 3/4.
            p[0] -= x ? (model ? .0002f : .0016f) : 0.f;
            p[1] += y ? (model ? .0002f : -.0016f) : 0.f;
            uv[vertical] += .125f/W;
            if (repeated) {
                // Advance by 15 extra float steps across the whole quad.
                // Subtracting adjacent rounded UVs would lose part of this
                // slope and change the mixture of red and green.
                uv[vertical] += 512.f + ((vertical ? y : x) ? 15 * 0x1p-14f : 0.f);
            }
        }
        memcpy(input+4096+i*stride, p, stride-sizeof uv);
        memcpy(input+4096+i*stride+stride-sizeof uv, uv, sizeof uv);
    }
    RS8Target r;
    assert(rs8_target(&r, NULL, 1, &d, q));
    RS8Stats before = rs8_stats;
    v2_unavailable = path == 0;
    compute_only = path == 2;
    mesh_error = path == 5;
    fail = path == 3;
    failed = false;
    unsigned result = rs8_issue(&d, NULL, 1);
    assert(result == ND2_OK && rs8_pending() == (path != 0));
    assert(!!rs8_queue.mesh_bytes == model);
    memset(input, 0xcc, MESH8_DATA);
    memset(ram+XPDM_HEAP, 0xcc, 1360);
    rs8_flush();
    assert(failed == fail && rs8_stats.replays == before.replays + (fail || mesh_error));
    assert(rs8_stats.refused == before.refused);
    v2_unavailable = compute_only = fail = mesh_error = false;
    static uint32_t reference[W*H];
    unsigned errors = 0;
    for (unsigned y=0; y<H; ++y) for (unsigned x=0; x<W; ++x) {
        unsigned at = y*r.view[0].stride + x;
        uint32_t rgb = r.view[0].xrgb[at] & 0xffffff;
        uint32_t expected = (luminance ? 128u : 255u) << (((x >= W/2) != cancel) ? 8 : 16);
        if (repeated && x >= W/2) {
            // The two levels must both contribute. Compare the exact
            // trilinear weights to the CPU path, run first for this mode.
            assert((rgb >> 16) > 80 && ((rgb >> 8) & 255) > 80 && !(rgb & 255));
            if (!path) reference[y*W+x] = rgb;
            expected = reference[y*W+x];
        }
        if (rgb != expected && ++errors <= 2)
            fprintf(stderr,"Bump %u path %u at %u,%u: %06x expected %06x\n", mode,path,x,y,rgb,expected);
    }
    assert(!errors);
    free(input);
    free(ram);
    free(d.gpu);
}

// One component stays constant on the final texel of a 4096-texel
// row. A one-ULP drift at this repeat wraps around to black. Exercise
// each texture stage both with and without perspective division.
static void repeat_boundary(unsigned sampler, bool replay)
{
    enum { X = 4, Y = 8, W = 8, H = 128 };
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .gpu = calloc(1, ND2_GPU_BYTES)};
    assert(d.pixels && d.gpu && !rs8_pending());
    RS8Image image = {.width = 4096, .height = 4, .format = RS8_8888};
    assert(rs8_append_level(&image, XPDM_HEAP, 16384));
    for (unsigned y = 0; y < 4; ++y) d.pixels[XPDM_HEAP/4 + y*4096 + 4095] = 0xff18a2fb;
    RS8Stage stage = {.color = 2, .color1 = 2, .alpha = 2, .alpha1 = 2,
                      .u = 1, .v = 1, .mag = 1, .min = 1, .mip = 1};
    RS8Packet q = {.version = RS8_VERSION_XRGB, .size = sizeof q, .cards = 1,
        .width = 64, .height = 144, .count = 2, .image = image, .style = {.cull = 1, .shade = 2, .stage = stage}};
    RS8Target target;
    assert(rs8_target(&target, NULL, 1, &d, &q));
    if (sampler) target.next = (RS8Layer){.image = image, .stage = stage};
    if (sampler == 2) target.third = target.next;
    uint32_t seed = state;
    for (unsigned k = 0; k < 4; ++k) {
        RS8Vertex v[6];
        quad(v, X + W*k - .5f, Y - .5f, W, H, 1);
        for (unsigned i = 0; i < 6; ++i) {
            if ((k & 2) && v[i].y > Y) v[i].rw = .109375f;
            float t = (k & 1 ? -4096.f : 4095.f) + 4095.f/4096.f;
            v[i].u = sampler == 0 ? t : 0;
            v[i].u1 = sampler == 1 ? t : 0;
            v[i].u2 = sampler == 2 ? t : 0;
        }
        assert(rs8_enqueue(&target, v));
    }
    state = seed;
    fail = replay;
    failed = false;
    rs8_flush();
    fail = false;
    assert(failed == replay);
    unsigned wrong[2] = {0};
    for (unsigned y = 0; y < H; ++y) for (unsigned x = 0; x < W*4; ++x)
        if ((target.view[0].xrgb[(Y+y)*ND2_GPU_PITCH + X+x] & 0xffffff) != 0x18a2fb)
            ++wrong[x / (2*W)];
    printf("RS-GPU last texel stage %u %s: %u affine and %u perspective of %u wrong\n",
           sampler, replay ? "replay" : "Metal", wrong[0], wrong[1], 4*W*H);
    assert(!wrong[0] && !wrong[1]);
    free(d.gpu);
    free(d.pixels);
}

// Distinct, solid mips make a one-pixel change in the switch visible.
// Screen-space u in texels is 32*x/(64-7*x/8). With a -1/4 bias the
// ordinary switch is at 2^(3/4), on screen-aligned pairs. The legacy
// switch is at 1+47/64, on pairs relative to this odd viewport origin.
static void discrete_mips(unsigned path, bool legacy, bool affine, float shift, unsigned planes)
{
    enum { X=5, Y=3, W=64, H=16, Faces=192 };
    bool model = path >= 4;
    if (model && legacy && !rs8_metal_alpha_supported()) return;
    uint8_t *input = calloc(1, MESH8_DATA), *ram = calloc(1, XPDM_BYTES);
    ND2 d = {.pixels=(uint32_t *)ram, .page=mesh_page, .context=input,
             .gpu=calloc(planes, ND2_GPU_BYTES), .gpu_capacity=planes};
    d.state.address = 0x100001;
    d.state.active = ND2_XRGB;
    assert(input && ram && d.gpu && !rs8_pending());
    RS8Packet q = {.op=RS8_MODEL, .version=RS8_VERSION_XRGB, .size=sizeof q, .cards=1,
        .width=80, .height=24, .count=model ? Faces : 2, .primitive=RS8_SINGLE,
        .vertices=0x101000, .indices=0x102000, .index_stride=6, .bytes=80, .stride=20, .fvf=0x102,
        .style={.cull=1, .shade=2, .stage={.color=2, .color1=2, .alpha=2, .alpha1=2,
                                        .u=1, .v=1, .min=1, .mag=1, .mip=2}},
        .image={.width=W, .height=1, .format=RS8_8888}};
    rs8_set_levels(&q.style.stage, __builtin_bit_cast(unsigned, -.25f), 0);
    assert(rs8_append_level(&q.image, XPDM_HEAP, W*4));
    assert(rs8_append_level(&q.image, XPDM_HEAP+W*4, W*2));
    for (unsigned i=0; i<W+W/2; ++i)
        d.pixels[XPDM_HEAP/4+i] = i<W ? 0xffff0000 : 0xff00ff00;
    RS8Target target;
    assert(rs8_target(&target, NULL, 1, &d, &q));
    rs8_four_bit_grid = shift != 0;
    rs8_legacy_mips = legacy;
    assert(!!rs8_fixed_sampling(&target) == legacy);
    RS8Transform t = {.x=X, .y=Y, .width=W, .height=H, .far_z=0x3f800000};
    for (unsigned i=0; i<4; ++i) t.world[5*i] = t.view[5*i] = 0x3f800000;
    t.projection[0] = t.projection[5] = t.projection[11] = 0x3f800000;
    t.projection[14] = 0x3f000000;
    uint16_t indices[] = {0,1,2, 2,1,3};
    if (!model) {
        q.op = RS8_DRAW;
        q.stride = 24; q.bytes = 4*q.stride; q.fvf = 0x104;
    }
    if (planes > 1) {
        d.gpu_samples = planes;
        q.op |= (planes == 2 ? RS8_AA2 : RS8_AA4) | (((1u << planes)-1) << RS8_AA_SHIFT);
    }
    RS8Model call = {.packet=q, .tl=t};
    memcpy(input+1, &call, sizeof call);
    for (unsigned j=0; j<4; ++j) {
        float w = !affine && (j&1) ? 8.f : 1.f;
        float u = (j&1) ? (affine ? 1.7f : 4.f) : 0.f;
        float x = ((j&1) ? W : 0) + shift, y = (j&2) ? H : 0;
        float a[] = {(x*(2.f/W)-1)*w, (1-y*(2.f/H))*w, w, u, .5f};
        float b[] = {x+X, y+Y, .5f/w, 1.f/w, u, .5f};
        memcpy(input+4096+q.stride*j, model ? a : b, q.stride);
    }
    for (unsigned j=0; j<Faces/2; ++j) memcpy(input+8192+j*sizeof indices, indices, sizeof indices);
    RS8Stats before = rs8_stats;
    compute_only = path == 2;
    mesh_error = path == 5;
    fail = path == 3;
    failed = false;
    v2_unavailable = path == 0;
    assert(rs8_issue(&d, NULL, 1) == ND2_OK);
    assert(!!rs8_queue.mesh_bytes == model && rs8_pending() == (path != 0));
    memset(input, 0xcc, MESH8_DATA);
    memset(ram+XPDM_HEAP, 0xcc, W*6);
    // Lose the transform cache after the draw and the texture have
    // been queued. Native gradients cannot recover this mip pattern.
    lose_mesh_cache = path == 6;
    rs8_metal_alpha_disable(lose_mesh_cache);
    rs8_flush();
    rs8_metal_alpha_disable(false);
    lose_mesh_cache = false;
    assert(failed == fail && rs8_stats.replays == before.replays + planes * (fail || mesh_error || path == 6));
    assert(rs8_stats.refused == before.refused && rs8_stats.object_draws == before.object_draws + planes * (path == 4));
    v2_unavailable = compute_only = fail = mesh_error = false;
    rs8_legacy_mips = rs8_four_bit_grid = false;
    unsigned errors = 0;
    for (unsigned i=0; i<planes; ++i) {
        RS8View view = rs8_sample_view(target.view[0], i);
        // Samples above the centre do not reach the first row.
        unsigned top = Y + (planes == 2 ? i == 1 : planes == 4 && i < 2);
        for (unsigned y=0; y<q.height; ++y) for (unsigned x=0; x<q.width; ++x) {
            unsigned expected = 0;
            // Indexed draws are also clipped to the viewport.
            if (x-X < W && y-top < H && (!model || y < Y+H)) {
                // 4.5 and its two neighbours snap to 4.5. The edge and UV
                // plane stay fixed. Only the upper neighbour starts at 5.
                bool odd = legacy && shift > -.5f;
                double k = (odd ? (int)((x-X)&~1u) : (int)(x&~1u)-X) + (shift ? .5 : 0);
                double span = affine ? 1.7 : 2048. / ((64.-.875*k) * (64.-.875*(k+1)));
                bool coarse = legacy ? span >= 111./64 : span >= exp2(.75);
                expected = coarse ? 0x00ff00 : 0xff0000;
            }
            unsigned got = view.xrgb[y*ND2_GPU_PITCH+x] & 0xffffff;
            if (got == expected) continue;
            if (!errors++)
                fprintf(stderr, "mips path %u sample %u/%u legacy %d affine %d shift %f (%u,%u) expected %06x got %06x\n",
                        path, i, planes, legacy, affine, shift, x, y, expected, got);
        }
    }
    assert(!errors);
    free(d.gpu); free(ram); free(input);
}

// Keep front colour and depth when just some fragments in a group
// fail the early depth test. Vary rejected runs from one to 32 pixels.
// Add a thin triangle behind every cell in the same draw, with
// three active DXT1 stages. Both mip levels contain only white.
static void mesh_hidden_texels(bool packed, bool legacy, bool replay)
{
    if (legacy && !rs8_metal_alpha_supported()) return;
    enum { W=256, H=128, S=16, Cols=W/S, Rows=H/S, Base=(Cols+1)*(Rows+1), Count=Cols*Rows };
    typedef struct { float x,y,w,u,v; } Vertex;
    uint8_t *input = calloc(1, MESH8_DATA);
    ND2 d = {.pixels=calloc(1, XPDM_BYTES), .page=mesh_page, .context=input,
             .gpu=calloc(1, ND2_GPU_BYTES)};
    assert(d.pixels && d.gpu && input && !rs8_pending());
    RS8Packet q = {.op=RS8_MODEL | (packed ? RS8_D24S8 : 0), .version=RS8_VERSION_XRGB,
        .cards=1, .size=sizeof q, .width=W, .height=H, .vertices=0x100000,
        .bytes=(Base+3*Count)*sizeof(Vertex), .stride=sizeof(Vertex), .indices=0x110000,
        .index_stride=6, .primitive=RS8_SINGLE, .count=3*Count, .fvf=0x102,
        .style={.z=1, .write_z=1, .compare_z=4, .cull=3, .shade=2,
                .stage={.color=2, .color1=2, .alpha=2, .alpha1=2,
                        .u=1, .v=1, .min=2, .mag=2, .mip=2}},
        .image={.width=8, .height=8, .format=RS8_DXT1}};
    assert(rs8_append_level(&q.image, XPDM_HEAP, 16));
    assert(rs8_append_level(&q.image, XPDM_HEAP+32, 8));
    for (unsigned i=0; i<5; ++i) d.pixels[XPDM_HEAP/4+2*i] = 0xffff;
    RS8Target target;
    assert(rs8_target(&target, NULL, 1, &d, &q));
    RS8Transform t = {.width=W, .height=H, .far_z=0x3f800000};
    for (unsigned i=0; i<4; ++i) t.world[5*i] = t.view[5*i] = 0x3f800000;
    t.projection[0] = t.projection[5] = t.projection[11] = 0x3f800000;
    t.projection[10] = 0x3f800000; // z/w = 1 - 1/w
    t.projection[14] = 0xbf800000;
    Vertex *v = (Vertex *)input;
    uint16_t *index = (uint16_t *)(input + 0x10000);
    for (unsigned y=0; y<=Rows; ++y) for (unsigned x=0; x<=Cols; ++x) {
        float w = 16;
        unsigned i = y*(Cols+1)+x;
        v[i] = (Vertex){(x*(2.f/Cols)-1)*w, (1-y*(2.f/Rows))*w, w, 2.f*x, 2.f*y};
        if (x==Cols || y==Rows) continue;
        unsigned b = i+Cols+1;
        *index++ = i; *index++ = i+1; *index++ = b;
        *index++ = b; *index++ = i+1; *index++ = b+1;
    }
    for (unsigned j=0; j<Count; ++j) {
        float cx = (j%Cols)*S, cy = (j/Cols)*S;
        float dx = (j%7)*.125f;
        float px[] = {cx+1+dx, cx+10-dx, cx+3+dx};
        float py[] = {cy+2.5f, cy+2.625f, cy+5.5f};
        for (unsigned k=0; k<3; ++k) {
            unsigned i = Base + 3*j + k;
            float w = 17.f + k*.125f;
            v[i] = (Vertex){(px[k]*(2.f/W)-1)*w, (1-py[k]*(2.f/H))*w, w, k==1, k==2};
            *index++ = i;
        }
    }
    target.next = (RS8Layer){.image=q.image, .stage=q.style.stage};
    target.third = target.next;
    RS8View view = target.view[0];
    for (unsigned y=0; y<H; ++y) for (unsigned x=0; x<W; ++x) {
        unsigned at = y*view.stride+x;
        bool front = ((x >> (y%6)) ^ y) & 1;
        view.xrgb[at] = 0x2266a2;
        if (packed) view.d24s8[at] = front ? 0x4000005a : 0xffffff5a;
        else view.depth[at] = front ? 0x4000 : 0xffff;
    }
    unsigned cached = rs8_metal_alpha_hits(false);
    RS8Stats before = rs8_stats;
    rs8_four_bit_grid = rs8_legacy_mips = legacy;
    mesh_error = replay;
    RS8Second next = {.layer=target.next}, third = {.layer=target.third};
    assert(rs8_mesh_batch(&d, &target, &t, NULL, NULL, &next, &third));
    assert(rs8_queue.mesh_bytes && rs8_pending());
    rs8_flush();
    mesh_error = rs8_four_bit_grid = rs8_legacy_mips = false;
    assert(rs8_stats.replays == before.replays + replay && rs8_stats.refused == before.refused);
    assert(rs8_stats.object_draws == before.object_draws + !replay);
    if (rs8_metal_alpha_supported()) assert(rs8_metal_alpha_hits(false) == cached + 1);
    unsigned errors = 0;
    for (unsigned y=0; y<H; ++y) for (unsigned x=0; x<W; ++x) {
        unsigned at = y*view.stride+x;
        bool front = ((x >> (y%6)) ^ y) & 1;
        unsigned color = front ? 0x2266a2 : 0xffffff;
        unsigned depth = packed ? (front ? 0x4000005a : 0xefffff5a) : (front ? 0x4000 : 0xefff);
        unsigned got = view.xrgb[at] & 0xffffff;
        unsigned z = packed ? view.d24s8[at] : view.depth[at];
        if (got == color && z == depth) continue;
        if (!errors++) fprintf(stderr, "hidden (%u,%u) expected %06x/%08x got %06x/%08x\n",
                               x, y, color, depth, got, z);
    }
    printf("RS-GPU occluded D%u, %s, %s: %u of %u wrong\n", packed ? 24 : 16,
           legacy ? "legacy" : "standard", replay ? "replay" : "Metal", errors, W*H);
    assert(!errors);
    free(input);
    free(d.pixels);
    free(d.gpu);
}

// Sweep -1 .. 1 texels through a two-by-two repeating ramp at exact
// binary fractions. Red follows U, green follows V, and alpha moves from
// 126 to 127. Rounding the filtered alpha to a byte would accept a whole
// half of the ramp at 127. A direct comparison accepts only its endpoint.
static void filter_ramp(unsigned path, bool legacy, bool alpha, unsigned stages)
{
    enum { W = 256, H = 128, Faces = 192 };
    bool model = path >= 4;
    if (model && !rs8_metal_alpha_supported()) return;
    uint8_t *input = calloc(1, MESH8_DATA);
    ND2 d = {.pixels=calloc(1, XPDM_BYTES), .page=mesh_page, .context=input,
             .gpu=calloc(1, ND2_GPU_BYTES)};
    assert(d.pixels && d.gpu && input && !rs8_pending());
    RS8Packet q = {.op=RS8_MODEL | RS8_D24S8, .version=RS8_VERSION_XRGB, .size=sizeof q, .cards=1,
        .width=W, .height=H, .vertices=0x101000, .indices=0x102000, .index_stride=6,
        .count=model ? Faces : 2, .primitive=RS8_SINGLE, .bytes=80, .stride=20, .fvf=0x102,
        .style={.z=1, .write_z=1, .compare_z=4, .test=alpha, .compare=7, .reference=127,
                .cull=1, .shade=2, .stage={.color=2, .color1=2, .alpha=2, .alpha1=2,
                                          .u=1, .v=1, .min=2, .mag=2, .mip=2}},
        .image={.width=2, .height=2, .format=RS8_8888}};
    assert(rs8_append_level(&q.image, XPDM_HEAP, 8));
    unsigned colors[] = {0x7e000040, 0x7fff0040, 0x7e00ff40, 0x7fffff40};
    memcpy(d.pixels + XPDM_HEAP/4, colors, sizeof colors);
    RS8Target target;
    assert(rs8_target(&target, NULL, 1, &d, &q));
    if (stages > 1) target.next = (RS8Layer){.image=q.image, .stage=q.style.stage};
    if (stages > 2) target.third = target.next;
    rs8_legacy_filter = legacy;
    assert(rs8_fixed_sampling(&target) == (legacy ? RS8_FILTER_5 : 0));
    RS8View view = target.view[0];
    for (unsigned y = 0; y < H; ++y) for (unsigned x = 0; x < W; ++x) {
        view.xrgb[y*view.stride+x] = 0x143257;
        view.d24s8[y*view.stride+x] = 0xffffff35;
    }
    RS8Transform t = {.width=W, .height=H, .far_z=0x3f800000};
    for (unsigned i = 0; i < 4; ++i) t.world[5*i] = t.view[5*i] = t.projection[5*i] = 0x3f800000;
    uint16_t indices[] = {0,1,2, 2,1,3};
    RS8Vertex v[6];
    for (unsigned i = 0; i < 6; ++i) {
        unsigned j = indices[i];
        float u = (j&1) ? .75f : -.25f, w = (j&2) ? .75f : -.25f;
        float corner[] = {(j&1) ? 1.f : -1.f, (j&2) ? -1.f : 1.f, .5f, u, w};
        memcpy(input + 4096 + 20*j, corner, sizeof corner);
        v[i] = (RS8Vertex){.x=(j&1) ? W : 0, .y=(j&2) ? H : 0, .rw=1, .z=.5f,
                           .u=u, .v=w, .u1=u, .v1=w, .u2=u, .v2=w};
    }
    for (unsigned i = 0; i < Faces/2; ++i)
        memcpy(input + 8192 + i*sizeof indices, indices, sizeof indices);
    RS8Stats before = rs8_stats;
    compute_only = path == 2;
    fail = path == 3;
    mesh_error = path == 5;
    failed = false;
    if (model) {
        RS8Second next = {.layer=target.next}, third = {.layer=target.third};
        assert(rs8_mesh_batch(&d, &target, &t, NULL, NULL, stages > 1 ? &next : NULL,
                              stages > 2 ? &third : NULL));
    } else if (path) assert(rs8_enqueue(&target, v));
    else for (unsigned i = 0; i < 6; i += 3) rs8_triangle(&target, v+i);
    assert(!!rs8_queue.mesh_bytes == model && rs8_pending() == (path != 0));
    memset(input, 0xcc, MESH8_DATA);
    memset(d.pixels + XPDM_HEAP/4, 0xcc, sizeof colors);
    rs8_flush();
    assert(failed == fail && rs8_stats.replays == before.replays + (fail || mesh_error));
    assert(rs8_stats.refused == before.refused && rs8_stats.object_draws == before.object_draws + (path == 4));
    compute_only = fail = mesh_error = rs8_legacy_filter = false;
    unsigned errors = 0;
    for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {
        unsigned at = y*view.stride+x;
        // Independently snap in units of 1/128, with even midpoint ties.
        unsigned a = abs(x-W/2), b = 2*abs(y-H/2);
        if (legacy) {
            a = (a + 1 + ((a >> 2) & 1)) & ~3u;
            b = (b + 1 + ((b >> 2) & 1)) & ~3u;
        }
        bool pass = !alpha || a >= (legacy ? 128u : 64u);
        unsigned red = (a*255 + 64) >> 7, green = (b*255 + 64) >> 7;
        unsigned pixel = pass ? (red << 16) | (green << 8) | 0x40 : 0x143257;
        unsigned depth = pass ? 0x80000035 : 0xffffff35;
        unsigned got = view.xrgb[at] & 0xffffff;
        if (got == pixel && view.d24s8[at] == depth) continue;
        if (!errors++) fprintf(stderr, "ramp %u legacy %d alpha %d layers %u (%d,%d) %06x/%08x expected %06x/%08x\n",
                              path, legacy, alpha, stages, x, y, got, view.d24s8[at], pixel, depth);
    }
    assert(!errors);
    free(d.gpu); free(d.pixels); free(input);
}

// A signed normal changes from +X to +Y at the first mip. Reflect
// the eye (1,1/128,0) about each normal into +X and -X. A two-row
// gradient in the cube checks dependent bilinear weights separately.
static void reflection_mips(unsigned mode, unsigned span, unsigned path)
{
    enum { W=80, X=5, Y=3, SIDE=64, tex=0xb00f0000u, t0=0xb0e40000u };
    ND2 d = {.pixels=calloc(1, XPDM_BYTES), .gpu=calloc(1, ND2_GPU_BYTES)};
    assert(d.pixels && d.gpu && !rs8_pending());
    RS8Packet q = {.op=RS8_PS_DRAW, .version=RS8_VERSION_XRGB, .size=sizeof q, .cards=1,
        .primitive=RS8_SINGLE, .width=W, .height=W, .count=2,
        .style={.cull=1, .shade=2, .stage={.color=1, .alpha=1}}};
    RS8Target target;
    assert(rs8_target(&target, NULL, 1, &d, &q));
    RS8PSState ps = {.cubes=8};
    RS8PSCode fn = {.size=14, .code={66,tex, 73,tex+1,t0, 73,tex+2,t0, 77,tex+3,t0, 1,0x800f0000,t0+3}};
    assert(rs8_ps_decode(&ps.program, &fn));
    RS8Stage *s = &ps.map[0].stage;
    *s = (RS8Stage){.u=1, .v=1, .min=2, .mag=2, .mip=2};
    rs8_set_levels(s, __builtin_bit_cast(unsigned, -.1f), 0);
    RS8Image *im = ps.map[0].face;
    *im = (RS8Image){.width=64, .height=2, .format=RS8_Q8W8V8U8};
    assert(rs8_append_level(im, XPDM_HEAP, 256));
    assert(rs8_append_level(im, XPDM_HEAP+512, 128));
    uint32_t *data = d.pixels + XPDM_HEAP/4;
    for (unsigned i=0; i<160; ++i) data[i] = i<128 ? 0x7f : 0x7f00;
    ps.map[3].stage = (RS8Stage){.u=3, .v=3, .min=2, .mag=2, .mip=1};
    for (unsigned side=0; side<6; ++side) {
        RS8Image *face = ps.map[3].face+side;
        *face = (RS8Image){.width=2, .height=2, .format=RS8_8888};
        assert(rs8_append_level(face, XPDM_HEAP+640+side*16, 8));
        for (unsigned i=0; i<4; ++i)
            data[160+side*4+i] = (side==0 ? 0xffff0000 : side==1 ? 0xff0000ff : 0xff000000) |
                                  (i<2 ? 0 : 0xff00);
    }
    assert(!rs8_legacy_steps(&ps));
    bool mip = mode & 1, filter = mode & 2;
    rs8_configure_raster("legacy", NULL, mip ? NULL : "standard", filter ? NULL : "standard");
    rs8_ps_sampling(&target, &ps);
    assert(rs8_mip_extent(ps.map[0].sampling) == (mip ? W | (W<<16) : 0));
    assert(!!(ps.map[3].sampling & RS8_FILTER_5) == filter);
    RS8Vertex v[6];
    RS8PSFace extra[2] = {0};
    uint32_t seed = state;
    quad(v, X, Y, SIDE, SIDE, 1);
    state = seed;
    for (unsigned i=0; i<6; ++i) {
        bool far = v[i].x != X;
        v[i].rw = !span && far ? .125f : 1;
        float u = far ? (span ? span/64.f : 4.f) : 0.f;
        RS8PSUV *a = &extra[i/3].v[i%3];
        a->t[0] = (RS8Color){u,.5f,0,1};
        a->t[1] = (RS8Color){1,0,0,1};
        a->t[2] = (RS8Color){0,1,0,1.f/128};
        a->t[3] = (RS8Color){0,0,1,0};
    }
    for (unsigned i=0; i<2; ++i) assert(rs8_ps_coords(&ps, v+i*3, extra+i));
    if (path) {
        RS8PSBatch batch = {.position=v, .face=extra, .visible=2, .capacity=2};
        RS8Stats before = rs8_stats;
        assert(rs8_ps_enqueue(&target, &ps, &batch));
        memset(data, 0xcc, 184*4);
        memset(&ps, 0, sizeof ps);
        failed = false;
        fail = path==2;
        rs8_flush();
        assert(failed==fail && rs8_stats.replays==before.replays+fail && rs8_stats.refused==before.refused);
        fail = false;
    } else {
        target.ram = (const uint8_t *)d.pixels;
        for (unsigned i=0; i<2; ++i) rs8_raster(&target, v+i*3, &ps, extra+i);
    }
    rs8_configure_raster(NULL, NULL, NULL, NULL);
    unsigned errors=0;
    for (unsigned y=0; y<SIDE; ++y) for (unsigned x=0; x<SIDE; ++x) {
        int k = mip ? (int)(x&~1u) : (int)((x+X)&~1u)-X;
        double length = span ? span/64. : 2048. / ((64.-.875*k) * (64.-.875*(k+1)));
        bool coarse = mip ? length >= 1.6-1./64 : length >= exp2(.6);
        unsigned expected = (coarse ? 0xff : 0xff0000) | ((filter ? 128 : coarse ? 126 : 129) << 8);
        unsigned got = target.view[0].xrgb[(Y+y)*ND2_GPU_PITCH+X+x] & 0xffffff;
        if (got!=expected && !errors++)
            fprintf(stderr,"reflection mode %u span %u path %u at %u,%u got %06x expected %06x\n",
                    mode, span, path, x, y, got, expected);
    }
    assert(!errors);
    free(d.gpu);
    free(d.pixels);
}

static void check_discrete_mips(void)
{
    for (unsigned mode = 0; mode < 4; ++mode) for (unsigned path = 0; path < 3; ++path) {
        reflection_mips(mode, 0, path);
        reflection_mips(mode, 101, path);
        reflection_mips(mode, 102, path);
    }
    puts("RS-GPU ps_1_1: 147456 reflection pixels, normal-map mips and dependent cube filtering exact");
    for (unsigned path = 0; path < 6; ++path) {
        for (unsigned mode = 0; mode < 4; ++mode) filter_ramp(path, mode & 1, mode & 2, 1);
        filter_ramp(path, true, false, 2);
        filter_ramp(path, true, true, 3);
    }
    puts("RS-GPU texture weights: wrap, ties, 1-3 layers, filtered alpha and D24S8 exact");
    for (unsigned path=0; path<6; ++path)
        for (unsigned mode=0; mode<4; ++mode) discrete_mips(path, mode&1, mode&2, 0, 1);
    discrete_mips(6, true, false, 0, 1);
    discrete_mips(6, true, true, 0, 1);
    for (unsigned path=0; path<7; ++path)
        for (int d=-1; d<=1; ++d) discrete_mips(path, true, false, -.5f+d/128.f, 1);
    // At k = 33.5 a shift of -1/4 in the LOD calculation switches
    // the mip. Only coverage should use the sample offset.
    for (unsigned path=0; path<7; ++path)
        for (unsigned n=2; n<=4; n+=2) discrete_mips(path, true, false, -.5f, n);
    for (unsigned mask=0; mask<8; ++mask)
        mesh_hidden_texels(mask&1, mask&2, mask&4);
    puts("RS-GPU discrete mips: affine and perspective, both origins, CPU, projected, indexed and replay OK");
}

// The three input layouts, both RHW paths and both signs of the
// divisor must all yield u = 64t/(1+t). Compute the footprint in
// double precision across the independently aligned pair of pixels.
static void projected_mips(unsigned unit, unsigned path, bool legacy, unsigned planes)
{
    enum { W = 128, H = 16, Y = 6 };
    unsigned X = legacy ? 9 : 8;
    bool replay = path == 2;
    rs8_configure_raster(legacy ? "legacy" : NULL, NULL, NULL, NULL);
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .gpu = calloc(planes, ND2_GPU_BYTES),
             .gpu_capacity = planes};
    assert(d.pixels && d.gpu && !rs8_pending());
    RS8Image image = {.width = 8, .height = 8, .format = RS8_8888};
    unsigned at = XPDM_HEAP;
    for (unsigned n = 8; n; n >>= 1) {
        unsigned level = image.levels;
        assert(rs8_append_level(&image, at, n*4));
        for (unsigned i = 0; i < n*n; ++i) d.pixels[at/4+i] = 0xffbca014 + level*0x00010320;
        at += n*n*4;
    }
    RS8Stage stage = {.color = 2, .color1 = 2, .alpha = 2, .alpha1 = 2,
                      .u = 1, .v = 1, .mag = 1, .min = 1, .mip = 2};
    RS8Packet q = {.version = RS8_VERSION_XRGB, .size = sizeof q, .cards = 1,
        .width = 160, .height = 128, .count = 2, .style = {.cull = 1, .shade = 2}};
    if (legacy) {
        q.op = RS8_PS_CASCADE;
        q.primitive = RS8_SINGLE;
        rs8_set_levels(&stage, __builtin_bit_cast(unsigned, -.1f), 0);
    }
    RS8Target target;
    assert(rs8_target(&target, NULL, 1, &d, &q));
    unsigned mask = planes == 4 ? 0xbu : (1u << planes) - 1;
    if (planes > 1) target.aa = (planes == 2 ? RS8_AA2 : RS8_AA4) | (mask << RS8_AA_SHIFT);
    uint32_t seed = state;
    for (unsigned strip = 0; strip < 6; ++strip) {
        unsigned count = 2 + strip/2;
        RS8Vertex v[6];
        quad(v, legacy ? (float)X : X-.5f, Y+strip*H-.5f, W, H, 1);
        RS8PSFace faces[2] = {0};
        RS8PSBatch batch = {.position=v, .face=faces, .visible=2, .capacity=2};
        RS8PSState ps = {.projection = count << (3*unit)};
        ps.program.addressing = unit + 1;
        ps.program.samples = ps.program.coords = (1u << (unit+1)) - 1;
        ps.program.phase14 = unit >= 4;
        if (!legacy && !unit && count == 4) {
            RS8PSCode fn = {.size=5, .code={66,0xb00f0000,1,0x800f0000,0xb0e40000}};
            assert(rs8_ps_decode(&ps.program, &fn));
        }
        for (unsigned j = 0; j <= unit; ++j) {
            ps.map[j].face[0] = image;
            ps.map[j].stage = stage;
        }
        if (legacy) {
            rs8_ps_sampling(&target, &ps);
            assert(ps.map[unit].sampling == (RS8_FIXED_LOD | q.width | (q.height << 16)));
        }
        for (unsigned i = 0; i < 6; ++i) {
            bool right = v[i].x > X;
            float scale = 1;
            if (strip & 1) {
                if (right) v[i].rw *= .5f;
                scale = right ? -2 : -1;
            }
            RS8Color t = {right ? 64.f : 0.f, .5f, .5f, .5f};
            t[count-1] = right ? 2 : 1;
            faces[i/3].v[i%3].t[unit] = scale*t;
        }
        for (unsigned i = 0; i < 2; ++i) assert(rs8_ps_coords(&ps, v + i*3, faces + i));
        if (path) assert(rs8_ps_enqueue(&target, &ps, &batch));
        else {
            target.ram = (const uint8_t *)d.pixels;
            for (unsigned i=0; i<2; ++i) rs8_raster(&target, v+i*3, &ps, faces+i);
        }
    }
    state = seed;
    fail = replay;
    failed = false;
    rs8_flush();
    fail = false;
    assert(failed == replay);
    rs8_configure_raster(NULL, NULL, NULL, NULL);
    unsigned errors = 0, seen = 0;
    for (unsigned x = 0; x < W; ++x) {
        double t = ((x & ~1u) + (legacy ? 0. : .5)) / W, u = t + 1. / W;
        double extent = 8. * (64.*u/(1.+u) - 64.*t/(1.+t));
        // With bias -0.1 the rounded fraction must reach 20/32.
        // At an odd left edge, the first pair begins at X, not X-1.
        unsigned l = legacy ? (extent >= 1.+19.5/32.) + (extent >= 2.+39./32.) :
                              (unsigned)(log2(extent) + .5);
        seen |= 1u << l;
        unsigned expected = 0xbca014 + l*0x00010320;
        for (unsigned i = 0; i < planes; ++i) {
            RS8View view = rs8_sample_view(target.view[0], i);
            // The first column crosses the left edge. Even there the
            // covered samples use the same projected mip as the centre.
            bool right = planes == 1 || (planes == 2 ? i == 0 : (i & 1));
            bool covered = (mask & (1u << i)) && (x || !legacy || right);
            for (unsigned y = 0; y < 6*H; ++y)
                errors += (view.xrgb[(y+Y)*ND2_GPU_PITCH + X+x] & 0xffffff) != (covered ? expected : 0);
        }
    }
    printf("RS-GPU projected stage %u %s %s %ux: %u of %u wrong\n", unit, legacy ? "legacy" : "standard",
           !path ? "CPU" : replay ? "replay" : "Metal", planes, errors, W*6*H*planes);
    assert(!errors && seen == 7);
    free(d.gpu);
    free(d.pixels);
}

static void perspective_mips(unsigned sampler, unsigned mip, bool replay, bool clipped,
                             float bias, unsigned finest, unsigned glide, unsigned aniso)
{
    enum { SIDE = 64, X = 5, Y = 3 };
    bool pixel = sampler == 3, vertical = (sampler & 1) != replay;
    bool single = mip == 1;
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .gpu = calloc(1, ND2_GPU_BYTES)};
    assert(d.pixels && d.gpu && !rs8_pending());
    RS8Image image = {.width = SIDE, .height = single ? 2 : SIDE, .format = RS8_8888};
    unsigned at = XPDM_HEAP;
    for (unsigned size = SIDE; size; size >>= 1) {
        uint32_t color = 0xff000000u | (image.levels + 1) * 0x001f1f1fu;
        assert(rs8_append_level(&image, at, size * 4));
        if (single) {
            // Sample the exact boundary between a black and a white
            // row. Point magnification and linear minification must
            // differ even with mipmapping disabled.
            for (unsigned i = 0; i < 2*SIDE; ++i) d.pixels[at/4 + i] = i < SIDE ? 0xff000000 : 0xffffffff;
            break;
        }
        for (unsigned i = 0; i < size * size; ++i) d.pixels[at/4 + i] = color;
        at += size * size * 4;
    }
    RS8Stage stage = {.color = 2, .color1 = 2, .alpha = 2, .alpha1 = 2,
                      .u = 1, .v = 1, .mag = 1, .min = single ? 2 : 1, .mip = mip};
    rs8_set_levels(&stage, __builtin_bit_cast(unsigned, bias), finest);
    if (aniso) stage.min = 2 + aniso;
    stage.v |= glide;
    assert(rs8_address_valid(&stage));
    RS8Packet q = {.version = RS8_VERSION_XRGB, .size = sizeof q, .cards = 1,
        .width = 80, .height = 80, .count = 2, .style = {.cull = 1, .shade = 2, .stage = stage}};
    RS8Target target;
    assert(rs8_target(&target, NULL, 1, &d, &q));
    if (clipped) target.scissor = (RS8Rect){13, 9, 63, 65};
    RS8Vertex v[6];
    RS8PSState ps = {0};
    RS8PSFace extra[2] = {0};
    uint32_t seed = state;
    quad(v, X, Y, SIDE, SIDE, 1);
    state = seed;
    for (unsigned i = 0; i < 6; ++i) {
        bool far = vertical ? v[i].y != Y : v[i].x != X;
        v[i].rw = far ? .125f : 1;
        float u = far ? 4.f : 0.f;
        v[i].u = sampler == 0 ? u : 0.f;
        v[i].u1 = sampler == 1 ? u : 0.f;
        v[i].u2 = sampler == 2 ? u : 0.f;
        v[i].v = v[i].v1 = v[i].v2 = .5f;
        extra[i/3].v[i%3].t[0] = (RS8Color){u, .5f, 0, 1};
    }
    if (pixel) {
        // ps_1_1: tex t0, mov r0, t0
        RS8PSBatch batch = {.position = v, .face = extra, .visible = 2, .capacity = 2};
        RS8PSCode fn = {.size = 5, .code = {66, 0xb00f0000, 1, 0x800f0000, 0xb0e40000}};
        assert(rs8_ps_decode(&ps.program, &fn));
        ps.map[0].face[0] = image;
        ps.map[0].stage = stage;
        for (unsigned i = 0; i < 2; ++i) assert(rs8_ps_coords(&ps, v + i*3, extra + i));
        assert(rs8_ps_enqueue(&target, &ps, &batch));
    } else {
        q.image = image;
        if (sampler) target.next = (RS8Layer){.image = image, .stage = stage};
        if (sampler == 2) target.third = target.next;
        assert(rs8_enqueue(&target, v));
    }
    fail = replay;
    failed = false;
    rs8_flush();
    fail = false;
    assert(failed == replay);
    unsigned errors = 0, seen = 0;
    for (unsigned y = 0; y < SIDE; ++y) for (unsigned x = 0; x < SIDE; ++x) {
        // u in texels = 32k/(64 - 7k/8). Use the other sample in the
        // aligned pair, even when it is outside the quad or the face.
        int k = vertical ? (int)y : (int)x, origin = vertical ? Y : X;
        int other = k + (((k + origin) & 1) ? -1 : 1);
        double span = 2048. / ((64. - .875*k) * (64. - .875*other));
        double raw = log2(span);
        seen |= 1u << (unsigned)(fmax(0, raw) + .5);
        static const unsigned dither[4][4] = {{0,8,2,10},{12,4,14,6},{3,11,1,9},{15,7,13,5}};
        double delta = glide == RS8_MIP_DITHER ? dither[(Y+y)%4][(X+x)%4] / 16. : 0;
        // This projection has a single nonzero derivative. Divide
        // its length by the independently calculated tap count.
        double taps = aniso && span > 1 ? ceil(fmin(aniso, span) - .00001) : 1;
        double lod = fmin(6, fmax(finest, log2(span / taps) + bias + delta));
        unsigned nearest = (unsigned)(lod + (glide ? 0 : .5));
        int expected = single ? (raw + bias > 0 ? 128 : 255) : (int)(31 * (1 + (mip == 3 ? lod : nearest)) + .5);
        if (clipped && (X+x < 13 || Y+y < 9 || X+x >= 63 || Y+y >= 65)) expected = 0;
        unsigned rgb = target.view[0].xrgb[(Y+y)*ND2_GPU_PITCH + X+x];
        for (unsigned j = 0; j < 3; ++j)
            if ((int)(rgb >> (8*j) & 255) != expected) { ++errors; break; }
    }
    printf("RS-GPU perspective mip%s: %u %s %s %s, bias %g finest %u AF %u, %u of %u wrong\n", clipped ? " scissor" : "", sampler,
           vertical ? "Y" : "X", glide == RS8_MIP_DITHER ? "TMU dither" : glide ? "TMU nearest" :
           single ? "min/mag" : mip == 3 ? "linear" : "point", replay ? "replay" : "Metal",
           bias, finest, aniso, errors, SIDE * SIDE);
    assert(seen == 63 && !errors);
    free(d.pixels);
    free(d.gpu);
}

// Extended fixed-function cascades use the same coordinates as pixel
// programs. The last two stages displace an environment lookup. Every
// other strip adds or cancels two texels of vertical step, including
// when the final sampler selects a cube face or a volume slice.
static void mesh_bump_mips(unsigned mode, bool replay)
{
    enum { W = 32, H = 2 };
    unsigned stages = (mode & 1) ? 6 : 4;
    unsigned bump = stages - 2, env = bump + 1;
    bool cancel = mode & 2, cube = (mode >> 2) == 1, volume = (mode >> 2) == 2;
    typedef struct { float x,y,z,w; RS8Color a,b; } Vertex;
    uint8_t *input = calloc(1, MESH8_DATA);
    ND2 d = {.pixels=calloc(1, XPDM_BYTES), .page=mesh_page, .context=input, .gpu=calloc(1, ND2_GPU_BYTES)};
    assert(input && d.pixels && d.gpu && !rs8_pending());
    RS8Packet q = {.op=RS8_VS_DRAW | RS8_D24S8, .version=RS8_VERSION_XRGB,
        .cards=1, .size=sizeof q, .width=W, .height=H,
        .vertices=0x100000, .bytes=4*W*sizeof(Vertex), .stride=sizeof(Vertex), .fvf=3,
        .indices=0x110000, .index_stride=6, .primitive=RS8_SINGLE, .count=2*W,
        .style={.z=1, .write_z=1, .compare_z=8, .shade=2, .cull=1}};
    RS8VSBinding bind = {.program=0x1f0000, .constants=0x1f1000, .layers=stages};
    RS8Transform t = {.width=W, .height=H, .far_z=0x3f800000};
    RS8VSCode *vs = (RS8VSCode *)(input + 0xf0000);
    *vs = (RS8VSCode){.input={4,0x1004,0x2004}, .size=9, .code={
        1,0xc00f0000,0x90e40000, 1,0xe00f0000+bump,0x90e40001, 1,0xe00f0000+env,0x90e40002}};
    RS8PSState s = {0};
    s.program.addressing = stages;
    s.program.phase14 = stages > 4;
    s.program.samples = s.program.coords = (1u << stages) - 1;
    uint32_t *pixels = (uint32_t *)((uint8_t *)d.pixels + XPDM_HEAP);
    for (unsigned j=0; j<stages; ++j) {
        s.map[j].stage = (RS8Stage){.color=2,.color1=2,.alpha=2,.alpha1=2,.min=1,.mag=1,.mip=1,.u=3,.v=3};
        s.map[j].face[0] = (RS8Image){.width=1,.height=1,.levels=1,.format=RS8_8888,
                                      .offset={XPDM_HEAP},.pitch={4}};
    }
    pixels[0] = 0xffffffff;
    pixels[1] = 0;
    pixels[2] = 127;
    s.map[bump].stage.color = RS8_BUMP;
    float step = cube ? .5f : .25f;
    s.map[bump].bump[1] = cancel ? -step : step;
    s.map[bump].face[0] = (RS8Image){.width=1,.height=2,.levels=1,.format=RS8_X8L8V8U8,
                                      .offset={XPDM_HEAP+4},.pitch={4}};
    if (cube) s.cubes = 1u << env;
    if (volume) {
        s.cubes = rs8_volume_bit(env);
        s.map[env].depth = 2;
        s.map[env].address_w = 3;
    }
    for (unsigned f=0; f<(cube ? 6u : 1u); ++f)
        s.map[env].face[f] = (RS8Image){.width=8,.height=8,.levels=2,.format=RS8_8888,
            .offset={XPDM_HEAP+16,XPDM_HEAP+528},.pitch={32,16}};
    for (unsigned i=0; i<144; ++i) pixels[i+4] = i<128 ? 0xffff0000 : 0xff00ff00;
    assert(rs8_legacy_steps(&s) == 0);
    s.map[env].stage.min = 2;
    assert(rs8_legacy_steps(&s) == (1u << bump));
    s.map[env].stage.min = 1;
    s.map[env].stage.mip = 2;
    s.legacy_steps = rs8_legacy_steps(&s);
    assert(s.legacy_steps == 1u << bump);
    uint16_t *ix = (uint16_t *)(input + 0x10000);
    for (unsigned x=0; x<W; ++x) {
        const uint16_t corners[] = {0,1,2,2,1,3};
        for (unsigned i=0; i<6; ++i) ix[6*x+i] = 4*x + corners[i];
        for (unsigned i=0; i<4; ++i) {
            unsigned y = (i/2)*H;
            Vertex *v = (Vertex *)input + 4*x+i;
            *v = (Vertex){.x=(x+(i&1))*2.f/W-1.f, .y=1.f-y*2.f/H, .z=.5f, .w=1,
                          .a={.5f, (x&1) ? (y+.5f)/H : .25f, 0, 1},
                          .b={cube ? 1.f : .25f, cancel ? step*y : 0.f, volume ? .75f : 0.f, 1}};
        }
    }
    // Projection is evaluated per lane. Give the neighbour a smaller
    // divisor so that reading it before division selects the wrong row.
    if (!replay) for (unsigned x=0; x<2; ++x) {
        RS8PSFace f = {0};
        s.projection = (4u << (3*bump)) | (4u << (3*env));
        for (unsigned i=0; i<3; ++i) {
            Vertex *v = (Vertex *)input + 4*x + (i == 2 ? 2 : 0);
            float factor = (i == 2) ? .25f : 2.f;
            f.v[i].t[bump] = (RS8Color){.5f, (i == 2 && x) ? .75f : .25f, 0, 1} * factor;
            f.v[i].t[env] = v->b;
            if (cancel && i == 2) f.v[i].t[env].y = step;
            f.v[i].t[env] *= factor;
        }
        RS8Color color = {1,1,1,1}, weights = {1,0,0,0}, offsets = {1,0,0,1};
        float depth = 0.f;
        assert(rs8_ps_fragment_at((uint8_t *)d.pixels, &s, &f, weights, &color, (RS8Color){0},
                                  false, offsets, &depth, 0));
        assert(color.x == (x == cancel) && color.y == (x != cancel) && color.z == 0.f);
        s.projection = 0;
    }
    RS8Target r;
    assert(rs8_target(&r, NULL, 1, &d, &q));
    assert(rs8_mesh_program(&d, &r, &t, &bind, &s) && rs8_queue.mesh_bytes);
    memset(pixels, 0xee, 148*4);
    RS8Stats before = rs8_stats;
    mesh_error = replay;
    rs8_flush();
    mesh_error = false;
    assert(rs8_stats.replays == before.replays + replay && rs8_stats.refused == before.refused);
    for (unsigned y=0; y<H; ++y) for (unsigned x=0; x<W; ++x) {
        unsigned got = r.view[0].xrgb[y * r.view[0].stride + x] & 0xffffff;
        unsigned want = ((x & 1) != cancel) ? 0x00ff00u : 0xff0000u;
        if (got != want) fprintf(stderr,"Extended bump %u replay %u at %u,%u: %06x expected %06x\n",
                                 mode,replay,x,y,got,want);
        assert(got == want);
    }
    free(input);
    free(d.pixels);
    free(d.gpu);
}

// Adjacent strips use different derivatives. All triangles feed the
// same program, but only every second strip should read the green mip.
static void mesh_dependent_mips(unsigned mode, bool replay)
{
    enum { W = 32, H = 2 };
    typedef struct { float x,y,z,w; RS8Color t[4]; } Vertex;
    uint8_t *input = calloc(1, MESH8_DATA);
    ND2 d = {.pixels=calloc(1, XPDM_BYTES), .page=mesh_page, .context=input, .gpu=calloc(1, ND2_GPU_BYTES)};
    assert(input && d.pixels && d.gpu && !rs8_pending());
    RS8Packet q = {.op=RS8_VS_DRAW | RS8_D24S8, .version=RS8_VERSION_XRGB,
        .cards=1, .size=sizeof q, .width=W, .height=H,
        .vertices=0x100000, .bytes=4*W*sizeof(Vertex), .stride=sizeof(Vertex), .fvf=3,
        .indices=0x110000, .index_stride=6, .primitive=RS8_SINGLE, .count=2*W,
        .style={.z=1, .write_z=1, .compare_z=8, .shade=2, .cull=1}};
    RS8VSBinding bind = {.program=0x1f0000, .constants=0x1f1000, .layers=1};
    RS8Transform t = {.width=W, .height=H, .far_z=0x3f800000};
    RS8VSCode *vs = (RS8VSCode *)(input + 0xf0000);
    *vs = (RS8VSCode){.input={4,0x1004,0x2004,0x3004,0x4004}, .size=15, .code={
        1,0xc00f0000,0x90e40000, 1,0xe00f0000,0x90e40001, 1,0xe00f0001,0x90e40002,
        1,0xe00f0002,0x90e40003, 1,0xe00f0003,0x90e40004}};
    RS8PS20State s = {0};
    uint16_t *pixels = (uint16_t *)((uint8_t *)d.pixels + XPDM_HEAP);
    cube_levels8(pixels);
    dependent_program8(&s, mode, XPDM_HEAP, pixels);
    uint16_t *ix = (uint16_t *)(input + 0x10000);
    for (unsigned x = 0; x < W; ++x) {
        const uint16_t corners[] = {0,1,2,2,1,3};
        for (unsigned i = 0; i < 6; ++i) ix[6*x+i] = 4*x + corners[i];
        for (unsigned i = 0; i < 4; ++i) {
            unsigned y = (i/2) * H;
            Vertex *v = (Vertex *)input + 4*x+i;
            *v = (Vertex){.x=(x+(i&1))*2.f/W-1.f, .y=1.f-y*2.f/H, .z=.5f, .w=1};
            RS8PSUV in = {0};
            dependent_input8(&in, mode, x & 1 ? y : 0);
            memcpy(v->t, in.t, sizeof v->t);
        }
    }
    RS8Target r;
    assert(rs8_target(&r, NULL, 1, &d, &q));
    assert(rs8_mesh_program(&d, &r, &t, &bind, &s.base) && rs8_queue.mesh_bytes);
    memset(pixels, 0xee, 6*176);
    RS8Stats before = rs8_stats;
    mesh_error = replay;
    rs8_flush();
    mesh_error = false;
    assert(rs8_stats.replays == before.replays + replay && rs8_stats.refused == before.refused);
    for (unsigned y = 0; y < H; ++y) for (unsigned x = 0; x < W; ++x) {
        unsigned got = r.view[0].xrgb[y * r.view[0].stride + x] & 0xffffff;
        assert(got == (x & 1 ? 0x00ff00u : 0xff0000u));
    }
    free(input);
    free(d.pixels);
    free(d.gpu);
}

// A short texture span riding on a large wrap offset straddles the
// nearest-mip boundary. Exercise the indexed ps_1_1 cache with either
// winding, equal W and varying W, and striped levels. Red labels the
// level and the other channels record the filtered position.
static void mesh_program_mips(unsigned unit, bool replay)
{
    if (!replay && !rs8_metal_alpha_supported()) return;
    enum { N = 32, C = 8, F = C*C, W = C*N };
    typedef struct { float x, y, z, w, u, v; } Vertex;
    uint8_t *input = calloc(1, MESH8_DATA);
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .page = mesh_page, .context = input,
             .gpu = calloc(1, ND2_GPU_BYTES)};
    ND2 ref = {.pixels = d.pixels, .gpu = calloc(1, ND2_GPU_BYTES)};
    assert(input && d.pixels && d.gpu && ref.gpu && !rs8_pending());
    RS8Packet q = {.op = RS8_VS_DRAW | RS8_D24S8, .version = RS8_VERSION_XRGB,
        .cards = 1, .size = sizeof q, .width = W, .height = W,
        .vertices = 0x100000, .bytes = 3*F*sizeof(Vertex), .stride = sizeof(Vertex), .fvf = 3,
        .indices = 0x110000, .index_stride = 6, .primitive = RS8_SINGLE, .count = F,
        .style = {.z = 1, .write_z = 1, .compare_z = 8, .shade = 2, .cull = 1}};
    RS8VSBinding bind = {.program = 0x1f0000, .constants = 0x1f1000, .layers = 1};
    RS8Transform t = {.width = W, .height = W, .far_z = 0x3f800000};
    RS8VSCode *vs = (RS8VSCode *)(input + 0xf0000);
    *vs = (RS8VSCode){.input = {4, (16<<8)+2}, .size = 6,
        .code = {1, 0xc00f0000, 0x90e40000, 1, 0xe00f0000 + unit, 0x90e40001}};
    RS8PSCode fn = {.size = 5, .code = {66, 0xb00f0000 + unit, 1, 0x800f0000, 0xb0e40000 + unit}};
    RS8PSState ps = {0};
    assert(rs8_ps_decode(&ps.program, &fn));
    RS8Image image = {.width = 64, .height = 64, .format = RS8_8888};
    unsigned at = XPDM_HEAP;
    for (unsigned n = 64; n; n >>= 1) {
        assert(rs8_append_level(&image, at, n*4));
        unsigned color = 0xff000000u | (image.levels << 16);
        for (unsigned j = 0; j < n*n; ++j)
            d.pixels[at/4+j] = color | ((j & 1) ? 0xffff : 0);
        at += n*n*4;
    }
    ps.map[unit].face[0] = image;
    ps.map[unit].stage = (RS8Stage){.u = 1, .v = 1, .min = 2, .mag = 2, .mip = 2};
    uint16_t *ix = (uint16_t *)(input + 0x10000);
    for (unsigned i = 0; i < F; ++i) for (unsigned j = 0; j < 3; ++j) {
        float w = j == 1 && (i & 2) ? 2.f : 1.f;
        float x = (i%C)*N + (j == 1 ? 31 : 1);
        float y = (i/C)*N + (j == 2 ? 31 : 1);
        // The two affine slopes are 42/30 and 43/30 texels per pixel.
        // A neighbouring pair of rounded coordinates can lose this distinction.
        float u = (i & 4 ? 4096.f : -4096.f) + (j == 1 ? (i & 8 ? 43.f : 42.f)/64 : 0.f);
        // Clip half the triangles at near or far Z, retaining the test pixel.
        float z = j == 2 && (i & 16) ? (i & 32 ? -.875f : 2.25f) : .5f;
        ((Vertex *)input)[3*i+j] = (Vertex){(x*2/W-1)*w, (1-y*2/W)*w, z*w, w, u, .5f};
        ix[3*i+j] = 3*i + (j && (i&1) ? 3-j : j);
    }
    RS8Target gpu, cpu;
    assert(rs8_target(&gpu,NULL,1,&d,&q) && rs8_target(&cpu,NULL,1,&ref,&q));
    unsigned cached = rs8_metal_alpha_hits(true);
    assert(rs8_mesh_program(&d, &gpu, &t, &bind, &ps));
    assert(rs8_queue.materials == 1 && rs8_queue.mesh_bytes);
    RS8Queue copy = rs8_queue;
    copy.view[0] = cpu.view[0];
    assert(rs8_mesh_recover(&copy, 0));
    RS8Stats before = rs8_stats;
    mesh_error = replay;
    rs8_flush();
    mesh_error = false;
    assert(rs8_stats.replays == before.replays + replay && rs8_stats.refused == before.refused);
    if (rs8_metal_alpha_supported()) assert(rs8_metal_alpha_hits(true) == cached + 1);
    for (unsigned i = 0; i < F; ++i) {
        if (i & 2) continue;
        unsigned k = (i/C*N+5)*cpu.view[0].stride + i%C*N + 5;
        assert(((cpu.view[0].xrgb[k] >> 16) & 255) == (i & 8 ? 2u : 1u));
    }
    assert(!memcmp(d.gpu, ref.gpu, ND2_GPU_BYTES));
    free(input);
    free(d.pixels);
    free(d.gpu);
    free(ref.gpu);
}

// Two indexed triangles agree on UV along the diagonal, but their
// slopes differ. Each 2x2 quad straddling the edge must extend the
// current face to the helper lanes instead of using its neighbour's UV.
// The lower/right triangle owns samples exactly on x+y=128.
static void mesh_adjacent_mips(void)
{
    enum { W = 128 };
    typedef struct { float x, y, z; uint32_t diffuse; float u, v; } Vertex;
    uint8_t *input = calloc(1, MESH8_DATA);
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .page = mesh_page, .context = input,
             .gpu = calloc(1, ND2_GPU_BYTES)};
    assert(input && d.pixels && d.gpu && !rs8_pending());
    RS8Image image = {.width = 64, .height = 64, .format = RS8_8888};
    unsigned at = XPDM_HEAP;
    for (unsigned n = 64; n; n >>= 1) {
        uint32_t color = 0xff000000u | (image.levels+1)*0x1f1f1fu;
        assert(rs8_append_level(&image, at, n*4));
        for (unsigned j = 0; j < n*n; ++j) d.pixels[at/4+j] = color;
        at += n*n*4;
    }
    RS8Transform t = {.width = W, .height = W, .far_z = 0x3f800000};
    for (unsigned i = 0; i < 4; ++i) t.world[i*5] = t.view[i*5] = t.projection[i*5] = 0x3f800000;
    RS8Packet q = {.version = RS8_VERSION_XRGB, .cards = 1, .size = sizeof q, .width = W, .height = W,
        .vertices = 0x100000, .bytes = 4*sizeof(Vertex), .indices = 0x110000, .index_stride = 6,
        .primitive = RS8_SINGLE, .count = 192, .stride = sizeof(Vertex), .fvf = 0x142, .image = image,
        .style = {.cull = 1, .shade = 2, .z = 1, .write_z = 1, .compare_z = 8,
            .stage = {.color = 2, .color1 = 2, .alpha = 2, .alpha1 = 2,
                      .mip = 2, .u = 1, .v = 1, .mag = 2, .min = 2}}};
    RS8VSBinding bind = {.program = 0x1f0000, .constants = 0x1f1000, .layers = 1};
    RS8VSCode *vs = (RS8VSCode *)(input + 0xf0000);
    *vs = (RS8VSCode){.input = {3, (16 << 8) | 2}, .size = 6,
                      .code = {1, 0xc00f0000, 0x90e40000, 1, 0xe00f0000, 0x90e40001}};
    for (unsigned k = 0; k < 448; ++k) {
        bool close = k & 1, replay = k & 8, program = k & 16;
        bool repeat = k >= 128, aniso = k >= 96 && !repeat;
        bool clipped = k >= 192, vertical = clipped && (k & 32), perspective = k >= 160 && !clipped;
        bool cut_tip = k >= 256, hexagon = k >= 320 && k < 384, depth = k >= 384;
        if (repeat && !replay && !rs8_metal_alpha_supported()) continue;
        q.style.stage.min = aniso ? 6 : 2;
        rs8_set_levels(&q.style.stage, k < 96 && (k & 32) ? 0x3f800000 : 0, k < 96 && (k & 64) ? 2 : 0);
        // 1.375 and 1.5 texels straddle sqrt(2). The wider pair is
        // 0.25 and 4 texels, requiring mip levels zero and two.
        float a = close ? 2.75f : .5f, b = close ? 3.f : 8.f;
        // Parallel dU/dx, dU/dy. The far triangle needs mip 1
        // when its length is 6*sqrt(2) texels and AF is limited to 4.
        if (aniso && !close) b = 12.f;
        Vertex v[] = {{-1,1,.5f,~0u,-a,0}, {1,1,.5f,~0u,0,0},
                      {-1,-1,.5f,~0u,0,0}, {1,-1,.5f,~0u,b,0}};
        // At a large repeat, rounding two interpolated values before
        // subtraction can move the footprint across sqrt(2). Widening
        // the viewport coverage keeps dU/dy as the largest derivative.
        if (clipped) {
            // Clip at the two remote corners, at the tip or at all
            // three corners. Finally combine a tip cut with near/far Z.
            // Keep the UV slope constant across the new diagonal.
            float origin = k & 2 ? -48.f : 48.f;
            float end = origin + (close ? 5.65705f : 5.65665f);
            assert(((end-origin)*64.0/(2*W) > sqrt(2.0)) == close);
            t.projection[10] = t.projection[15] = 0x3f800000;
            t.projection[11] = 0;
            vs->input[0] = 3;
            q.fvf = 0x142;
            float tip = cut_tip ? -2.75f : -1.5f, side = hexagon ? 2.f : cut_tip ? 1.375f : 1.75f;
            v[0] = (Vertex){tip,0,.5f,~0u,origin,0};
            v[1] = (Vertex){tip+4,side,.5f,~0u,end,0};
            v[2] = (Vertex){tip+4,-side,.5f,~0u,end,0};
            if (depth) v[0].z = k & 2 ? 1.5f : -.5f;
            if (vertical) for (unsigned i = 0; i < 3; ++i) {
                float x = v[i].x;
                v[i].x = v[i].y;
                v[i].y = -x;
            }
        } else if (perspective) {
            // Left W=1, right W=1/2. In a pair beginning at even x,
            // U(x) = origin + span * 2x/(W+x). Put the pair 32..33
            // either side of the level boundary, using the rounded
            // vertex coordinates for the independent double reference.
            float origin = k & 2 ? -48.f : 48.f;
            float end = origin + (close ? 2.22357f : 2.22347f);
            t.projection[10] = 0x3f000000;
            t.projection[11] = 0x3f800000;
            t.projection[15] = 0;
            vs->input[0] = 4;
            q.fvf = program ? 3 : 0x142;
            for (unsigned i = 0; i < 4; ++i) {
                float w = i & 1 ? .5f : 1.f;
                v[i].x *= w;
                v[i].y *= w;
                v[i].z = program ? .5f*w : w;
                if (program) memcpy(&v[i].diffuse, &w, sizeof w);
                v[i].u = i & 1 ? end : origin;
            }
            assert(((end-origin)*128.0*W/(160*161) > sqrt(2.0)) == close);
        } else if (repeat) {
            float origin = k & 2 ? -48.f : 48.f;
            for (unsigned i = 0; i < 4; ++i) {
                v[i].u = origin;
                if (close) v[i].x *= 1.5f;
            }
            v[0].u -= 2.82835f;
            v[3].u += 2.82851f;
            assert((origin - v[0].u)*64.0/W < sqrt(2.0));
            assert((v[3].u - origin)*64.0/W > sqrt(2.0));
        }
        uint16_t ix[192*3] = {0,1,2,2,1,3};
        if (clipped) {
            ix[3] = ix[4] = ix[5] = 0;
            if (k & 2) { ix[0] = 1; ix[1] = 0; }
        } else if (k & 2) { ix[3] = 1; ix[4] = 3; ix[5] = 2; }
        memcpy(input, v, sizeof v);
        memcpy(input+0x10000, ix, sizeof ix);
        q.op = (program ? RS8_VS_DRAW : RS8_MODEL) | (k & 4 ? RS8_D24S8 : 0);
        RS8Target r;
        assert(rs8_target(&r, NULL, 1, &d, &q));
        RS8View view = r.view[0];
        memset(view.xrgb, 0, W*view.stride*4);
        if (clipped) {
            if (k & 4) memset(view.d24s8, 0x5a, W*view.stride*4);
            else memset(view.depth, 0x5a, W*view.stride*2);
        }
        RS8Stats before = rs8_stats;
        mesh_error = replay;
        assert(rs8_mesh_triangles(&d, &r, &t, program ? &bind : NULL));
        rs8_flush();
        mesh_error = false;
        assert(rs8_stats.refused == before.refused && rs8_stats.replays == before.replays + replay);
        for (unsigned y = 0; y < W; ++y) for (unsigned x = 0; x < W; ++x) {
            unsigned level = x+y < W ? 0 : close ? 1 : 2;
            if ((k & 32) && (close || x+y >= W)) ++level;
            if (k & 64) level = 2;
            if (aniso) level = x+y >= W && !close;
            if (clipped) {
                int along = (vertical ? y : x) + (cut_tip ? 112 : 32), across = (int)(vertical ? x : y) - 64;
                int rise = (hexagon ? 16 : cut_tip ? 11 : 14) * along;
                // Both slanted edges of the right-facing wedge are
                // left edges. After rotation only the left one is.
                unsigned at = y*view.stride+x;
                if ((depth && along < 128) || rise < -32*across || rise < 32*across + vertical) {
                    if (k & 4) assert(view.d24s8[at] == 0x5a5a5a5a);
                    else assert(view.depth[at] == 0x5a5a);
                    assert(!view.xrgb[y*view.stride+x]);
                    continue;
                }
                // The near or far plane cuts exactly at along=128.
                // Check depth independently of the selected texture.
                float z = depth ? (along-128)*(1.f/256.f) : .5f;
                if (k & 2) z = 1.f - z;
                if (k & 4) {
                    assert((view.d24s8[at] & 255) == 0x5a);
                    assert(abs((int)(view.d24s8[at] >> 8) - (int)rs8_z24(z)) <= 1);
                } else assert(abs((int)view.depth[at] - (int)rs8_z(z)) <= 1);
                level = close;
            } else if (perspective) {
                double t0 = W + (x & ~1u);
                double length = (v[1].u - v[0].u)*128.0*W/(t0*(t0+1));
                level = length > sqrt(2.0);
            } else if (repeat) level = close ? 2*x+3*y >= 320 : x+y >= W;
            assert(view.xrgb[y*view.stride+x] == (level+1)*0x1f1f1fu);
        }
    }
    free(input);
    free(d.pixels);
    free(d.gpu);
}

enum { POLE_PS14, POLE_PS20, POLE_CROSS, POLE_DIFFUSE, POLE_SECONDARY, POLE_PROGRAMS };

static void mesh_pole_program(RS8PS20State *wide, unsigned shader)
{
    RS8PSState *ps = &wide->base;
    if (shader == POLE_PS14) {
        RS8PS14Code fn = {.size = 4, .code = {RS8_PS14,66,0x800f0000,0xb0e40000}};
        assert(rs8_ps14_decode(&ps->program, &fn));
        return;
    }
    RS8PS20Info info;
    if (shader == POLE_PS20) {
        RS8PS20Code fn = {.size=13, .code={
            0x0200001f,0x80000000,0xb00f0000, 0x0200001f,0x90000000,0xa00f0800,
            0x03000042,0x800f0000,0xb0e40000,0xa0e40800, 0x02000001,0x800f0800,0x80e40000}};
        assert(rs8_ps20_decode(&info, wide->inst, &fn));
    } else if (shader == POLE_CROSS) {
        // DSY(DSX(U)) must be zero on this axis-aligned ramp.
        // This also consumes the diagonally opposite helper lane.
        const unsigned cross[] = {
            0x0200001f,0x80000000,0xb00f0000,
            0x0200005b,0x800f0000,0xb0e40000,
            0x0200005c,0x800f0001,0x80e40000,
            0x02000023,0x800f0001,0x80e40001,
            0x03000002,0x800f0800,0xa0e40000,0x81000001};
        assert(rs8_ps20_stream(&info, wide->inst, cross, sizeof cross / 4, 2));
        wide->constants[0] = (RS8Color)1.f;
    } else {
        // Absolute derivative of v0.r or v1.r along the chosen axis.
        unsigned secondary = shader == POLE_SECONDARY;
        const unsigned slope[] = {
            0x0200001f,0x80000000,0x900f0000 + secondary,
            0x0200005b,0x800f0000,0x90e40000 + secondary,
            0x0200005c,0x800f0001,0x90e40000 + secondary,
            0x03000002,0x800f0002,0x80e40000,0x80e40001,
            0x02000023,0x800f0002,0x80e40002,
            0x02000001,0x800f0800,0x80000002};
        assert(rs8_ps20_stream(&info, wide->inst, slope, sizeof slope / 4, 2));
    }
    if (shader >= POLE_CROSS) assert(info.dependent == RS8_PS2A_QUAD);
    wide->helpers = info.dependent;
    wide->outputs = info.outputs;
    ps->model20 = 1;
    ps->program.count = info.count;
    ps->program.coords = info.coords;
    ps->program.samples = info.samples;
}

// Along the chosen axis, interpolate U with a slope of
// four texels at the centre. An adjacent helper at RHW == 0 or -2
// must use the local slope (mip 2). At RHW == 1/2 the actual finite
// difference is eight texels (mip 3). Include both quad parities,
// both windings, a constant-W control and both shader models.
static void mesh_helper_poles(unsigned shader, bool replay, unsigned samples)
{
    enum { C = 16, N = 8, W = C*N, F = C*C };
    uint8_t *input = calloc(1, MESH8_DATA);
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .page = mesh_page, .context = input,
             .gpu = calloc(samples, ND2_GPU_BYTES), .gpu_capacity = samples};
    assert(input && d.pixels && d.gpu && !rs8_pending());
    RS8Packet q = {.op = RS8_VS_DRAW, .version = RS8_VERSION_XRGB, .cards = 1,
        .size = sizeof q, .width = W, .height = W, .stride = 24, .fvf = 3,
        .vertices = 0x100000, .bytes = 3*F*24, .indices = 0x110000, .index_stride = 6,
        .primitive = RS8_SINGLE, .count = F, .style = {.shade = 2, .cull = 1}};
    RS8VSBinding bind = {.program = 0x1f0000, .constants = 0x1f1000, .layers = 1};
    RS8VSCode *vs = (RS8VSCode *)(input + 0xf0000);
    *vs = (RS8VSCode){.input = {4,(16<<8)+2}, .size = 6, .code = {
        1,0xc00f0000,0x90e40000, 1,0xe00f0000,0x90e40001}};
    RS8Transform t = {.width = W, .height = W, .far_z = 0x3f800000};
    bool color = shader == POLE_DIFFUSE || shader == POLE_SECONDARY;
    if (color) {
        q.style.shade = RS8_SHADE_PERSPECTIVE;
        vs->code[4] = shader == POLE_DIFFUSE ? 0xd00f0000 : 0xd00f0001;
    }
    uint16_t *ix = (uint16_t *)(input + 0x10000);
    unsigned px[F], py[F], expected[F];
    for (unsigned i = 0; i < F; ++i) {
        unsigned mode = (i >> 3) & 3;
        bool vertical = i & 4;
        px[i] = (i%C)*N + 4 - (i & 1);
        py[i] = (i/C)*N + 4 - ((i>>1) & 1);
        expected[i] = shader == POLE_CROSS ? 0xffffff : (mode == 2 ? 4 : 3)*0x1f1f1fu;
        // The colour ramp runs from 0 to 1. Its slopes are 2/3,
        // 4/5, 2/3 and 1/2 after perspective division.
        if (color) expected[i] = (mode == 1 ? 204u : mode == 3 ? 128u : 170u)*0x010101u;
        // At distance h into the pair, RHW = 1 - s*h, where
        // s = 1, 3, 1/2 or 0. The numerator U*RHW = h/16.
        for (unsigned j = 0; j < 3; ++j) {
            float h = j ? (mode == 0 ? .5f : mode == 1 ? .25f : 1.f) :
                          (mode == 2 ? -2.f : -1.f);
            float w = mode == 3 ? 1.f : mode == 1 ? (j ? 4.f : .25f) : (j ? 2.f : .5f);
            float side = j == 1 ? -2.f : j == 2 ? 2.f : 0.f;
            float x = px[i] + (vertical ? side : (i & 1 ? -h : h));
            float y = py[i] + (!vertical ? side : (i & 2 ? -h : h));
            float *v = (float *)(input + (3*i+j)*24);
            v[0] = (x*2/W-1)*w;
            v[1] = (1-y*2/W)*w;
            v[2] = .25f*w;
            v[3] = w;
            v[4] = color ? j != 0 : h*w/16.f;
            v[5] = .5f;
            ix[3*i+j] = 3*i + (j && (i&32) ? 3-j : j);
        }
    }
    RS8PS20State wide = {0};
    RS8PSState *ps = &wide.base;
    mesh_pole_program(&wide, shader);
    if (ps->program.samples) {
        RS8Image *im = ps->map[0].face;
        *im = (RS8Image){.width = 64, .height = 1, .format = RS8_8888};
        ps->map[0].stage = (RS8Stage){.u = 1, .v = 1, .min = 1, .mag = 1, .mip = 2};
        unsigned at = XPDM_HEAP;
        for (unsigned n = 64; n; n >>= 1) {
            assert(rs8_append_level(im, at, n*4));
            for (unsigned j = 0; j < n; ++j) d.pixels[at/4+j] = 0xff000000u | im->levels*0x1f1f1fu;
            at += n*4;
        }
    }
    RS8Target target;
    assert(rs8_target(&target, NULL, 1, &d, &q));
    if (samples > 1)
        target.aa = (samples == 2 ? RS8_AA2 : RS8_AA4) | (((1u << samples)-1u) << RS8_AA_SHIFT);
    RS8Stats before = rs8_stats;
    assert(rs8_mesh_program(&d, &target, &t, &bind, ps));
    memset(input, 0xcc, MESH8_DATA);
    mesh_error = replay;
    rs8_flush();
    mesh_error = false;
    assert(rs8_stats.refused == before.refused && rs8_stats.replays == before.replays + replay*samples);
    assert(rs8_stats.metal == before.metal + (replay ? 0 : F*samples));
    for (unsigned k = 0; k < samples; ++k) {
        RS8View view = rs8_sample_view(target.view[0], k);
        RS8Offset p = rs8_offset(samples-1+k);
        for (unsigned i = 0; i < F; ++i) {
            // Only the steepest triangle ends within the coverage
            // pattern. The right/bottom edge is excluded on equality.
            int d = i & 4 ? p.y : p.x;
            bool reverse = i & 4 ? i & 2 : i & 1;
            bool covered = ((i >> 3) & 3) != 1 || (reverse ? d >= -64 : d < 64);
            uint32_t want = covered ? expected[i] : 0;
            uint32_t value = view.xrgb[py[i]*view.stride+px[i]];
            if (value != want)
                fprintf(stderr, "pole shader=%u replay=%u %ux sample=%u i=%u at %u,%u: %06x expected %06x\n",
                        shader, replay, samples, k, i, px[i], py[i], value, want);
            assert(value == want);
        }
    }
    free(input);
    free(d.pixels);
    free(d.gpu);
}
