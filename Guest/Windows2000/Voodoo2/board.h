/* Hardware programming shared by RS3D and the isolated NT5 display tests.
 * The caller owns a started board. A windowed surface must stay hidden
 * from scanout and be read only after its queue has drained.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once
enum {
    STATUS_REG = 0, COLOR_PATH = 0x104, FBZ = 0x110, LFB_MODE = 0x114,
    CLIP_X = 0x118, CLIP_Y = 0x11c, FILL = 0x124, SWAP = 0x128, ZA = 0x130,
    COLOR1 = 0x148, CMD_BASE = 0x1e0, CMD_BUMP = 0x1e4, CMD_READ = 0x1e8, CMD_MIN = 0x1ec,
    CMD_MAX = 0x1f0, CMD_DEPTH = 0x1f4, CMD_HOLES = 0x1f8, DIM = 0x20c,
    INIT0 = 0x210, INIT1 = 0x214, INIT2 = 0x218, INIT6 = 0x248, INIT7 = 0x24c,
    TMU_MODE = 0xb00, TMU_BASE = 0xb0c, TMU_INIT1 = 0xb20, TEX = 0x800000,
    VERTEX_RGB = 1u << 28, TEXTURE_RGB = (1u << 28) | (1u << 27) | 1,
    MANUAL = 0x700, FIFO = 0x200000, LFB = 0x400000, RING = 0x3c0000,
    OUTPUT = 0x1a000, RESET_BOTH = 6, VIDEO_RESET = 0x100, INTERLEAVE = 1 << 23,
    SYNC_PAIR = 3 << 9, SWAP_PENDING = 7 << 28
};

static void put(Board *b, ULONG reg, ULONG value)
{
    WRITE_REGISTER_ULONG(b->words + reg / 4, value);
}

static ULONG get(Board *b, ULONG reg)
{
    return READ_REGISTER_ULONG(b->words + reg / 4);
}

static void leave_display(Board *b)
{
    if (!b->configured) return;
    // Disconnect snooping before changing the pins on either board.
    if (select_board(b, INIT)) {
        put(b, INIT0, RESET_BOTH);
        put(b, INIT7, 0);
        put(b, INIT1, VIDEO_RESET);
        select_board(b, 0);
    }
    b->configured = FALSE;
    b->cursor = 0;
}

static NTSTATUS mode(Board *b, const RS3DMode *m, BOOLEAN windowed)
{
    unsigned w = m->width, h = m->height, pair = b->count == 2;
    if (!((w == 640 && h == 480) || (w == 800 && h == 600) ||
          (pair && w == 1024 && h == 768))) return STATUS_INVALID_PARAMETER;
    if (b->configured) return STATUS_INVALID_DEVICE_STATE;
    if (!select_board(b, INIT | (b->role ? SLAVE : 0))) return STATUS_IO_DEVICE_ERROR;
    b->configured = TRUE;
    b->width = w;
    b->height = h;
    b->uploaded = FALSE;
    // Reserved space is measured in 4 KiB pages, including the padding
    // of the final tile. All three surfaces must fit below the ring.
    unsigned tiles = (w + 63) / 64;
    unsigned pages = tiles * (pair ? (h/2 + 32)/32 : (h + 31)/32);
    put(b, INIT0, RESET_BOTH);
    put(b, INIT7, 0);
    put(b, INIT1, VIDEO_RESET);
    put(b, DIM, (h << 16) | (w-1));
    put(b, INIT2, (pages << 11) | (pair ? SYNC_PAIR : 0));
    put(b, INIT6, b->role ? 0 : MASTER);
    put(b, INIT1, ((tiles & 15) << 4) | ((tiles >> 4) << 24) |
                  (pair ? INTERLEAVE : 0) | (b->role ? 0 : OUTPUT));
    put(b, INIT0, 0); // stay on the desktop until a frame has been submitted
    // Program the read buffer before enabling command FIFO mode.
    // Only the display tests read the still-hidden back buffer.
    put(b, LFB_MODE, windowed ? 64 : 0);
    put(b, CLIP_X, w);
    put(b, CLIP_Y, h);
    put(b, COLOR_PATH, VERTEX_RGB);
    put(b, FBZ, 0x4631); // clipped back RGB + unsigned Z, less, update both
    put(b, ZA, 65535);
    put(b, CMD_BASE, (1023u << 16) | (RING >> 12));
    put(b, CMD_READ, RING);
    put(b, CMD_MIN, RING-4);
    put(b, CMD_MAX, RING-4);
    put(b, CMD_DEPTH, 0);
    put(b, CMD_HOLES, 0);
    put(b, INIT7, MANUAL);
    b->cursor = 0;
    if ((get(b, INIT7) & MANUAL) != MANUAL ||
        (b->role && !select_board(b, INIT | SLAVE | SNOOP | PRIMARY))) {
        leave_display(b);
        return STATUS_IO_DEVICE_ERROR;
    }
    return STATUS_SUCCESS;
}

static void emit(Board *b, ULONG value)
{
    put(b, FIFO + b->cursor++ * 4, value);
}

static void reg_packet(Board *b, unsigned reg, ULONG value)
{
    emit(b, (1u << 16) | (reg << 1) | 1);
    emit(b, value);
}

static BOOLEAN idle(Board *b)
{
    return !(get(b, STATUS_REG) & SWAP_PENDING) && !get(b, CMD_DEPTH) && !get(b, CMD_HOLES);
}

// For nonnegative IEEE binary32, unsigned comparisons give the same
// order. Reject negative, NaN, infinity and off-screen coordinates.
// Do not use floating point in the Windows 2000 kernel.
static BOOLEAN position_ok(const Board *b, ULONG x, ULONG y, ULONG z)
{
    ULONG xmax = b->width == 640 ? 0x44200000u : b->width == 800 ? 0x44480000u : 0x44800000u;
    ULONG ymax = b->height == 480 ? 0x43f00000u : b->height == 600 ? 0x44160000u : 0x44400000u;
    return x <= xmax && y <= ymax && z <= 0x477fff00u;
}

// Only the driver emits control flow. A fullscreen flip delays the
// return jump until retrace. Off-screen work can retire immediately.
static NTSTATUS publish(Board *b, BOOLEAN flip)
{
    _Static_assert(4 + 22*RS3D_MAX_TRIANGLES + 2 + 1 <= (0x400000 - RING)/4, "scene exceeds FIFO");
    if (flip) reg_packet(b, SWAP, 1);
    emit(b, (RING << 4) | 0x18);
    put(b, CMD_BUMP, b->cursor);
    ULONG read = get(b, CMD_READ);
    if (read == RING || (flip && read == RING + 4*(b->cursor-1))) return STATUS_SUCCESS;
    return STATUS_IO_DEVICE_ERROR;
}

// Register-only transactions must not be mistaken for a completed frame
// when RS3D_READY decides whether to switch away from the desktop.
static NTSTATUS apply_registers(Board *b)
{
    NTSTATUS status = publish(b, FALSE);
    b->cursor = 0;
    if (!NT_SUCCESS(status) || !idle(b)) return STATUS_IO_DEVICE_ERROR;
    return STATUS_SUCCESS;
}

static inline NTSTATUS upload(Board *b, const RS3DTexture *tex)
{
    if (!idle(b)) return STATUS_DEVICE_BUSY;
    if (get(b, CMD_READ) != RING) return STATUS_IO_DEVICE_ERROR;
    if (!b->uploaded) {
        b->cursor = 0;
        // TMU0 only. Level zero RGB565, replace, perspective, bilinear
        // at both minification and magnification, wrap S and T.
        reg_packet(b, TMU_INIT1, 0);
        reg_packet(b, TMU_MODE, (1u << 18) | (1u << 12) | (10u << 8) | 7u);
        reg_packet(b, TMU_BASE, 0);
        NTSTATUS status = apply_registers(b);
        if (!NT_SUCCESS(status)) return status;
    }
    // Level zero is one contiguous PCI aperture. Order the whole
    // upload before the FIFO notification, with a single HAL call.
    WRITE_REGISTER_BUFFER_ULONG(b->words + TEX / 4, (PULONG)tex->pair, sizeof(tex->pair) / sizeof(ULONG));
    b->uploaded = TRUE;
    return STATUS_SUCCESS;
}

static NTSTATUS begin_frame(Board *b, ULONG background, ULONG path)
{
    if (!idle(b)) return STATUS_DEVICE_BUSY;
    if (get(b, CMD_READ) != RING) return STATUS_IO_DEVICE_ERROR;
    b->cursor = 0;
    if (get(b, COLOR_PATH) != path) {
        reg_packet(b, COLOR_PATH, path);
        NTSTATUS status = apply_registers(b);
        if (!NT_SUCCESS(status) || get(b, COLOR_PATH) != path) return STATUS_IO_DEVICE_ERROR;
    }
    reg_packet(b, COLOR1, background);
    reg_packet(b, FILL, 0);
    return STATUS_SUCCESS;
}

// Packet 3 has a four-bit vertex count. In independent mode the board
// restarts setup at every third vertex, so a single transfer can carry
// five triangles without changing vertex order, winding or attributes.
static void triangle_list(Board *b, const void *vertices, ULONG n, ULONG format, ULONG words)
{
    const UCHAR *src = vertices;
    while (n) {
        ULONG batch = n > 5 ? 5 : n;
        ULONG length = batch * words;
        emit(b, format | (batch * 3u << 6) | 3u);
        WRITE_REGISTER_BUFFER_ULONG(b->words + FIFO / 4 + b->cursor, (PULONG)src, length);
        b->cursor += length;
        src += length * sizeof(ULONG);
        n -= batch;
    }
}

static NTSTATUS submit(Board *b, const RS3DScene *s, unsigned bytes, BOOLEAN windowed)
{
    if (bytes < RS3D_BYTES(0) || s->triangles > RS3D_MAX_TRIANGLES ||
        bytes != RS3D_BYTES(s->triangles)) return STATUS_INVALID_PARAMETER;
    for (ULONG j = 0; j < s->triangles * 3; ++j) {
        const RS3DVertex *v = s->v+j;
        if (!position_ok(b, v->x, v->y, v->z)) return STATUS_INVALID_PARAMETER;
    }
    NTSTATUS status = begin_frame(b, s->background, VERTEX_RGB);
    if (!NT_SUCCESS(status)) return status;
    _Static_assert(3 * sizeof(RS3DVertex) == 12 * sizeof(ULONG), "type 3 vertex layout");
    triangle_list(b, s->v, s->triangles, (1u << 28) | (1u << 12) | (1u << 10), 12);
    return publish(b, !windowed);
}

static inline BOOLEAN texcoord_ok(ULONG rw, ULONG s, ULONG t)
{
    return rw >= 0x3b800000u && rw <= 0x3fc00000u &&
           (s & 0x7fffffffu) <= 0x44800000u && (t & 0x7fffffffu) <= 0x44800000u;
}

static inline NTSTATUS submit_tex(Board *b, const RS3DTexScene *s, unsigned bytes, BOOLEAN windowed)
{
    if (!b->uploaded) return STATUS_INVALID_DEVICE_STATE;
    if (bytes < RS3D_TEX_BYTES(0) || s->triangles > RS3D_MAX_TRIANGLES ||
        bytes != RS3D_TEX_BYTES(s->triangles)) return STATUS_INVALID_PARAMETER;
    for (ULONG j = 0; j < s->triangles * 3; ++j) {
        const RS3DTexVertex *v = s->v+j;
        if (!position_ok(b, v->x, v->y, v->z) || !texcoord_ok(v->rw, v->s, v->t))
            return STATUS_INVALID_PARAMETER;
    }
    NTSTATUS status = begin_frame(b, s->background, TEXTURE_RGB);
    if (!NT_SUCCESS(status)) return status;
    _Static_assert(3 * sizeof(RS3DTexVertex) == 18 * sizeof(ULONG), "type 3 vertex layout");
    triangle_list(b, s->v, s->triangles, (1u << 15) | (1u << 14) | (1u << 12), 18);
    return publish(b, !windowed);
}
