// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static NTSTATUS extent(PPCPROPERTY_REQUEST r, ULONG bytes)
{
    ULONG n = r->ValueSize;
    if (!n) {
        r->ValueSize = bytes;
        return STATUS_BUFFER_OVERFLOW;
    }
    if (n < bytes || !r->Value) {
        r->ValueSize = 0;
        return STATUS_BUFFER_TOO_SMALL;
    }
    r->ValueSize = bytes;
    return STATUS_SUCCESS;
}
static NTSTATUS basic(PPCPROPERTY_REQUEST r)
{
    unsigned n = r->ValueSize;
    NTSTATUS result = extent(r, sizeof(ULONG));
    if (!NT_SUCCESS(result)) return result;
    auto p = (PKSPROPERTY_DESCRIPTION)r->Value;
    *(PULONG)p = r->PropertyItem->Flags;
    if (n >= sizeof *p) {
        bool vol = r->PropertyItem->Id == KSPROPERTY_AUDIO_VOLUMELEVEL;
        *p = {};
        p->AccessFlags = r->PropertyItem->Flags;
        p->DescriptionSize =
            sizeof *p + (vol ? sizeof(KSPROPERTY_MEMBERSHEADER) + sizeof(KSPROPERTY_STEPPING_LONG) : 0);
        p->PropTypeSet.Set = KSPROPTYPESETID_General;
        unsigned id = r->PropertyItem->Id;
        // VT_I4, VT_BOOL and VT_UI4 without the user-mode OLE headers.
        bool flag = id == KSPROPERTY_AUDIO_MUTE || id == KSPROPERTY_AUDIO_DYNAMIC_SAMPLING_RATE;
        p->PropTypeSet.Id = vol ? 3 : flag ? 11 : 19;
        p->MembersListCount = vol;
        r->ValueSize = sizeof *p;
        if (vol && n >= p->DescriptionSize) {
            auto hdr = (PKSPROPERTY_MEMBERSHEADER)(p + 1);
            *hdr = {KSPROPERTY_MEMBER_STEPPEDRANGES, sizeof(KSPROPERTY_STEPPING_LONG), 1, 0};
            auto step = (PKSPROPERTY_STEPPING_LONG)(hdr + 1);
            step->SteppingDelta = 256;
            step->Reserved = 0;
            step->Bounds.SignedMinimum = silent;
            step->Bounds.SignedMaximum = 0;
            r->ValueSize = p->DescriptionSize;
        }
    }
    return STATUS_SUCCESS;
}
static NTSTATUS control(PPCPROPERTY_REQUEST r, Mixer *board, Voice *s, bool topologyControl)
{
    unsigned id = r->PropertyItem->Id;
    bool set = r->Verb & KSPROPERTY_TYPE_SET;
    if (r->Verb & KSPROPERTY_TYPE_BASICSUPPORT) return basic(r);
    if (id == KSPROPERTY_AUDIO_CPU_RESOURCES) {
        NTSTATUS res = extent(r, 4);
        if (!NT_SUCCESS(res)) return res;
        *(PULONG)r->Value = KSAUDIO_CPU_RESOURCES_NOT_HOST_CPU;
        return STATUS_SUCCESS;
    }
    ULONG channels = s ? s->fmt.nChannels : 2;
    if (!topologyControl && !s && set) return STATUS_INVALID_PARAMETER;
    if (!topologyControl && id == KSPROPERTY_AUDIO_MIX_LEVEL_CAPS) {
        // NT5 queries the two dimensions before it asks for the full
        // input-major table. An 8-byte response contains no mix paths.
        if (r->ValueSize == 2 * sizeof(ULONG) && r->Value) {
            PULONG shape = (PULONG)r->Value;
            shape[0] = channels;
            shape[1] = 2;
            return STATUS_SUCCESS;
        }
        NTSTATUS res = extent(r, 8 + channels * 2 * sizeof(KSAUDIO_MIX_CAPS));
        if (!NT_SUCCESS(res)) return res;
        auto m = (PKSAUDIO_MIXCAP_TABLE)r->Value;
        m->InputChannels = channels;
        m->OutputChannels = 2;
        auto a = (PKSAUDIO_MIX_CAPS)((PUCHAR)m + 8);
        for (unsigned i = 0; i < channels * 2; i++)
            a[i] = {0, silent, 0, 256};
        return STATUS_SUCCESS;
    }
    if (!topologyControl && id == KSPROPERTY_AUDIO_MIX_LEVEL_TABLE) {
        NTSTATUS res = extent(r, channels * 2 * sizeof(KSAUDIO_MIXLEVEL));
        if (!NT_SUCCESS(res)) return res;
        auto p = (PKSAUDIO_MIXLEVEL)r->Value;
        for (unsigned i = 0; i < channels * 2; i++) {
            if (set)
                s->matrix[i] = {!!p[i].Mute, level(p[i].Level)};
            else
                p[i] = s ? s->matrix[i] : KSAUDIO_MIXLEVEL{int(i == 1 || i == 2), 0};
        }
        if (set) s->gains();
        return STATUS_SUCCESS;
    }
    NTSTATUS res = extent(r, 4);
    if (!NT_SUCCESS(res)) return res;
    LONG *v = (LONG *)r->Value;
    if (id == KSPROPERTY_AUDIO_SAMPLING_RATE && !topologyControl) {
        if (set) {
            if (*v < MIX_MIN_HZ || *v > MIX_MAX_HZ) return STATUS_INVALID_PARAMETER;
            s->rate = *v;
            board->write(s->reg + MIX_RATE, s->rate);
        } else
            *v = s ? s->rate : 44100;
    } else if (id == KSPROPERTY_AUDIO_DYNAMIC_SAMPLING_RATE && !topologyControl) {
        if (set)
            s->dynamic = !!*v;
        else
            *v = s ? s->dynamic : 1;
    } else if (id == KSPROPERTY_AUDIO_VOLUMELEVEL || (topologyControl && id == KSPROPERTY_AUDIO_MUTE)) {
        bool mute = id == KSPROPERTY_AUDIO_MUTE;
        ULONG ch = r->InstanceSize >= 4 && r->Instance ? *(ULONG *)r->Instance : ~0u;
        unsigned count = !topologyControl && r->Node == 0 ? channels : 2;
        if (ch != ~0u && ch >= count) return STATUS_INVALID_PARAMETER;
        unsigned start = ch == 1, end = ch == 0 ? 1 : count;
        LONG *a = topologyControl ? (mute ? board->mute : board->volume)
                  : s             ? s->volume + (r->Node == 2 ? 2 : 0)
                                  : nullptr;
        if (!set)
            *v = a ? a[start] : 0;
        else {
            for (unsigned i = start; i < end; i++)
                a[i] = mute ? !!*v : level(*v);
            if (topologyControl) {
                if (mute)
                    board->write(MIX_MUTE, a[0] | (a[1] << 1));
                else
                    for (unsigned i = start; i < end; i++)
                        board->write(MIX_MASTER_L + i * 4, a[i]);
            } else
                s->gains();
        }
    } else
        return STATUS_NOT_SUPPORTED;
    return STATUS_SUCCESS;
}
static NTSTATUS NTAPI waveProperty(PPCPROPERTY_REQUEST r)
{
    auto w = static_cast<Wave *>(r->MajorTarget);
    Voice *s = static_cast<Voice *>(static_cast<IMiniportWaveCyclicStream *>(r->MinorTarget));
    return control(r, w->board, s, false);
}
static NTSTATUS NTAPI masterProperty(PPCPROPERTY_REQUEST r)
{
    auto t = static_cast<Topology *>(r->MajorTarget);
    return control(r, t->board, nullptr, true);
}
