// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Optional Windows 2000 WaveCyclic playback miniport. All resources are nonpaged.
// The miniports and streams share exactly one mapping per adapter.
#define INITGUID
#define UNICODE
using TCHAR = wchar_t;
#include <ntddk.h>
#include <portcls.h>
#include "mixreg.h"
#include "machine.h"
#include "graph.h"

extern "C" void __cxa_pure_virtual()
{
    __builtin_trap();
}

static bool same(REFGUID a, REFGUID b)
{
    return RtlCompareMemory(&a, &b, sizeof(GUID)) == sizeof(GUID);
}

static bool unknown(REFGUID g)
{
    constexpr GUID unk = {0, 0, 0, {0xc0, 0, 0, 0, 0, 0, 0, 0x46}};
    return same(g, unk) || same(g, IID_IUnknown);
}

inline void *operator new(size_t, void *p) noexcept
{
    return p;
}
template <class T> static T *make()
{
    void *p = ExAllocatePoolWithTag(NonPagedPool, sizeof(T), 0x58615352);
    return p ? new (p) T{} : nullptr;
}
#define COUNTED(T)                                                                                      \
    LONG refs = 1;                                                                                      \
    ULONG NTAPI AddRef() override                                                                       \
    {                                                                                                   \
        return InterlockedIncrement(&refs);                                                             \
    }                                                                                                   \
    ULONG NTAPI Release() override                                                                      \
    {                                                                                                   \
        ULONG r = InterlockedDecrement(&refs);                                                          \
        if (!r) {                                                                                       \
            this->~T();                                                                                 \
            ExFreePool(this);                                                                           \
        }                                                                                               \
        return r;                                                                                       \
    }
struct Mixer final {
    LONG refs = 1;
    void retain() { InterlockedIncrement(&refs); }
    volatile ULONG *io = nullptr;
    ULONG globals = MIX_ID;
    LONG slots[MIX_SLOTS] = {};
    LONG volume[2] = {}, mute[2] = {};
    void release()
    {
        if (!InterlockedDecrement(&refs)) {
            if (io) MmUnmapIoSpace((void *)io, 4096);
            ExFreePool(this);
        }
    }
    void write(ULONG id, ULONG x)
    {
        if (id >= MIX_MASTER_L && id <= MIX_MUTE) id += globals - MIX_ID;
        io[id / 4] = x;
    }
    ULONG read(ULONG id) const { return io[id / 4]; }
    bool init()
    {
        PHYSICAL_ADDRESS phys;
        phys.QuadPart = 0xefff0000u;
        io = (volatile ULONG *)MmMapIoSpace(phys, 4096, MmNonCached);
        if (!io || read(0) != 0x3244504e) return false;
        // The optional NPDISP 0.4 submit window owns +100..+17c.
        // Probe before touching any registers, including volume.
        globals = read(MIX_ID) == MIX_SIGNATURE ? MIX_ID : MIX_ALT_ID;
        if (read(globals) != MIX_SIGNATURE) return false;

        write(MIX_MASTER_L, 0);
        write(MIX_MASTER_R, 0);
        write(MIX_MUTE, 0);
        for (unsigned i = 0; i < MIX_SLOTS; i++)
            write(MIX_VOICES + i * MIX_STRIDE + MIX_CTRL, 0);
        return true;
    }
};

static bool decode(PKSDATAFORMAT f, WAVEFORMATEX &w)
{
    if (!f || f->FormatSize < sizeof *f || !same(f->MajorFormat, KSDATAFORMAT_TYPE_AUDIO) ||
        !same(f->SubFormat, KSDATAFORMAT_SUBTYPE_PCM))
        return false;
    ULONG skip = sizeof *f;
    if (same(f->Specifier, KSDATAFORMAT_SPECIFIER_DSOUND))
        skip += 2 * sizeof(ULONG);
    else if (!same(f->Specifier, KSDATAFORMAT_SPECIFIER_WAVEFORMATEX))
        return false;
    if (f->FormatSize < skip + sizeof w) return false;
    auto raw = (PUCHAR)f + skip;
    w = *(PWAVEFORMATEX)raw;
    if (w.wFormatTag == WAVE_FORMAT_EXTENSIBLE) {
        if (f->FormatSize < skip + sizeof(WAVEFORMATEXTENSIBLE) ||
            w.cbSize < sizeof(WAVEFORMATEXTENSIBLE) - sizeof w ||
            w.cbSize > f->FormatSize - skip - sizeof w)
            return false;
        auto x = (PWAVEFORMATEXTENSIBLE)raw;
        if (!same(x->SubFormat, KSDATAFORMAT_SUBTYPE_PCM) ||
            (x->Samples.wValidBitsPerSample && x->Samples.wValidBitsPerSample != w.wBitsPerSample))
            return false;
    } else if (w.wFormatTag != WAVE_FORMAT_PCM)
        return false;
    return w.nChannels >= 1 && w.nChannels <= 2 && (w.wBitsPerSample == 8 || w.wBitsPerSample == 16) &&
           w.nSamplesPerSec >= MIX_MIN_HZ && w.nSamplesPerSec <= MIX_MAX_HZ &&
           w.nBlockAlign == w.nChannels * w.wBitsPerSample / 8 &&
           w.nAvgBytesPerSec == w.nSamplesPerSec * w.nBlockAlign;
}
#include "stream.h"

