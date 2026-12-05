/* The host buffers that stand in for the PS1's fixed memory (port/include/port/memory.h). */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <malloc.h>
#include <windows.h>
#endif

#include <port/host.h>
#include <port/memory.h>

unsigned char *port_main_ram;
_Alignas(64) unsigned char port_scratchpad[PORT_SCRATCHPAD_BYTES];
unsigned char port_mailbox[16];
/* read where retail reads through a NULL pointer (kf/lib/abi.h, KF_NULL_READ) */
const unsigned char port_null_page[64];

#ifndef _WIN32
extern char __executable_start[];
extern char _end[];
#endif

#define WINDOW 0x1000000u /* an OT link holds 24 bits of an address */

/* whether [a, a + n) and [b, b + m) meet in their low 24 bits */
static int low24_overlap(uintptr_t a, uintptr_t n, uintptr_t b, uintptr_t m) {
    if (n >= WINDOW || m >= WINDOW) {
        return 1;
    }
    a &= WINDOW - 1;
    b &= WINDOW - 1;
    /* each range may wrap past the window's end: compare on a doubled window */
    return (a < b + m && b < a + n) || (a + WINDOW < b + m && b < a + WINDOW + n) ||
           (b + WINDOW < a + n && a < b + WINDOW + m);
}

void port_memory_init(void) {
    /* Aligned to its size: the low bits of an address in it are its offset, as on the PS1. And
     * placed where its low 24 bits are not those of the program's image, so that an ordering-table
     * link (24 bits of an address, port/gpu/gpu_link.c) names one place only: four slots of a
     * 16 MiB block, the first that does not meet the image. */
    uintptr_t image_lo, image_hi;
    unsigned char *block;
    int slot;

#ifdef _WIN32
    HMODULE self = GetModuleHandleA(NULL);
    const IMAGE_NT_HEADERS *nt =
        (const IMAGE_NT_HEADERS *)((const char *)self + ((const IMAGE_DOS_HEADER *)self)->e_lfanew);

    image_lo = (uintptr_t)self;
    image_hi = image_lo + nt->OptionalHeader.SizeOfImage;
    block = _aligned_malloc(WINDOW, PORT_MAIN_RAM_BYTES);
#else
    image_lo = (uintptr_t)__executable_start;
    image_hi = (uintptr_t)_end;
    if (posix_memalign((void **)&block, PORT_MAIN_RAM_BYTES, WINDOW) != 0) {
        block = NULL;
    }
#endif
    if (block == NULL) {
        port_exit(1, "no memory for the main-RAM arena");
    }
    port_main_ram = block;
    for (slot = 0; slot < (int)(WINDOW / PORT_MAIN_RAM_BYTES); slot++) {
        unsigned char *p = block + (size_t)slot * PORT_MAIN_RAM_BYTES;

        if (!low24_overlap((uintptr_t)p, PORT_MAIN_RAM_BYTES, image_lo, image_hi - image_lo)) {
            port_main_ram = p;
            break;
        }
    }
    memset(port_main_ram, 0, PORT_MAIN_RAM_BYTES);
}
