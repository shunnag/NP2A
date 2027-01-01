// Swap chain and device recovery shared between the Win32 DLLs.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// A zero width keeps the current swap chain unless Direct3D reports loss.
static BOOL prepare_device(unsigned width, unsigned height)
{
    if (!g.dev || g.locked || g.resetting) return FALSE;
#ifdef RS_GLIDE3
    if (g.aux_detached && !g.lost) return FALSE;
#endif
    // A minimized game can stop calling Present. Check before a
    // scene, clear or LFB transfer, even if no swap reported loss.
    // Only the creating thread may test and reset a D3D8 device.
    if (!width && !g.lost && g.scene) return TRUE;
    if (GetCurrentThreadId() != g.device_thread) return !width && !g.lost;
    HRESULT hr = IDirect3DDevice8_TestCooperativeLevel(g.dev);
    if (!width && !g.lost && SUCCEEDED(hr)) return TRUE;
    invalidate_linear();
#ifdef RS_GLIDE3
    // D3D_OK only covers the swap chain. If the adapter did not accept
    // its new page layout, retry that step without another Reset.
    if (g.restore_pending && !width && SUCCEEDED(hr)) goto restore_page;
#endif
    if (hr == D3DERR_DEVICENOTRESET || (width && SUCCEEDED(hr))) {
        g.scene = FALSE;
        g.used = 0;
#ifdef RS_GLIDE3
        g.restore_pending = FALSE;
        release_buffers3();
#endif
#ifdef RS_GLIDE21
        release_linear21();
#endif
        free_programs();
        // Reset can send window messages synchronously. Block a
        // nested draw or swap until it returns, and keep the original
        // presentation parameters if the runtime suggests a retry.
        D3DPRESENT_PARAMETERS pp = g.pp;
        if (width) {
            pp.BackBufferWidth = width;
            pp.BackBufferHeight = height;
        }
        g.lost = g.resetting = TRUE;
        hr = IDirect3DDevice8_Reset(g.dev, &pp);
        g.resetting = FALSE;
        if (SUCCEEDED(hr)) {
#ifdef RS_GLIDE3
            // Reset may rewrite pp. Commit the requested dimensions only
            // once the driver has created a new windowed back buffer.
            if (width) {
                g.pp.BackBufferWidth = g.state.width = g.state.right = width;
                g.pp.BackBufferHeight = g.state.height = g.state.bottom = height;
                g.state.left = g.state.top = 0;
                g.state.transform.x = g.state.transform.y = 0;
                g.state.transform.width = width;
                g.state.transform.height = height;
            }
            g.aux_detached = FALSE;
restore_page:
            g.resetting = TRUE;
            g.restore_pending = (g.rgba || g.argb1555 || g.samples) && !enable_special_page();
            if (g.restore_pending) {
                g.resetting = FALSE;
                return FALSE;
            }
#endif
            g.page = g.swap_phase = 0;
            g.timing = virtual_screen() && rs8_glide_beam_valid(display_query(RS8_GLIDE_BEAM_QUERY));
#ifdef RS_GLIDE3
            if (g.pp.Windowed) g.timing = FALSE;
#endif
            g.rotation = g.raw_writes = 0;
            g.stats_incomplete = FALSE;
            g.pixel_stats = g.timing && display_query(RS8_GLIDE_STATS_ON) == RS8_GLIDE_STATS_REPLY;
#ifdef RS_GLIDE3
            open_stipple();
            g.swap_history = g.timing && display_query(RS8_GLIDE_HISTORY_ON) == RS8_GLIDE_HISTORY_REPLY;
#endif
            g.pages = g.pp.SwapEffect == D3DSWAPEFFECT_FLIP && g.timing &&
                      display_query(RS8_GLIDE_PAGE_QUERY) == RS8_GLIDE_PAGE_REPLY;
            if (!g.pages) g.state.front = FALSE;
#if defined(RS_GLIDE21) || defined(RS_GLIDE3)
            if (g.video_filter && virtual_screen()) display_query(ND2_FILTER_ON);
#endif
        }
        if (SUCCEEDED(hr) && g.gamma_changed)
            IDirect3DDevice8_SetGammaRamp(g.dev, 0, &g.current_gamma);
#ifdef RS_GLIDE3
        // Keep nested draws out through the display queries and gamma upload.
        g.resetting = FALSE;
#endif
    }
    if (!success(hr)) return FALSE;
#ifdef RS_GLIDE3
    if (g.aux_detached) return FALSE;
#endif
    g.lost = FALSE;
    g.dirty = TRUE;
    g.combine.inputs = 0;
    return TRUE;
}

static BOOL available(void)
{
    return prepare_device(0, 0);
}