template <class T> struct Mini : T {
    Mixer *board = nullptr;
    const bool topo;
    explicit Mini(bool t) : topo(t) {}
    void attach(Mixer *m)
    {
        board = m;
        m->retain();
    }
    ~Mini()
    {
        if (board) board->release();
    }
    NTSTATUS NTAPI QueryInterface(REFIID id, PVOID *out) override
    {
        *out = nullptr;
        if (!unknown(id) && !same(id, IID_IMiniPort) &&
            !same(id, topo ? IID_IMiniportTopology : IID_IMiniportWaveCyclic))
            return STATUS_NOINTERFACE;
        *out = (T *)this;
        this->AddRef();
        return STATUS_SUCCESS;
    }
    NTSTATUS NTAPI GetDescription(PPCFILTER_DESCRIPTOR *d) override
    {
        *d = topo ? &topology : &wave;
        return STATUS_SUCCESS;
    }
    NTSTATUS NTAPI DataRangeIntersection(ULONG, PKSDATARANGE, PKSDATARANGE, ULONG,
                                         PVOID, PULONG) override
    {
        // Ask WaveCyclic to perform its standard PCM range intersection.
        return STATUS_NOT_IMPLEMENTED;
    }
};
struct Topology final : Mini<IMiniportTopology> {
    COUNTED(Topology)
    Topology() : Mini(true) {}
    NTSTATUS NTAPI Init(PUNKNOWN, PRESOURCELIST, PPORTTOPOLOGY) override { return STATUS_SUCCESS; }
};
struct Wave final : Mini<IMiniportWaveCyclic> {
    COUNTED(Wave)
    Wave() : Mini(false) {}
    PPORTWAVECYCLIC port = nullptr;
    NTSTATUS NTAPI Init(PUNKNOWN, PRESOURCELIST, PPORTWAVECYCLIC p) override
    {
        port = p;
        return STATUS_SUCCESS;
    }
    NTSTATUS NTAPI NewStream(PMINIPORTWAVECYCLICSTREAM *out, PUNKNOWN, POOL_TYPE, ULONG pin,
                             BOOLEAN capture, PKSDATAFORMAT f, PDMACHANNEL *dma,
                             PSERVICEGROUP *group) override
    {
        *out = nullptr;
        *dma = nullptr;
        *group = nullptr;
        WAVEFORMATEX w = {};

        if (pin || capture || !decode(f, w)) return STATUS_NO_MATCH;
        auto s = make<Voice>();
        if (!s) return STATUS_INSUFFICIENT_RESOURCES;
        NTSTATUS result = s->init(board, port, w);
        if (!NT_SUCCESS(result)) {
            s->Release();
            return result;
        }
        s->AddRef();
        *out = s;
        *dma = s;
        s->group->AddRef();
        *group = s->group;
        return STATUS_SUCCESS;
    }
};
#include "controls.h"

template <class T>
static NTSTATUS expose(Mixer *m, PDEVICE_OBJECT device, PIRP irp, PRESOURCELIST list, REFCLSID id,
                       PWCHAR name, PPORT *port)
{
    NTSTATUS res = PcNewPort(port, id);

    if (!NT_SUCCESS(res)) return res;
    auto mini = make<T>();
    if (!mini) return STATUS_INSUFFICIENT_RESOURCES;
    mini->attach(m);
    res = (*port)->Init(device, irp, mini, nullptr, list);

    mini->Release();
    if (NT_SUCCESS(res)) {
        res = PcRegisterSubdevice(device, name, *port);
    }
    return res;
}
static NTSTATUS NTAPI startDevice(PDEVICE_OBJECT device, PIRP irp, PRESOURCELIST list)
{
    auto m = make<Mixer>();
    if (!m) return STATUS_INSUFFICIENT_RESOURCES;
    if (!m->init()) {
        m->release();
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    }
    PPORT top = nullptr, audio = nullptr;
    // PcRegisterSubdevice retains the two names for the device lifetime.
    static WCHAR tname[] = L"Topology", wname[] = L"Wave";
    NTSTATUS res = expose<Topology>(m, device, irp, list, CLSID_PortTopology, tname, &top);
    if (NT_SUCCESS(res)) res = expose<Wave>(m, device, irp, list, CLSID_PortWaveCyclic, wname, &audio);
    if (NT_SUCCESS(res)) res = PcRegisterPhysicalConnection(device, audio, 1, top, 0);

    if (audio) audio->Release();
    if (top) top->Release();
    m->release();
    return res;
}
static NTSTATUS NTAPI addDevice(PDRIVER_OBJECT d, PDEVICE_OBJECT p)
{
    return PcAddAdapterDevice(d, p, startDevice, 2, 0);
}
extern "C" NTSTATUS NTAPI DriverEntry(PDRIVER_OBJECT d, PUNICODE_STRING path)
{
    if (!rs_machine()) return STATUS_NO_SUCH_DEVICE;
    return PcInitializeAdapterDriver(d, path, addDevice);
}
