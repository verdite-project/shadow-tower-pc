/*
 * The decomp's KF_PORT_HOOK sites (kf/lib/port_hook.h; the port's copy is
 * port/override/kf/lib/port_hook.h): KF_PORT_HOOK(name, args...) calls port_hook_<name>(args).
 * Each is declared here, with the decomp site it sits at, and defined in port/render/render_hooks.c
 * (or, for a hook that reads game structures, a game-side file under game/render/).
 *
 * Rules (docs/M2_CORE.md "Hooks"): a hook only observes. It never writes game memory, never calls
 * game code, never returns early, and does the same work whichever renderer is selected: it runs
 * on the game's stack, and what it leaves below the stack pointer must not depend on options.
 *
 * Safe to include from game-side code: no host headers, no `long`.
 */
#ifndef PORT_RENDER_HOOKS_H
#define PORT_RENDER_HOOKS_H

#ifdef __cplusplus
extern "C" {
#endif

/* gfx/display.c gfx_begin_frame, last statement: a new picture starts (OTs cleared, the packet
 * cursor reset). Opens a frame record. */
void port_hook_frame_begin(void);
/* gfx/display.c gfx_draw_ot, before DrawOTag: the picture's ordering table is complete. Closes the
 * frame record (it becomes the newest tick). */
void port_hook_frame_draw(void);

/* M2c, the world (game/render/st_render_world.c; docs/M2_WORLD.md):
 * world/world_draw_far.c world_draw, after vis_build_visible: the potentially visible blocks, before
 * the view wedge and the range cut (kept for the extended draw distance). */
void port_hook_world_draw_pvs(void);
/* world/world_draw_far.c world_draw, after the last drawer: the visible blocks, the camera, the
 * lighting and `trans` (VECTOR[n_visible], world_transform_parts' camera translations); records
 * the tick's R_EMIT_WORLD chunk, the projection and the depth cue. */
void port_hook_world_draw(const void *trans);

/* M2d adds the model hooks here, M2e the 2D and frame hooks. */

#ifdef __cplusplus
}
#endif

#endif
