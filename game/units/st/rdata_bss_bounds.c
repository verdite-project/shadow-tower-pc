/*
 * Stands in for the decomp's src/units/st/rdata_bss_bounds.c (unit
 * st.rdata_bss_bounds), whose words are link-time addresses of the PS1 image:
 * the FDAT overlay area that starts at ST.EXE's bss end, and the heap above it.
 * Here the overlay area is in the main-RAM arena (port/include/port/memory.h),
 * so main's heap arithmetic and mem_alloc_checked's bounds test work on it as
 * on the PS1.
 * The overlay's bytes are still read there (the read checks them), but the
 * handler table ST.EXE calls is the overlay's native one (game/st_overlay.c).
 */
#include <kf/lib/types.h>
#include <game/core/data.h>
#include <port/memory.h>

/* where the overlay area starts in the arena (the PS1's ST.EXE code and data
 * below it are the host program's) */
#define OVERLAY_AREA_OFFSET 0x10000
/* FDAT_272.BIN's extent with its .bss, the largest overlay: as retail */
#define FDAT_AREA_SIZE 0x43e0

u8 *overlay_area_start;
u8 *overlay_area_end;
u8 *heap_base;

void port_st_bounds_init(void) {
    overlay_area_start = port_main_ram + OVERLAY_AREA_OFFSET;
    overlay_area_end = overlay_area_start + FDAT_AREA_SIZE;
    heap_base = overlay_area_end;
}
