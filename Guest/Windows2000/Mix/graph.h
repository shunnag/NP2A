// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static NTSTATUS NTAPI waveProperty(PPCPROPERTY_REQUEST);
static NTSTATUS NTAPI masterProperty(PPCPROPERTY_REQUEST);
constexpr ULONG get = KSPROPERTY_TYPE_GET | KSPROPERTY_TYPE_BASICSUPPORT;
constexpr ULONG both = get | KSPROPERTY_TYPE_SET;
#define ITEM(property, verbs, callback)                                                                 \
    {&KSPROPSETID_Audio, KSPROPERTY_AUDIO_##property, verbs, callback}
#define PROP_SET(table, name, ...)                                                                      \
    static const PCPROPERTY_ITEM table[] = {__VA_ARGS__};                                               \
    static const PCAUTOMATION_TABLE name = {sizeof(PCPROPERTY_ITEM),                                    \
                                            sizeof(table) / sizeof(*table),                             \
                                            table,                                                      \
                                            0,                                                          \
                                            0,                                                          \
                                            nullptr,                                                    \
                                            0,                                                          \
                                            0,                                                          \
                                            nullptr,                                                    \
                                            0}
#define HARDWARE ITEM(CPU_RESOURCES, get, waveProperty)
PROP_SET(hitems, hard, HARDWARE);
PROP_SET(vitems, volume, HARDWARE, ITEM(VOLUMELEVEL, both, waveProperty));
PROP_SET(sitems, src, HARDWARE, ITEM(SAMPLING_RATE, both, waveProperty),
         ITEM(DYNAMIC_SAMPLING_RATE, both, waveProperty));
PROP_SET(xitems, mix, HARDWARE, ITEM(MIX_LEVEL_CAPS, get, waveProperty),
         ITEM(MIX_LEVEL_TABLE, both, waveProperty));
PROP_SET(mvitems, mvol, ITEM(CPU_RESOURCES, get, masterProperty),
         ITEM(VOLUMELEVEL, both, masterProperty));
PROP_SET(mmitems, mmute, ITEM(CPU_RESOURCES, get, masterProperty), ITEM(MUTE, both, masterProperty));
#undef HARDWARE
#undef PROP_SET
#undef ITEM

// The DDK's STATIC_* initializers flatten the GUID's final byte array.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wmissing-braces"
#define PCM_RANGE(spec)                                                                                 \
    {{sizeof(KSDATARANGE_AUDIO),                                                                        \
      0,                                                                                                \
      0,                                                                                                \
      0,                                                                                                \
      {STATIC_KSDATAFORMAT_TYPE_AUDIO},                                                                 \
      {STATIC_KSDATAFORMAT_SUBTYPE_PCM},                                                                \
      {STATIC_##spec}},                                                                                 \
     2,                                                                                                 \
     8,                                                                                                 \
     16,                                                                                                \
     MIX_MIN_HZ,                                                                                        \
     MIX_MAX_HZ}
static KSDATARANGE_AUDIO pcmRange = PCM_RANGE(KSDATAFORMAT_SPECIFIER_WAVEFORMATEX);
static KSDATARANGE_AUDIO dsRange = PCM_RANGE(KSDATAFORMAT_SPECIFIER_DSOUND);
static KSDATARANGE analog = {sizeof(KSDATARANGE),
                             0,
                             0,
                             0,
                             {STATIC_KSDATAFORMAT_TYPE_AUDIO},
                             {STATIC_KSDATAFORMAT_SUBTYPE_ANALOG},
                             {STATIC_KSDATAFORMAT_SPECIFIER_NONE}};
static PKSDATARANGE inputs[] = {&pcmRange.DataRange, &dsRange.DataRange};
static PKSDATARANGE bridge[] = {&analog};
#define AUDIO_PIN(count, desc, flow, comm, tag)                                                         \
    {count,                                                                                             \
     count,                                                                                             \
     0,                                                                                                 \
     nullptr,                                                                                           \
     {0, nullptr, 0, nullptr, sizeof(desc) / sizeof(*desc), desc, KSPIN_DATAFLOW_##flow,                \
      KSPIN_COMMUNICATION_##comm, &tag, nullptr, 0}}
static const PCPIN_DESCRIPTOR wavePins[] = {AUDIO_PIN(MIX_SLOTS, inputs, IN, SINK, KSCATEGORY_AUDIO),
                                            AUDIO_PIN(0, bridge, OUT, NONE, KSCATEGORY_AUDIO)};
static const PCPIN_DESCRIPTOR topPins[] = {AUDIO_PIN(0, bridge, IN, NONE, KSCATEGORY_AUDIO),
                                           AUDIO_PIN(0, bridge, OUT, NONE, KSNODETYPE_SPEAKER)};
#undef AUDIO_PIN
#undef PCM_RANGE
#pragma clang diagnostic pop
// DirectSound 2D playback requires volume and SRC before the summing
// node. A second volume after the matrix handles independent output pan.
static const PCNODE_DESCRIPTOR soundNodes[] = {
    {0, &volume, &KSNODETYPE_VOLUME, nullptr}, {0, &mix, &KSNODETYPE_SUPERMIX, nullptr},
    {0, &volume, &KSNODETYPE_VOLUME, nullptr}, {0, &src, &KSNODETYPE_SRC, nullptr},
    {0, &hard, &KSNODETYPE_SUM, nullptr},      {0, &hard, &KSNODETYPE_DAC, nullptr}};
static const PCNODE_DESCRIPTOR topNodes[] = {{0, &mvol, &KSNODETYPE_VOLUME, &KSAUDFNAME_MASTER_VOLUME},
                                             {0, &mmute, &KSNODETYPE_MUTE, &KSAUDFNAME_MASTER_MUTE}};
static const PCCONNECTION_DESCRIPTOR soundPaths[] = {
    {PCFILTER_NODE, 0, 0, 1}, {0, 0, 1, 1}, {1, 0, 2, 1}, {2, 0, 3, 1}, {3, 0, 4, 1}, {4, 0, 5, 1},
    {5, 0, PCFILTER_NODE, 1}};
static const PCCONNECTION_DESCRIPTOR topPaths[] = {
    {PCFILTER_NODE, 0, 0, 1}, {0, 0, 1, 1}, {1, 0, PCFILTER_NODE, 1}};
#define GRAPH(p, n, c)                                                                                  \
    {0,                                                                                                 \
     nullptr,                                                                                           \
     sizeof(*p),                                                                                        \
     sizeof(p) / sizeof(*p),                                                                            \
     p,                                                                                                 \
     sizeof(*n),                                                                                        \
     sizeof(n) / sizeof(*n),                                                                            \
     n,                                                                                                 \
     sizeof(c) / sizeof(*c),                                                                            \
     c,                                                                                                 \
     0,                                                                                                 \
     nullptr}
static PCFILTER_DESCRIPTOR topology = GRAPH(topPins, topNodes, topPaths);
static PCFILTER_DESCRIPTOR wave = GRAPH(wavePins, soundNodes, soundPaths);
#undef GRAPH
