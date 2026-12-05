/*
 * TEMPORARY (port/gpu/README.md): ordering-table links back to host addresses.
 *
 * The game links its primitives with 24 bits of their address, as on the PS1:
 * LIBGPU's setaddr()/addPrim() and its own OT macros (mesh_set_ot: `(u_long)p &
 * 0xffffff`) store the low 24 bits of the host address. The primitives and
 * tables live in a few places: the program's own data (packet_buffers and the
 * OTs in world_state, the overlays' tables), the main-RAM arena, and the stack
 * (loading_screen_show links a POLY_F4 and a DR_MODE of its frame). A link is
 * resolved to the address whose low 24 bits it holds in the region of the
 * primitive that held it, else in another region; port/platform/memory.c
 * places the arena so that its low 24 bits never meet the program's. Two
 * answers (the nearest wins) are counted as ambiguous; none has been seen.
 */
#include "gpu_internal.h"

#include <stddef.h>
#ifdef _WIN32
#include <windows.h>
#endif

#include <port/asan.h>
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


static void init_regions(void) {
    size_t lo, hi;

    port_image_data_range(&lo, &hi); /* (port/platform/memory.c: .data and .bss only) */
    add_region(lo, hi);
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

/* the addresses in region i whose low 24 bits are `link`: how many, and the nearest to `here` */
/* An ASan build: a candidate in a redzone or freed space is not the primitive (its .data and .bss grow
 * past the 16 MiB a link spans with the redzones, so a link can have two candidates there) */
#if PORT_ASAN
#define LINK_POISONED(p) __asan_address_is_poisoned((const void *)(p))
#else
#define LINK_POISONED(p) 0
#endif

static int candidates(int i, uint32_t link, uintptr_t here, uintptr_t *best, uintptr_t *best_dist, int found) {
    uintptr_t window;

    for (window = regions[i].lo & ~(uintptr_t)0xffffff; window < regions[i].hi; window += 0x1000000) {
        uintptr_t p = window | link;

        if (p >= regions[i].lo && p + 4 <= regions[i].hi && !LINK_POISONED(p)) {
            uintptr_t dist = p > here ? p - here : here - p;

            if (found == 0 || dist < *best_dist) {
                *best = p;
                *best_dist = dist;
            }
            found++;
        }
    }
    return found;
}

/* A link leads into the region of the primitive that holds it when it can (a table and its
 * packets live together: world_state's OTs and packet_buffers, a stack frame's OT and its
 * primitives); else into whichever region has the address. */
const uint32_t *gpu_link_resolve(uint32_t link, const void *from) {
    uintptr_t here = (uintptr_t)from;
    uintptr_t best = 0, best_dist = 0;
    int found = 0, i, cur = -1;

    if (link & 3) {
        gpu_stats.bad_links++;
        return NULL;
    }
    for (i = region_count - 1; i >= 0; i--) {
        if (here >= regions[i].lo && here < regions[i].hi) {
            cur = i; /* the stack (last) first: it may lie inside another region's range */
            break;
        }
    }
    if (cur >= 0) {
        found = candidates(cur, link, here, &best, &best_dist, 0);
    }
    if (found == 0) {
        for (i = 0; i < region_count; i++) {
            if (i != cur) {
                found = candidates(i, link, here, &best, &best_dist, found);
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
