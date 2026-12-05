/*
 * TEMPORARY (port/gpu/README.md): ordering-table links back to host addresses.
 *
 * The game links its primitives with 24 bits of their address, as on the PS1:
 * LIBGPU's setaddr()/addPrim() and its own OT macros (mesh_set_ot: `(u_long)p &
 * 0xffffff`) store the low 24 bits of the host address. The primitives and
 * tables live in a few places: the program's own data (packet_buffers and the
 * OTs in world_state, the overlays' tables), the main-RAM arena, and the stack
 * (loading_screen_show links a POLY_F4 and a DR_MODE of its frame). A link is
 * resolved to the address in one of those regions whose low 24 bits it holds;
 * when two regions offer one, the one nearest the primitive that held the link
 * wins (counted as ambiguous; none has been seen).
 */
#include "gpu_internal.h"

#include <stddef.h>
#ifdef _WIN32
#include <windows.h>
#endif

#include <port/memory.h>

typedef struct {
    uintptr_t lo, hi; /* [lo, hi) */
} Region;

static Region regions[3]; /* the program, the arena, the stack */
static int region_count;

static void add_region(uintptr_t lo, uintptr_t hi) {
    if (hi > lo && region_count < (int)(sizeof regions / sizeof regions[0])) {
        regions[region_count].lo = lo;
        regions[region_count].hi = hi;
        region_count++;
    }
}

#ifndef _WIN32
extern char __executable_start[];
extern char _end[];
#endif

static void init_regions(void) {
#ifdef _WIN32
    HMODULE self = GetModuleHandleA(NULL);
    const IMAGE_DOS_HEADER *dos = (const IMAGE_DOS_HEADER *)self;
    const IMAGE_NT_HEADERS *nt = (const IMAGE_NT_HEADERS *)((const char *)self + dos->e_lfanew);

    add_region((uintptr_t)self, (uintptr_t)self + nt->OptionalHeader.SizeOfImage);
#else
    add_region((uintptr_t)__executable_start, (uintptr_t)_end);
#endif
    add_region((uintptr_t)port_main_ram, (uintptr_t)port_main_ram + PORT_MAIN_RAM_BYTES);
    add_region(0, 1); /* the stack, set by each walk */
}

/* a walk starts: the stack region is the walker's callers' frames (the stack grows down);
 * 256 KiB is more than lies between DrawOTag and the frame that holds the table */
void gpu_link_begin(const void *stack_here) {
    if (region_count == 0) {
        init_regions();
    }
    regions[region_count - 1].lo = (uintptr_t)stack_here;
    regions[region_count - 1].hi = (uintptr_t)stack_here + ((uintptr_t)256 << 10);
}

const uint32_t *gpu_link_resolve(uint32_t link, const void *from) {
    uintptr_t here = (uintptr_t)from;
    uintptr_t best = 0, best_dist = 0;
    int found = 0, i;

    if (link & 3) {
        gpu_stats.bad_links++;
        return NULL;
    }
    for (i = 0; i < region_count; i++) {
        uintptr_t window;

        for (window = regions[i].lo & ~(uintptr_t)0xffffff; window < regions[i].hi; window += 0x1000000) {
            uintptr_t p = window | link;

            if (p >= regions[i].lo && p + 4 <= regions[i].hi) {
                uintptr_t dist = p > here ? p - here : here - p;

                if (found == 0 || dist < best_dist) {
                    best = p;
                    best_dist = dist;
                }
                found++;
            }
        }
    }
    if (found == 0) {
        gpu_stats.bad_links++;
        return NULL;
    }
    if (found > 1) {
        gpu_stats.ambiguous_links++;
    }
    return (const uint32_t *)best;
}
