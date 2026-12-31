// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Two pinned-to-worker vCPUs share a single guest data page in this test
// only. All concurrent accesses to the MP variables are in ordering.S.
#include "vm_priv.h"
#include <assert.h>
#include <libkern/OSCacheControl.h>
#include <pthread.h>
#include <sched.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

extern const uint8_t rs_mp_start[], rs_mp_end[];
extern const uint8_t rs_mp_send_plain[], rs_mp_receive_plain[];
extern const uint8_t rs_mp_send_acquire[], rs_mp_receive_acquire[];
extern const uint8_t rs_mp_send_barrier[], rs_mp_receive_barrier[];
static const uint8_t *const symbols[3][2] = {
    {rs_mp_send_plain, rs_mp_receive_plain},
    {rs_mp_send_acquire, rs_mp_receive_acquire},
    {rs_mp_send_barrier, rs_mp_receive_barrier}
};

typedef struct {
    _Atomic unsigned ready, go;
    RSVirtual *vm;
    uint32_t *words;
    bool tso;
} Pair;

typedef struct {
    Pair *pair;
    RSNative native;
    unsigned offset;
    bool ready, ran;
    uint64_t end;
} Worker;

static uint64_t now(void) { return clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW); }

static void *run(void *arg)
{
    Worker *w = arg;
    Pair *pair = w->pair;
    RSVirtual cpu = {0};
    if (pair->vm) {
        cpu.ram = pair->vm->ram;
        w->ready = rs_vm_attach(&cpu, pair->tso) && rs_vm_has_tso(&cpu) == pair->tso;
    } else w->ready = w->native != NULL;
    atomic_fetch_add_explicit(&pair->ready, 1, memory_order_acq_rel);
    unsigned go;
    while (!(go = atomic_load_explicit(&pair->go, memory_order_acquire))) sched_yield();
    if (go == 1) {
        if (pair->vm) w->ran = rs_vm_enter(&cpu, w->offset);
        else { w->native(pair->words); w->ran = true; }
        w->end = now();
    }
    rs_vm_detach(&cpu);
    return NULL;
}

static bool trial(RSVirtual *vm, bool tso, RSNative fn, unsigned mode,
                  unsigned count, uint64_t *stale, double *ns)
{
    _Alignas(128) uint32_t buffer[128];
    Pair pair = { .vm = vm, .tso = tso,
                  .words = vm ? (uint32_t *)(void *)(vm->ram + page * 2) : buffer };
    memset(pair.words, 0, sizeof(buffer));
    pair.words[0] = count;
    pthread_t thread[2];
    Worker worker[2] = {0};
    for (int i = 0; i < 2; ++i) {
        uintptr_t offset = (uintptr_t)symbols[mode][i] - (uintptr_t)rs_mp_start;
        assert(offset < (uintptr_t)rs_mp_end - (uintptr_t)rs_mp_start && !(offset & 3));
        worker[i].pair = &pair;
        worker[i].offset = (unsigned)offset;
        if (!vm && fn) worker[i].native = (RSNative)((uintptr_t)fn + offset);
        assert(!pthread_create(&thread[i], NULL, run, &worker[i]));
    }
    while (atomic_load_explicit(&pair.ready, memory_order_acquire) != 2) sched_yield();
    bool ok = worker[0].ready && worker[1].ready;
    uint64_t start = now();
    atomic_store_explicit(&pair.go, ok ? 1 : 2, memory_order_release);
    for (int i = 0; i < 2; ++i) assert(!pthread_join(thread[i], NULL));
    if (!ok) return false;
    assert(worker[0].ran && worker[1].ran);
    uint64_t end = worker[0].end > worker[1].end ? worker[0].end : worker[1].end;
    assert(pair.words[2] == count && pair.words[3] == count);
    assert(pair.words[32] == count && pair.words[64] == count && pair.words[96] == count);
    *stale += pair.words[1];
    *ns = (double)(end - start) / count;
    return true;
}

static int compare(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

int main(int argc, char **argv)
{
    enum { repeats = 7 };
    unsigned count = 250000;
    bool require_vm = false, require_tso = false;
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--require-vm")) require_vm = true;
        else if (!strcmp(argv[i], "--require-tso")) require_tso = require_vm = true;
        else {
            char *end = NULL;
            unsigned long n = strtoul(argv[i], &end, 10);
            if (*end || n < 1 || n > 10000000) {
                fprintf(stderr, "usage: %s [--require-vm|--require-tso] [1..10000000]\n", argv[0]);
                return 2;
            }
            count = (unsigned)n;
        }
    }
    uintptr_t length = (uintptr_t)rs_mp_end - (uintptr_t)rs_mp_start;
    assert(length > 0 && length <= RS_VM_MAX_CODE && length <= RS_HOST_MAX_CODE && !(length & 3));
    RSNative fn = rs_host_publish((const uint32_t *)(const void *)rs_mp_start, length);
    RSVirtual *vm = rs_vm_create();
    if (vm) {
        uint8_t *text = vm->ram + page + entry;
        memcpy(text, rs_mp_start, length);
        sys_icache_invalidate(text, length);
    }
    const char *host[] = {"native", "HVF+Arm", "HVF+TSO"};
    const char *kind[] = {"plain", "STLR/LDAR", "DMB ISH"};
    bool active[] = {fn != NULL, vm != NULL, vm != NULL};
    uint64_t stale[3][3] = {{0}};
    double times[3][3][repeats] = {{{0}}};
    for (unsigned r = 0; r < repeats; ++r)
        for (unsigned k = 0; k < 3; ++k)
            for (unsigned j = 0; j < 3; ++j) {
                unsigned m = (k + r) % 3, h = (j + k + r) % 3;
                if (!active[h]) continue;
                if (!trial(h ? vm : NULL, h == 2, fn, m, count, &stale[h][m], &times[h][m][r])) {
                    assert(!r && !k); // A backend must not disappear mid-run.
                    active[h] = false;
                }
            }
    rs_vm_destroy(vm);
    bool success = active[0] && (!require_vm || active[1]) && (!require_tso || active[2]);
    for (unsigned h = 0; h < 3; ++h) {
        if (!active[h]) { printf("%s unavailable\n", host[h]); continue; }
        for (unsigned m = 0; m < 3; ++m) {
            qsort(times[h][m], repeats, sizeof(double), compare);
            printf("%-8s %-10s %9.2f ns/round trip  stale=%llu/%u\n", host[h], kind[m],
                   times[h][m][repeats / 2], (unsigned long long)stale[h][m], count * repeats);
            if ((h == 2 || m != 0) && stale[h][m]) success = false;
        }
    }
    puts("Zero stale observations alone do not prove ordering.");
    return success ? 0 : 1;
}
