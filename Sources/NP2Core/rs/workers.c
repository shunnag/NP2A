// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// For repeated short, disjoint CPU batches. The submitting thread runs
// job zero. A helper may claim one job. If a helper has not started by
// the end of job zero the producer can claim its work instead. Nothing
// submitted (including pointers into the producer's stack) outlives the call.
#include "workers.h"
#include "apic.h"
#if defined(__APPLE__) && defined(__aarch64__)
#include <pthread.h>
#include <pthread/qos.h>
#include <os/os_sync_wait_on_address.h>
#include <stdatomic.h>
#include <time.h>

enum { IDLE = 0, ASLEEP = 1, OFFER = 2, CLAIMED = 4, STOP = 6 };
typedef struct {
    _Alignas(128) _Atomic uint32_t state;
    pthread_t thread;
    unsigned index;
    void *context;
    void (*run)(void *, size_t);
} Helper;
static Helper helpers[RS_CPUS - 1];
static unsigned created;

// The low bit means the *other* thread may be asleep. A compare-and-wait
// after setting the bit also covers a publish that raced ahead of us.
static inline void publish(Helper *h, uint32_t value)
{
    uint32_t old = atomic_exchange_explicit(&h->state, value, memory_order_acq_rel);
    if (old & ASLEEP)
        os_sync_wake_by_address_any(&h->state, sizeof(h->state), OS_SYNC_WAKE_BY_ADDRESS_NONE);
}

static inline unsigned changed(Helper *h, uint32_t from)
{
    uint32_t v = atomic_load_explicit(&h->state, memory_order_acquire);
    if (v != from) return v;
    // Never keep the helpers running through an idle frame. Sleep once
    // the next short batch (or a running job's completion) is unlikely.
    uint64_t t0 = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
    do {
        for (unsigned i = 0; i < 64; ++i) {
            v = atomic_load_explicit(&h->state, memory_order_acquire);
            if (v != from) return v;
        }
    } while (clock_gettime_nsec_np(CLOCK_UPTIME_RAW) - t0 < 12000);
    if (atomic_compare_exchange_strong_explicit(&h->state, &v, from | ASLEEP,
                                                 memory_order_acq_rel, memory_order_acquire)) {
        do {
            os_sync_wait_on_address(&h->state, from | ASLEEP, sizeof(h->state),
                                    OS_SYNC_WAIT_ON_ADDRESS_NONE);
            v = atomic_load_explicit(&h->state, memory_order_acquire);
        } while (v == (from | ASLEEP));
    }
    return v;
}

static void *helper(void *ptr)
{
    Helper *h = ptr;
    pthread_setname_np("NP2A-RS CPU");
    for (;;) {
        uint32_t v = changed(h, IDLE);
        if (v == STOP) return NULL;
        // Do not read the request until ownership is certain. A deferred
        // helper may see a later offer at the same address.
        if (v == OFFER && atomic_compare_exchange_strong_explicit(&h->state, &v, CLAIMED,
                                             memory_order_acquire, memory_order_relaxed)) {
            h->run(h->context, h->index);
            publish(h, IDLE);
        }
    }
}

bool rs_workers_ready(unsigned count)
{
    if (count < 2 || count > RS_CPUS || created < count - 1) return false;
    // Only a cost estimate. A helper may already have gone to sleep by
    // the time we publish. The regular release and wake still apply.
    unsigned awake = 1; // the submitting CPU
    for (unsigned i = 0; i < count - 1; ++i)
        awake += !(atomic_load_explicit(&helpers[i].state, memory_order_relaxed) & ASLEEP);
    return awake * 2 > count;
}

static bool ensure(unsigned count)
{
    if (count <= created) return true;
    pthread_attr_t attr;
    if (pthread_attr_init(&attr)) return false;
    pthread_attr_set_qos_class_np(&attr, QOS_CLASS_USER_INITIATED, 0);
    while (created < count) {
        Helper *h = &helpers[created];
        h->index = created + 1;
        atomic_init(&h->state, IDLE);
        if (pthread_create(&h->thread, &attr, helper, h)) break;
        created++;
    }
    pthread_attr_destroy(&attr);
    return count <= created;
}

bool rs_workers(unsigned count, void *context, void (*run)(void *, size_t))
{
    if (count < 2 || count > RS_CPUS || !ensure(count - 1)) return false;
    for (unsigned i = 0; i < count - 1; ++i) {
        Helper *h = helpers + i;
        h->context = context;
        h->run = run;
        publish(h, OFFER);
    }
    run(context, 0);
    for (unsigned i = count - 1; i; --i) {
        Helper *h = helpers + i - 1;
        uint32_t v = OFFER;
        if (atomic_compare_exchange_strong_explicit(&h->state, &v, IDLE,
                                                   memory_order_acq_rel, memory_order_acquire))
            run(context, i);
    }
    for (unsigned i = 0; i < count - 1; ++i)
        changed(&helpers[i], CLAIMED);
    return true;
}

void rs_workers_stop(void)
{
    for (unsigned i = 0; i < created; ++i) publish(&helpers[i], STOP);
    for (unsigned i = 0; i < created; ++i) pthread_join(helpers[i].thread, NULL);
    created = 0;
}
#else
bool rs_workers(unsigned count, void *context, void (*run)(void *, size_t))
{
    (void)count; (void)context; (void)run;
    return false;
}
bool rs_workers_ready(unsigned count) { (void)count; return false; }
void rs_workers_stop(void) {}
#endif
