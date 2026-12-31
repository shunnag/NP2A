// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Arm execution services. No dependencies on NP2kai, x86 or the decoder.
#ifndef NP2A_RS_HOST_H
#define NP2A_RS_HOST_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

typedef void (*RSNative)(void *frame);
typedef struct RSVirtual RSVirtual;

// The native arena can use a full 16 KiB per translation. In the
// optional VM, its entry and exception vectors share the text page.
enum { RS_HOST_MAX_CODE = 16384, RS_VM_MAX_CODE = 12288,
       RS_HOST_MAX_FRAME = 16384, RS_VM_FRAME_ADDRESS = 0xc000 };

// A single producer may lend published code to synchronous workers. All
// calls must return before publishing more or recycling a generation.
RSNative rs_host_publish(const uint32_t *words, size_t length);
uint32_t rs_host_generation(void);
bool rs_host_can_compile(void);

// Optional macOS guest. Map only generated Arm instructions, translation
// tables and one frame. Never expose a pointer to the host machine or I/O.
// Attach/detach on the executing thread; the calling queue can change
// threads between frames. No failure commits a partial result.
RSVirtual *rs_vm_create(void);
void rs_vm_destroy(RSVirtual *);
bool rs_vm_attach(RSVirtual *, bool prefer_tso);
void rs_vm_detach(RSVirtual *);
bool rs_vm_has_tso(const RSVirtual *);
bool rs_vm_run(RSVirtual *, const uint32_t *words, size_t length,
               void *frame, size_t frame_size);

#endif
