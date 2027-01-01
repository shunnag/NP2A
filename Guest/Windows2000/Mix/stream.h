// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
constexpr LONG silent = -96 * 65536;
static LONG level(LONG v)
{
    return v > 0 ? 0 : v < silent ? silent : v;
}

struct Voice final : IMiniportWaveCyclicStream, IDmaChannel {
    COUNTED(Voice)
    Mixer *board = nullptr;
    ULONG slot = MIX_SLOTS, reg = 0;
    PSERVICEGROUP group = nullptr;
    PPORTWAVECYCLIC port = nullptr;
    KTIMER timer = {};
    KDPC dpc = {};
    KSPIN_LOCK guard = {};
    KEVENT done = {};
    bool running = false;
    PUCHAR buffer = nullptr;
    ULONG size = 0, capacity = 0;
    PHYSICAL_ADDRESS address = {};
    WAVEFORMATEX fmt = {};
    ULONG rate = 0, interval = 10;
    LONG volume[4] = {};
    KSAUDIO_MIXLEVEL matrix[4] = {};
    KSSTATE state = KSSTATE_STOP;
    LONG dynamic = 1;

    NTSTATUS NTAPI QueryInterface(REFIID id, PVOID *out) override
    {
        if (unknown(id) || same(id, IID_IMiniportWaveCyclicStream))
            *out = (IMiniportWaveCyclicStream *)this;
        else if (same(id, IID_IDmaChannel))
            *out = (IDmaChannel *)this;
        else {
            *out = nullptr;
            return STATUS_NOINTERFACE;
        }
        AddRef();
        return STATUS_SUCCESS;
    }
    NTSTATUS init(Mixer *b, PPORTWAVECYCLIC p, const WAVEFORMATEX &w)
    {
        board = b;
        board->retain();
        port = p;
        port->AddRef();
        KeInitializeSpinLock(&guard);
        KeInitializeTimer(&timer);
        KeInitializeDpc(&dpc, tick, this);
        KeInitializeEvent(&done, NotificationEvent, FALSE);
        for (unsigned i = 0; i < MIX_SLOTS; i++) {
            if (!InterlockedCompareExchange(&b->slots[i], 1, 0)) {
                slot = i;
                reg = MIX_VOICES + slot * MIX_STRIDE;
                break;
            }
        }
        if (slot >= MIX_SLOTS) return STATUS_INSUFFICIENT_RESOURCES;
        board->write(reg + MIX_CTRL, 0);
        NTSTATUS r = PcNewServiceGroup(&group, nullptr);
        if (!NT_SUCCESS(r)) return r;
        setPCM(w);
        return AllocateBuffer(16384, nullptr);
    }
    ~Voice()
    {
        if (running) stop();
        if (group) group->Release();
        if (port) port->Release();
        if (slot < MIX_SLOTS) {
            board->write(reg + MIX_CTRL, 0);
            FreeBuffer();
            InterlockedExchange(&board->slots[slot], 0);
        }
        if (board) board->release();
    }
    void gains()
    {
        for (unsigned i = 0; i < 4; i++) {
            LONG g = matrix[i].Mute
                         ? silent
                         : level(volume[i >> 1] + volume[2 + (i & 1)] + level(matrix[i].Level));
            board->write(reg + MIX_GAIN + 4 * i, g);
        }
    }
    NTSTATUS NTAPI AllocateBuffer(ULONG n, PPHYSICAL_ADDRESS constraint) override
    {
        if (!n || n < fmt.nBlockAlign || n > MIX_BUFFER_MAX || state == KSSTATE_RUN)
            return STATUS_INVALID_PARAMETER;
        // IDmaChannel specifies which address bits may vary, not an
        // upper bound. A contiguous range must stay below the first
        // fixed bit's boundary. All our DMA addresses fit in 32 bits.
        ULONG fixed = constraint ? ~constraint->LowPart : 0;
        ULONG span = fixed & (0u - fixed);
        if (span && n > span) return STATUS_INVALID_PARAMETER;
        if (n <= capacity && (!span || (address.LowPart & (span - 1)) <= span - n)) {
            SetBufferSize(n);
            return STATUS_SUCCESS;
        }
        PHYSICAL_ADDRESS low, high, boundary;
        low.QuadPart = 0x110000;
        high.QuadPart = 0xffffffffu;
        boundary.QuadPart = span > PAGE_SIZE ? span : 0;
        auto p = (PUCHAR)MmAllocateContiguousMemorySpecifyCache(n, low, high, boundary, MmCached);
        if (!p) return STATUS_INSUFFICIENT_RESOURCES;
        PHYSICAL_ADDRESS phys = MmGetPhysicalAddress(p);
        if (phys.HighPart || phys.LowPart < 0x110000 || phys.LowPart > 0xffff0000u ||
            (phys.LowPart & 4095)) {
            MmFreeContiguousMemory(p);
            return STATUS_INSUFFICIENT_RESOURCES;
        }
        FreeBuffer();
        buffer = p;
        address = phys;
        capacity = n;
        Silence(p, n);
        board->write(reg + MIX_PHYS, address.LowPart);
        SetBufferSize(n);
        return STATUS_SUCCESS;
    }
    void NTAPI FreeBuffer() override
    {
        if (!buffer) return;
        if (running) stop();
        state = KSSTATE_STOP;
        board->write(reg + MIX_CTRL, 0);
        board->write(reg + MIX_PHYS, 0);
        board->write(reg + MIX_BYTES, 0);
        MmFreeContiguousMemory(buffer);
        buffer = nullptr;
        size = capacity = 0;
        address.QuadPart = 0;
    }
    // No subordinate DMA controller. WaveCyclic uses GetPosition.
    ULONG NTAPI TransferCount() override { return 0; }
    ULONG NTAPI MaximumBufferSize() override { return MIX_BUFFER_MAX; }
    ULONG NTAPI AllocatedBufferSize() override { return capacity; }
    ULONG NTAPI BufferSize() override { return size; }
    void NTAPI SetBufferSize(ULONG n) override
    {
        if (state == KSSTATE_RUN || n > capacity || !fmt.nBlockAlign) return;
        size = n - n % fmt.nBlockAlign;
        board->write(reg + MIX_BYTES, size);
    }
    PVOID NTAPI SystemAddress() override { return buffer; }
    PHYSICAL_ADDRESS NTAPI PhysicalAddress() override { return address; }
    PADAPTER_OBJECT NTAPI GetAdapterObject() override { return nullptr; }
    void NTAPI CopyTo(PVOID dst, PVOID data, ULONG n) override { RtlCopyMemory(dst, data, n); }
    void NTAPI CopyFrom(PVOID dst, PVOID data, ULONG n) override { RtlCopyMemory(dst, data, n); }
    NTSTATUS NTAPI SetFormat(PKSDATAFORMAT f) override
    {
        WAVEFORMATEX w;
        if (!decode(f, w)) return STATUS_NO_MATCH;
        if (state == KSSTATE_RUN) return STATUS_INVALID_DEVICE_STATE;
        setPCM(w);
        return STATUS_SUCCESS;
    }
    void setPCM(const WAVEFORMATEX &w)
    {
        fmt = w;
        rate = w.nSamplesPerSec;
        board->write(reg + MIX_FORMAT,
                     (w.nChannels == 2 ? MIX_STEREO : 0) | (w.wBitsPerSample == 16 ? MIX_16BIT : 0));
        board->write(reg + MIX_RATE, rate);
        for (unsigned i = 0; i < 4; i++)
            matrix[i] = {int(w.nChannels == 2 ? (i == 1 || i == 2) : (i > 1)), 0};
        gains();
        if (buffer) SetBufferSize(size);
    }
    ULONG NTAPI SetNotificationFreq(ULONG ms, PULONG bytes) override
    {
        interval = ms ? ms : 10;
        if (interval > 1000) interval = 1000;
        *bytes = ((fmt.nSamplesPerSec * interval + 999) / 1000) * fmt.nBlockAlign;
        return interval;
    }
    // Exactly one pending one-shot timer or callback while running.
    // Position polling must not postpone delivery of the next event.
    void arm()
    {
        LARGE_INTEGER deadline;
        deadline.QuadPart = -(LONGLONG)interval * 10000;
        KeSetTimer(&timer, deadline, &dpc);
    }
    static void NTAPI tick(KDPC *, PVOID data, PVOID, PVOID)
    {
        auto s = (Voice *)data;
        s->port->Notify(s->group);
        KeAcquireSpinLockAtDpcLevel(&s->guard);
        bool repeat = s->running;
        if (repeat) s->arm();
        KeReleaseSpinLockFromDpcLevel(&s->guard);
        if (!repeat) KeSetEvent(&s->done, IO_NO_INCREMENT, FALSE);
    }
    void stop()
    {
        // SetState runs at PASSIVE_LEVEL. Once the nonperiodic timer
        // has expired, KeCancelTimer returns FALSE even if its DPC is
        // just queued. Prevent rearming, then wait outside the lock.
        KIRQL old;
        KeAcquireSpinLock(&guard, &old);
        bool wait = running && !KeCancelTimer(&timer);
        running = false;
        KeReleaseSpinLock(&guard, old);
        if (wait) KeWaitForSingleObject(&done, Executive, KernelMode, FALSE, nullptr);
    }
    NTSTATUS NTAPI SetState(KSSTATE s) override
    {
        if ((ULONG)s > KSSTATE_RUN) return STATUS_INVALID_PARAMETER;
        if (s == KSSTATE_RUN && (!size || !buffer)) return STATUS_INVALID_DEVICE_STATE;
        if (state == s) return STATUS_SUCCESS;
        if (state == KSSTATE_RUN) stop();
        board->write(reg + MIX_CTRL, s);
        if (board->read(reg + MIX_CTRL) != (ULONG)s) return STATUS_DEVICE_CONFIGURATION_ERROR;
        state = s;
        if (s == KSSTATE_RUN) {
            KeClearEvent(&done);
            KIRQL old;
            KeAcquireSpinLock(&guard, &old);
            running = true;
            arm();
            KeReleaseSpinLock(&guard, old);
        }
        return STATUS_SUCCESS;
    }
    NTSTATUS NTAPI GetPosition(PULONG pos) override
    {
        ULONG p = board->read(reg + MIX_PLAYHEAD);
        *pos = p < size ? p : 0;
        return STATUS_SUCCESS;
    }
    NTSTATUS NTAPI NormalizePhysicalPosition(PLONGLONG pos) override
    {
        if (!fmt.nAvgBytesPerSec || *pos < 0) return STATUS_INVALID_PARAMETER;
        if ((ULONGLONG)*pos > ~0ULL / 10000000u) return STATUS_INTEGER_OVERFLOW;
        // Convert bytes to 100 ns ticks without a CRT 64-bit division.
        ULONGLONG n = (ULONGLONG)*pos * 10000000u, val = 0;
        ULONG rem = 0;
        for (unsigned i = 64; i; i--) {
            rem = rem * 2 + ULONG(n >> (i - 1) & 1);
            val <<= 1;
            if (rem >= fmt.nAvgBytesPerSec) {
                rem -= fmt.nAvgBytesPerSec;
                ++val;
            }
        }
        *pos = (LONGLONG)val;
        return STATUS_SUCCESS;
    }
    void NTAPI Silence(PVOID p, ULONG bytes) override
    {
        RtlFillMemory(p, bytes, fmt.wBitsPerSample == 8 ? 128 : 0);
    }
};
