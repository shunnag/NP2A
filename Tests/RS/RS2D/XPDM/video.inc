/* HwVidStartIO cases shared only by the isolated XPDM build.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#ifdef RS_XPDM_GPU
// The integrated driver never opens WDM board handles. Keep the
// ordinary 2D desktop available on hosts without the render extension.
case TEST_QUERY: {
    if (length || p->OutputBufferLength != sizeof(ULONG)) return ERROR_INVALID_PARAMETER;
    *(ULONG *)out = VideoPortReadRegisterUlong(a->control + 20) == 0x31554752u;
    p->StatusBlock->Information = sizeof(ULONG);
    return NO_ERROR;
}
case TEST_BEGIN8: {
    const RS3DMode *m = in;
    if (!a->screen || !m || length != sizeof(*m) || p->OutputBufferLength ||
        !m->width || !m->height) return ERROR_INVALID_PARAMETER;
    if (m->width > 1024 || m->height > 768) {
#ifdef RS_XPDM_DDI9
        // A window client can extend beyond either edge of the desktop.
        // This query probes the renderer. It does not set a video mode.
        if (m->width > ND2_WINDOW_COLUMNS || m->height > ND2_WINDOW_ROWS ||
            !nd2_features6(VideoPortReadRegisterUlong(a->control + ND2_GPU_FEATURES6 / 4),
                           ND2_TALL_TARGETS | ND2_LARGE_TARGETS)) return ERROR_INVALID_PARAMETER;
#else
        return ERROR_INVALID_PARAMETER;
#endif
    }
    return VideoPortReadRegisterUlong(a->control + 20) == 0x31554752u ? NO_ERROR : ERROR_DEV_NOT_EXIST;
}
case TEST_END:
    return length || p->OutputBufferLength ? ERROR_INVALID_PARAMETER : NO_ERROR;
#else
#ifdef RS_XPDM_DX8
case TEST_BEGIN8: {
    const RS3DMode *m = in;
    if (!a->screen || !m || length != sizeof(*m) || p->OutputBufferLength)
        return ERROR_INVALID_PARAMETER;
    if (begin_cards(&a->cards, m->width, m->height)) return NO_ERROR;
    finish_cards(&a->cards);
    return ERROR_GEN_FAILURE;
}
#endif
case TEST_SCENE: {
    if (!a->screen || p->OutputBufferLength) return ERROR_INVALID_PARAMETER;
    if (show_frame(&a->cards, in, length, a->screen, a->control)) return NO_ERROR;
    finish_cards(&a->cards);
    return ERROR_GEN_FAILURE;
}
case TEST_END: {
    if (length || p->OutputBufferLength) return ERROR_INVALID_PARAMETER;
    finish_cards(&a->cards);
    return NO_ERROR;
}
case TEST_QUERY: {
    if (length || p->OutputBufferLength != sizeof(ULONG)) return ERROR_INVALID_PARAMETER;
    *(ULONG *)out = check_cards(&a->cards);
    xpdm_report(XP_QUERY, *(ULONG *)out);
    p->StatusBlock->Information = sizeof(ULONG);
    return NO_ERROR;
}
#endif
case IOCTL_VIDEO_SHARE_VIDEO_MEMORY: {
    VIDEO_SHARE_MEMORY *q = in;
    VIDEO_SHARE_MEMORY_INFORMATION *reply = out;
    if (length < sizeof(*q) || p->OutputBufferLength < sizeof(*reply) || !q->ProcessHandle ||
        q->ViewSize != adapter_bytes(a) || q->ViewOffset || q->RequestedVirtualAddress)
        return ERROR_INVALID_PARAMETER;
    HANDLE process = q->ProcessHandle;
    ULONG pid = process_id(process);
    if (!pid) return ERROR_INVALID_PARAMETER;
    for (unsigned i = 0; i < 16; ++i)
        if (!a->shares[i].addr) {
            PVOID addr = process;
            PHYSICAL_ADDRESS phys = {0};
            phys.LowPart = FB;
            ULONG size = adapter_bytes(a), space = VIDEO_MEMORY_SPACE_USER_MODE;
            status = VideoPortMapMemory(a, phys, &size, &space, &addr);
            if (status != NO_ERROR) return status;
            if (!addr || size != adapter_bytes(a) || ((ULONG_PTR)addr > 0x80000000u - adapter_bytes(a)) ||
                (space & VIDEO_MEMORY_SPACE_IO)) {
                if (addr) VideoPortUnmapMemory(a, addr, process);
                return ERROR_INVALID_PARAMETER;
            }
            a->shares[i].addr = addr;
            a->shares[i].process = pid;
            reply->SharedViewSize = size;
            reply->SharedViewOffset = 0;
            reply->VirtualAddress = addr;
            p->StatusBlock->Information = sizeof(*reply);
            return NO_ERROR;
        }
    return ERROR_BUSY;
}
case IOCTL_VIDEO_UNSHARE_VIDEO_MEMORY: {
    VIDEO_SHARE_MEMORY *q = in;
    if (length < sizeof(*q) || !q->RequestedVirtualAddress || !q->ProcessHandle)
        return ERROR_INVALID_PARAMETER;
    ULONG pid = process_id(q->ProcessHandle);
    if (!pid) return ERROR_INVALID_PARAMETER;
    for (unsigned i = 0; i < 16; i++)
        if (a->shares[i].addr == q->RequestedVirtualAddress && a->shares[i].process == pid) {
            status = VideoPortUnmapMemory(a, a->shares[i].addr, q->ProcessHandle);
            if (status == NO_ERROR) a->shares[i].addr = NULL;
            return status;
        }
    return ERROR_INVALID_PARAMETER;
}
