// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#include "host.h"

#if defined(__APPLE__) && defined(__aarch64__)
#include <TargetConditionals.h>
#endif
#if defined(TARGET_OS_OSX) && TARGET_OS_OSX
#include <libkern/OSCacheControl.h>
#include <pthread.h>
#include <string.h>
#include <sys/mman.h>

// MAP_JIT is a process resource. Never request unsigned executable memory
// as a second choice. Only the CPU thread writes, outside any worker batch.
enum { arena_size = 64 * 1024 * 1024 };
static unsigned char *arena;
static size_t start;
static uint32_t generation = 1;

uint32_t rs_host_generation(void) { return generation; }

bool rs_host_can_compile(void)
{
    if (arena == NULL) {
        if (!pthread_jit_write_protect_supported_np()) return false;
        arena = mmap(NULL, arena_size, PROT_READ | PROT_WRITE | PROT_EXEC,
                     MAP_ANON | MAP_PRIVATE | MAP_JIT, -1, 0);
    }
    return arena != MAP_FAILED;
}

RSNative rs_host_publish(const uint32_t *words, size_t length)
{
    if (!words || !length || length % 4 || length > RS_HOST_MAX_CODE ||
        !rs_host_can_compile()) return NULL;
    if (start > arena_size - length) {
        if (generation == UINT32_MAX) return NULL;
        generation++;
        start = 0;
    }
    unsigned char *end = arena + start;
    start += (length + 31) & ~(size_t)31;
    pthread_jit_write_protect_np(0);
    memcpy(end, words, length);
    pthread_jit_write_protect_np(1);
    sys_icache_invalidate(end, length);
    return (RSNative)(void *)end;
}
#else
bool rs_host_can_compile(void) { return false; }
uint32_t rs_host_generation(void) { return 0; }
RSNative rs_host_publish(const uint32_t *words, size_t length) { return NULL; }
#endif
