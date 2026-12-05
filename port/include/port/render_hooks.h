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

/* M2d, the models (game/render/st_render_model.c; docs/M2_MODELS.md):
 * model/model_draw.c player_draw_equipment_model, after its early return: the first-person model of
 * `slot` (0 the weapon, 1 the shield) is about to be drawn (into ot2). Sets the owner of the parts
 * that follow. */
void port_hook_player_draw_equipment_model(unsigned slot);
/* model/model_draw.c model_draw, at entry: `pos` and `anim` point into the owner's record (their
 * address range says what it is: creature, object, item, effect, placement, or a shadow's stack
 * copy); `view` NULL means camera space. Sets the owner of the parts that follow. */
void port_hook_model_draw(unsigned model, const void *pos, const void *anim, const void *view, unsigned part);
/* model/mesh.c mesh_draw_part, model/mesh_nccs.c mesh_draw_part_nccs, model/mesh_div.c
 * mesh_div_draw_part, after their four face drawers: one part, as the drawers had it (the
 * scratchpad, the GTE); records an R_EMIT_MODEL chunk. */
void port_hook_mesh_draw_part(unsigned part, unsigned flags);
void port_hook_mesh_draw_part_nccs(unsigned part, unsigned flags);
void port_hook_mesh_div_draw_part(unsigned part, unsigned flags);

/* M2e adds the 2D and frame hooks here. */

#ifdef __cplusplus
}
#endif

#endif
