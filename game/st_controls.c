/*
 * The PC controls' game side (port/include/port/controls.h; docs/CONTROLS.md): mouse look through the decomp's
 * input hook, and what the host's binding table reads of the game (its button assignment, the buttons it read,
 * whether a menu is open).
 *
 * KF_PORT_HOOK(player_update_look) sits at the end of player_update_look (src/game/player/player_motion.c),
 * after the pad's turning and the pitch limits: the yaw and pitch the host gives are added to the view there,
 * the pitch held to the same limits (3396 .. 700, signed -700 .. 700). The view is the game's own state
 * (viewer.view_rot), so the turn is in the next tick's camera, the hands' aim, saves and save states, as a
 * pad's turn would be. With no mouse movement (and no `look` line in an --input script) the hook adds
 * nothing and writes nothing: the game runs exactly as without it.
 */
#include <kf/lib/types.h>
#include <sys/types.h>
#include <LIBGTE.H>
#include <game/core/data.h>
#include <game/player/equip_slots.h>
#include <game/world/lighting.h>
#include <port/controls.h>
#include <port/host.h>

int port_controls_log;

/* --kbm-log: the hands and their reserves as last logged */
static unsigned short logged_hands[4] = { 0xfffe, 0xfffe, 0xfffe, 0xfffe };

/* the view's pitch as a signed angle: 0 level, + down, - up */
static int signed_pitch(int vx) {
    return ((vx + 2048) & 0xfff) - 2048;
}

void port_hook_player_update_look(void) {
    int yaw = 0, pitch = 0;

    port_controls_take_look(&yaw, &pitch);
    if (yaw != 0) {
        viewer.view_rot.vy = (viewer.view_rot.vy + yaw) & 0xfff;
    }
    if (pitch != 0) {
        int before = signed_pitch(viewer.view_rot.vx), after = before + pitch;

        /* player_update_look's limits: angle_signed_greater(vx, 700) and (3396, vx) */
        if (after > 700) {
            after = 700;
        } else if (after < -700) {
            after = -700;
        }
        pitch = after - before;
        if (pitch != 0) {
            viewer.view_rot.vx = after & 0xfff;
        }
    }
    port_controls_applied(yaw, pitch, viewer.view_rot.vy & 0xfff, signed_pitch(viewer.view_rot.vx));
    if (port_controls_log) {
        port_log("[kbm] vblank %u look yaw %d pitch %d pos %d %d %d held %04x mouse %d %d\n", port_vblank_count,
            viewer.view_rot.vy & 0xfff, signed_pitch(viewer.view_rot.vx), (int)viewer.position.vx,
            (int)viewer.position.vy, (int)viewer.position.vz, pad_state.held & 0xffff, yaw, pitch);
        if (viewer.equipment[EQUIP_SLOT_RIGHT_HAND] != logged_hands[0] ||
                viewer.equipment[EQUIP_SLOT_RIGHT_RESERVE] != logged_hands[1] ||
                viewer.equipment[EQUIP_SLOT_LEFT_HAND] != logged_hands[2] ||
                viewer.equipment[EQUIP_SLOT_LEFT_RESERVE] != logged_hands[3]) {
            logged_hands[0] = viewer.equipment[EQUIP_SLOT_RIGHT_HAND];
            logged_hands[1] = viewer.equipment[EQUIP_SLOT_RIGHT_RESERVE];
            logged_hands[2] = viewer.equipment[EQUIP_SLOT_LEFT_HAND];
            logged_hands[3] = viewer.equipment[EQUIP_SLOT_LEFT_RESERVE];
            port_log("[kbm] vblank %u hands right %d reserve %d left %d reserve %d\n", port_vblank_count,
                logged_hands[0], logged_hands[1], logged_hands[2], logged_hands[3]);
        }
    }
}

unsigned int st_controls_game_button(int pad_action) {
    return pad_action >= 0 && pad_action < 12 ? pad_state.buttons[pad_action] : 0;
}

unsigned int st_controls_game_held(void) {
    return pad_state.held;
}

int st_controls_menu_open(void) {
    return lighting.paused == 1;
}

int st_controls_combo_open(void) {
    return pad_state.combo_timer != 0;
}

int st_controls_hands_busy(void) {
    return viewer.action_timers.word != -1;
}
