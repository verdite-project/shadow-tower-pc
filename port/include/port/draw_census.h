/*
 * The draw census (comparison build only; tools/draw-census/README.md): which game function made
 * each primitive the M1 reference renderer draws, and which called each VRAM transfer. It exists
 * to ground the M2 renderer plan (docs/M2_RENDERER_PLAN.md) and, until port/gpu is deleted, to
 * count what still draws through the old path. Off unless ST_DRAW_CENSUS names an output file.
 *
 * Safe to include from game code: no host headers, no `long`.
 */
#ifndef PORT_DRAW_CENSUS_H
#define PORT_DRAW_CENSUS_H

#ifdef __cplusplus
extern "C" {
#endif

enum { CENSUS_LOAD, CENSUS_STORE, CENSUS_MOVE, CENSUS_CLEAR, CENSUS_LOAD2, CENSUS_STORE2, CENSUS_CLEAR2 };

/* host side (port/platform/draw_census.c): reads ST_DRAW_CENSUS, called at start-up */
void port_census_init(void);
/* from the -finstrument-functions hooks (port/sdk/timing.c): the game's call stack */
void port_census_enter(const void *fn);
void port_census_exit(const void *fn);
/* from LIBGPU (port/sdk/gpu.c): a VRAM transfer, attributed to the game function that called it */
void port_census_vram(int kind, int x, int y, int w, int h);

/* host side, for port/render's comparison harness: the census's tracking on (without an output
 * file), and the R_PATH_* (port/render_record.h) of a primitive the oracle is about to draw */
void port_census_track(void);
int port_census_prim_path(const void *prim, int from_drawprim);

/* game side (game/st_draw_census_cursor.c): the packet allocator's cursor (world_state.packet->cur,
 * or the scratchpad's sp->prim when `scratch` is set: inside world_draw, model_draw and
 * player_draw_equipment_model), the current buffer's bounds, and which buffer the cursor is in
 * (0, 1; -1 before gfx_init) */
void port_census_cursor(int scratch, void **cur, void **lo, void **hi, int *buf);
/* game side: the packet buffers' whole region (packet_buffers, both buffers) */
void port_census_packet_region(void **lo, void **hi);
/* from LIBGPU.H's addPrim: a primitive linked into an OT, attributed to the linking function */
void port_census_link(const void *prim);

#ifdef __cplusplus
}
#endif

#endif
