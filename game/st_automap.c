/*
 * The automap's game side (port/include/port/automap.h, docs/AUTOMAP.md): what the map needs from the game's
 * memory, for the host's poll (port/automap/automap.c) at the vblank, on the host's stack.
 *
 * Read only: nothing here writes game memory, and its own globals (none that matter) are in st_sdk, outside the
 * images a save state holds.
 *
 * Ready means: ST.EXE runs, a main-loop frame ran in the last few vblanks (the area's frame hook: never while an
 * area loads, game/st_overlay.c), and no load is under way or asked for (area_state.loading, request_area). (The
 * overlay installed is not always the area's: the stairwell's areas 40 and 41 run area 0's.) Then vis_records and area_collision_buffer hold the area as it is played
 * (the records with the doors' part swaps, src/game/object/objects_update.c SWAP_RECORDS).
 */
#include <kf/lib/types.h>
#include <kf/lib/null.h>
#include <game/area/area.h>
#include <game/core/data.h>
#include <game/world/vis.h>
#include <port/automap.h>
#include <port/host.h>

extern int port_program_current;            /* game/st_overlay.c */
extern unsigned int port_frame_hook_vblank; /* game/st_overlay.c */

#define FRAME_VBLANKS 6 /* a main-loop frame (3 vblanks at 20 Hz) ran this recently */

void st_automap_read(PortAutomapGame *out) {
    memset(out, 0, sizeof *out);
    out->area = -1;
    out->program = port_program_current;
    if (port_program_current != 3 || port_frame_hook_vblank == 0 ||
        port_vblank_count - port_frame_hook_vblank > FRAME_VBLANKS) {
        return;
    }
    if (area_state.loading != 0 || (area_state.request_area != 0xff && area_state.request_area != area_state.area)) {
        return;
    }
    out->ready = 1;
    out->area = area_state.area;
    out->records = (const unsigned char *)vis_records;
    out->collision = (const unsigned char *)area_collision_buffer;
    out->collision_size = 0x9800; /* (bss_heap_arena.c: u_long area_collision_buffer[0x9800 / 4]) */
    out->position[0] = viewer.position.vx;
    out->position[1] = viewer.position.vy;
    out->position[2] = viewer.position.vz;
    out->heading = viewer.view_rot.vy;
    out->block = viewer.block;
}
