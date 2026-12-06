/*
 * PC controls (port/include/port/controls.h; docs/CONTROLS.md): the keyboard and the mouse as pad 1, beside the
 * gamepads, through one binding table kept in settings.ini's [controls] section, and mouse look.
 *
 * Everything here is driven by SDL's events, not by SDL's keyboard or mouse state, so that the synthetic
 * events of --kbm-events (pushed into SDL's own queue at given vblanks) go through exactly the path a real
 * keyboard and mouse take, headless too.
 *
 * What reaches the game (controls.h): pad 1's buttons at each vblank (port_controls_pad_buttons, ORed with
 * the gamepads' by port/platform/platform_sdl.c), and whole yaw / pitch units at each player_update_look
 * (port_controls_take_look, from game/st_controls.c's hook). Both are what an --input script's `press` and
 * `look` lines say, so they replay. Mouse movement is turned into game units here, as a double; the hook takes
 * the whole units and the rest waits for the next tick, so no movement is lost or rounded away.
 *
 * Host code (SDL3).
 */
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>

#include <port/automap.h>
#include <port/controls.h>
#include <port/host.h>
#include <port/replay.h>

#include "../render/render.h"

extern int port_program_current; /* game/st_overlay.c: the running program (3 = ST.EXE) */

/* LIBPAD's bits */
enum {
    PAD_SELECT = 1 << 0,
    PAD_START = 1 << 3,
    PAD_UP = 1 << 4,
    PAD_RIGHT = 1 << 5,
    PAD_DOWN = 1 << 6,
    PAD_LEFT = 1 << 7,
    PAD_L2 = 1 << 8,
    PAD_R2 = 1 << 9,
    PAD_L1 = 1 << 10,
    PAD_R1 = 1 << 11,
    PAD_TRIANGLE = 1 << 12,
    PAD_CIRCLE = 1 << 13,
    PAD_CROSS = 1 << 14,
    PAD_SQUARE = 1 << 15,
};

/* the game's PAD_ACTION_* (src/game/input/pad.c, pad_set_default_buttons) */
enum {
    GAME_FORWARD,
    GAME_BACK,
    GAME_TURN_LEFT,
    GAME_TURN_RIGHT,
    GAME_MOVE_LEFT,
    GAME_MOVE_RIGHT,
    GAME_LOOK_UP,
    GAME_LOOK_DOWN,
    GAME_RIGHT_HAND,
    GAME_LEFT_HAND,
    GAME_EVENT,
    GAME_MAGIC_MENU,
    GAME_NONE = -1,
};

/* inputs: a key's scancode, a mouse button, the wheel */
#define CODE_MOUSE 1000 /* + SDL_BUTTON_LEFT .. SDL_BUTTON_X2 (1 .. 5) */
#define CODE_WHEEL_UP 1100
#define CODE_WHEEL_DOWN 1101
#define CODE_PAD 1200 /* + SDL_GamepadButton */
#define CODE_COUNT (CODE_PAD + SDL_GAMEPAD_BUTTON_COUNT)
#define CODE_NONE (-1)

#define WHEEL_VBLANKS 6      /* a wheel notch is a press this long (two ticks: the game's read sees it) */
#define PLAY_VBLANKS 9       /* in play while player_update_look ran in the last 9 vblanks (3 ticks) */
#define PAGES_VBLANKS 6      /* on a two-page screen while its loop passed menu_page_flip in the last 6 vblanks */
#define MAX_PENDING 1000.0   /* movement waiting for the game, at most (units; a quarter turn is 1024) */
/* 1.0: 0.15 degrees a count (KF4 holyland's RADIANS_PER_PIXEL), in the game's 4096ths of a turn */
#define UNITS_PER_COUNT (4096.0 / 360.0 * 0.15)

static const struct {
    const char *id;
    const char *label;
    int game;           /* in play: the game's button of this PAD_ACTION_* (GAME_NONE: `play` below) */
    unsigned int play;  /* in play, when not the game's (the pad's own buttons) */
    unsigned int menu;  /* out of play */
    const char *defaults;
} actions[PORT_ACT_COUNT] = {
    [PORT_ACT_FORWARD] = { "forward", "Walk forward", GAME_FORWARD, 0, PAD_UP, "W, Up" },
    [PORT_ACT_BACK] = { "back", "Walk back", GAME_BACK, 0, PAD_DOWN, "S, Down" },
    [PORT_ACT_STRAFE_LEFT] = { "strafe_left", "Step left", GAME_MOVE_LEFT, 0, PAD_LEFT, "A" },
    [PORT_ACT_STRAFE_RIGHT] = { "strafe_right", "Step right", GAME_MOVE_RIGHT, 0, PAD_RIGHT, "D" },
    [PORT_ACT_TURN_LEFT] = { "turn_left", "Turn left", GAME_TURN_LEFT, 0, PAD_LEFT, "Q, Left" },
    [PORT_ACT_TURN_RIGHT] = { "turn_right", "Turn right", GAME_TURN_RIGHT, 0, PAD_RIGHT, "E, Right" },
    [PORT_ACT_LOOK_UP] = { "look_up", "Look up", GAME_LOOK_UP, 0, PAD_L2, "R, PageUp" },
    [PORT_ACT_LOOK_DOWN] = { "look_down", "Look down", GAME_LOOK_DOWN, 0, PAD_R2, "V, PageDown" },
    [PORT_ACT_LOOK_CENTER] = { "look_center", "Level the view", GAME_NONE, 0, 0, "Home" },
    [PORT_ACT_RIGHT_HAND] = { "right_hand", "Right hand (attack)", GAME_RIGHT_HAND, 0, PAD_TRIANGLE,
        "Space, Mouse Left" },
    [PORT_ACT_LEFT_HAND] = { "left_hand", "Left hand", GAME_LEFT_HAND, 0, PAD_SQUARE, "Left Ctrl, Mouse Right" },
    [PORT_ACT_CAST_RIGHT] = { "cast_right", "Right hand's magic", GAME_NONE, 0, 0, "1, Mouse X2" },
    [PORT_ACT_CAST_LEFT] = { "cast_left", "Left hand's magic", GAME_NONE, 0, 0, "2, Mouse X1" },
    [PORT_ACT_SWAP_RIGHT] = { "swap_right", "Swap right hand with reserve", GAME_NONE, 0, 0, "G, Wheel Up" },
    [PORT_ACT_SWAP_LEFT] = { "swap_left", "Swap left hand with reserve", GAME_NONE, 0, 0, "T, Wheel Down" },
    [PORT_ACT_INTERACT] = { "interact", "Examine, take, use; confirm", GAME_EVENT, 0, PAD_CROSS,
        "F, Mouse Middle" },
    [PORT_ACT_QUICK_ITEMS] = { "quick_items", "Quick items; cancel", GAME_MAGIC_MENU, 0, PAD_CIRCLE, "X" },
    [PORT_ACT_MENU] = { "menu", "Menu (in menus: back)", GAME_NONE, PAD_SELECT, PAD_CIRCLE, "Escape" },
    [PORT_ACT_PAUSE] = { "pause", "Pause (START)", GAME_NONE, PAD_START, PAD_START, "Return" },
    [PORT_ACT_PAD_L1] = { "pad_l1", "L1 (a menu's previous page)", GAME_NONE, PAD_L1, PAD_L1, "Z" },
    [PORT_ACT_PAD_R1] = { "pad_r1", "R1 (a menu's next page)", GAME_NONE, PAD_R1, PAD_R1, "C" },
    [PORT_ACT_CANCEL] = { "cancel", "CIRCLE (cancel)", GAME_NONE, PAD_CIRCLE, PAD_CIRCLE, "Backspace" },
    [PORT_ACT_RELEASE_MOUSE] = { "release_mouse", "Let the mouse go / take it back", GAME_NONE, 0, 0, "F8" },
    [PORT_ACT_MAP] = { "map", "Map (the automap; on in the Map tab)", GAME_NONE, 0, 0, "M" },
};

#define DEFAULT_SENSITIVITY 1.0

static int binds[PORT_ACT_COUNT][PORT_CONTROLS_MAX_BINDS];
static double sensitivity = DEFAULT_SENSITIVITY;
static int invert_y;
static int mouse_look = 1;
static int mouse_lead = 1;

/* the command line's mouse settings (over the file's): -1 not given */
static double cl_sensitivity = -1.0;
static int cl_invert_y = -1, cl_mouse_look = -1, cl_mouse_lead = -1;

static unsigned char held[CODE_COUNT];      /* down, from the events */
static unsigned char swallowed[CODE_COUNT]; /* down across a change of mode (or a click that took the mouse
                                               back): nothing until let go */
static unsigned int wheel_until[2];         /* vblank until which a wheel notch holds */

static SDL_Window *window;
static int focused = 1;
static int wants_capture = 1; /* the player has not let the mouse go (release_mouse) */
static int captured;          /* SDL's relative mouse mode is on */
static int blocked;           /* the F1 menu is open */
static int listen_action = -1, listen_slot;

/* mouse look */
static double pending_yaw, pending_pitch; /* units the game has not taken yet (the rest of a unit included) */
static int turned_yaw, turned_pitch;      /* what the hook applied, all told (the lead's count) */
static int camera_yaw, camera_pitch;      /* that count when the last camera was captured */
static int view_pitch;                    /* the view's signed pitch after the last hook */
static unsigned int last_look_vblank;
static int look_seen;
static unsigned int last_pages_vblank; /* KF_PORT_HOOK(menu_page_flip) */
static int pages_seen;
static int was_in_play = -1;

/* the combination keys (pad_read's two-press combinations, PAD_COMBO_*): the first button, then the hand */
#define COMBOS 4
#define COMBO_GIVE_UP_VBLANKS 90 /* a swap waits for the combination window and the hands at most this long */
static const struct {
    int action;
    int first; /* GAME_MAGIC_MENU (cast) or GAME_EVENT (swap) */
    int hand;
    int swap;  /* one swap a press, completed once started (a wheel notch is shorter than the wait) */
} combos[COMBOS] = {
    { PORT_ACT_CAST_RIGHT, GAME_MAGIC_MENU, GAME_RIGHT_HAND, 0 },
    { PORT_ACT_CAST_LEFT, GAME_MAGIC_MENU, GAME_LEFT_HAND, 0 },
    { PORT_ACT_SWAP_RIGHT, GAME_EVENT, GAME_RIGHT_HAND, 1 },
    { PORT_ACT_SWAP_LEFT, GAME_EVENT, GAME_LEFT_HAND, 1 },
};
/* the magic keys: 0 not held, 1 CIRCLE given, 2 the hand too. The swap keys: 0 idle, 1 waiting for the
 * combination window to close and the hands to rest, 2 CROSS given, 3 the hand too, 4 done (until let go) */
static int combo_stage[COMBOS];
static unsigned int combo_since[COMBOS]; /* the swap's vblank of its press */

/* --kbm-events */
typedef struct {
    unsigned int vblank;
    SDL_Event e;
} SynthEvent;

static const char *synth_path;
static SynthEvent *synth;
static int synth_count, synth_next;

/* ---- names ------------------------------------------------------------------------------------- */

static const char *const mouse_names[] = { NULL, "Mouse Left", "Mouse Middle", "Mouse Right", "Mouse X1",
    "Mouse X2" };

static const char *code_name(int code) {
    if (code >= CODE_PAD && code < CODE_COUNT) {
        static char names[SDL_GAMEPAD_BUTTON_COUNT][40];
        const char *s = SDL_GetGamepadStringForButton((SDL_GamepadButton)(code - CODE_PAD));

        if (s == NULL) {
            return "";
        }
        snprintf(names[code - CODE_PAD], sizeof names[0], "Pad %s", s);
        return names[code - CODE_PAD];
    }
    if (code >= CODE_MOUSE + 1 && code <= CODE_MOUSE + 5) {
        return mouse_names[code - CODE_MOUSE];
    }
    if (code == CODE_WHEEL_UP) {
        return "Wheel Up";
    }
    if (code == CODE_WHEEL_DOWN) {
        return "Wheel Down";
    }
    if (code > 0 && code < SDL_SCANCODE_COUNT) {
        return SDL_GetScancodeName((SDL_Scancode)code);
    }
    return "";
}

static int code_of(const char *name) {
    int i;

    if (name == NULL || *name == 0) {
        return CODE_NONE;
    }
    for (i = 1; i <= 5; i++) {
        if (SDL_strcasecmp(name, mouse_names[i]) == 0) {
            return CODE_MOUSE + i;
        }
    }
    if (SDL_strcasecmp(name, "Wheel Up") == 0) {
        return CODE_WHEEL_UP;
    }
    if (SDL_strcasecmp(name, "Wheel Down") == 0) {
        return CODE_WHEEL_DOWN;
    }
    if (SDL_strncasecmp(name, "Pad ", 4) == 0) {
        SDL_GamepadButton b = SDL_GetGamepadButtonFromString(name + 4);

        return b != SDL_GAMEPAD_BUTTON_INVALID ? CODE_PAD + (int)b : CODE_NONE;
    }
    i = (int)SDL_GetScancodeFromName(name);
    return i > 0 ? i : CODE_NONE;
}

/* "W, Up" into the action's slots; -1 when a name is not a key or button (the others are kept) */
static int parse_binds(int action, const char *text) {
    char buf[256];
    char *p, *item;
    int slot = 0, bad = 0;

    for (slot = 0; slot < PORT_CONTROLS_MAX_BINDS; slot++) {
        binds[action][slot] = CODE_NONE;
    }
    slot = 0;
    snprintf(buf, sizeof buf, "%s", text);
    for (item = buf; item != NULL && slot < PORT_CONTROLS_MAX_BINDS; item = p) {
        char *end;
        int code;

        p = strchr(item, ',');
        if (p != NULL) {
            *p++ = 0;
        }
        while (isspace((unsigned char)*item)) {
            item++;
        }
        end = item + strlen(item);
        while (end > item && isspace((unsigned char)end[-1])) {
            *--end = 0;
        }
        if (*item == 0) {
            continue;
        }
        code = code_of(item);
        if (code == CODE_NONE) {
            port_log("[controls] %s: no key or button named \"%s\"\n", actions[action].id, item);
            bad = 1;
            continue;
        }
        binds[action][slot++] = code;
    }
    return bad ? -1 : 0;
}

/* ---- the API ------------------------------------------------------------------------------------ */

int port_controls_action_count(void) {
    return PORT_ACT_COUNT;
}

const char *port_controls_action_id(int action) {
    return action >= 0 && action < PORT_ACT_COUNT ? actions[action].id : "";
}

const char *port_controls_action_label(int action) {
    return action >= 0 && action < PORT_ACT_COUNT ? actions[action].label : "";
}

const char *port_controls_binding(int action, int slot) {
    if (action < 0 || action >= PORT_ACT_COUNT || slot < 0 || slot >= PORT_CONTROLS_MAX_BINDS) {
        return "";
    }
    return binds[action][slot] == CODE_NONE ? "" : code_name(binds[action][slot]);
}

int port_controls_set_binding(int action, int slot, const char *name) {
    int code = code_of(name);

    if (action < 0 || action >= PORT_ACT_COUNT || slot < 0 || slot >= PORT_CONTROLS_MAX_BINDS) {
        return -1;
    }
    if (code == CODE_NONE && name != NULL && *name != 0) {
        return -1;
    }
    binds[action][slot] = code;
    return 0;
}

void port_controls_reset_defaults(void) {
    int a;

    for (a = 0; a < PORT_ACT_COUNT; a++) {
        parse_binds(a, actions[a].defaults);
    }
    sensitivity = DEFAULT_SENSITIVITY;
    invert_y = 0;
    mouse_look = 1;
    mouse_lead = 1;
}

double port_controls_mouse_sensitivity(void) {
    return sensitivity;
}

void port_controls_set_mouse_sensitivity(double s) {
    sensitivity = s < 0.05 ? 0.05 : s > 20.0 ? 20.0 : s;
}

int port_controls_mouse_invert_y(void) {
    return invert_y;
}

void port_controls_set_mouse_invert_y(int invert) {
    invert_y = invert != 0;
}

int port_controls_mouse_look(void) {
    return mouse_look;
}

void port_controls_set_mouse_look(int on) {
    mouse_look = on != 0;
}

int port_controls_mouse_lead(void) {
    return mouse_lead;
}

void port_controls_set_mouse_lead(int on) {
    mouse_lead = on != 0;
}

void port_controls_listen(int action, int slot) {
    if (action >= 0 && action < PORT_ACT_COUNT && slot >= 0 && slot < PORT_CONTROLS_MAX_BINDS) {
        listen_action = action;
        listen_slot = slot;
    } else {
        listen_action = -1;
    }
}

int port_controls_listening(void) {
    return listen_action >= 0;
}

/* ---- the mouse held ------------------------------------------------------------------------------ */

static void update_capture(void) {
    int want = window != NULL && focused && wants_capture && !blocked && synth_path == NULL;

    if (want != captured && window != NULL) {
        SDL_SetWindowRelativeMouseMode(window, want);
        captured = want;
    }
}

/* everything held is ignored until let go (a change of mode, the F1 menu) */
static void swallow_all(void) {
    int c;

    for (c = 0; c < CODE_COUNT; c++) {
        swallowed[c] = held[c];
    }
    wheel_until[0] = wheel_until[1] = 0;
    memset(combo_stage, 0, sizeof combo_stage);
}

static void release_all(void) {
    memset(held, 0, sizeof held);
    memset(swallowed, 0, sizeof swallowed);
    wheel_until[0] = wheel_until[1] = 0;
    memset(combo_stage, 0, sizeof combo_stage);
    pending_yaw = pending_pitch = 0.0;
}

void port_controls_set_window(void *w) {
    window = w;
    update_capture();
}

void port_controls_set_blocked(int b) {
    b = b != 0;
    if (b == blocked) {
        return;
    }
    blocked = b;
    swallow_all();
    pending_yaw = pending_pitch = 0.0;
    update_capture();
}

/* the mouse can play: held (or synthetic), not blocked */
static int mouse_live(void) {
    return (captured || synth_path != NULL) && !blocked;
}

/* in play: player_update_look ran in the last few vblanks (the player walks) and no menu is open */
static int in_play(void) {
    return look_seen && port_program_current == 3 && port_vblank_count - last_look_vblank <= PLAY_VBLANKS &&
           !st_controls_menu_open();
}

/* ---- events -------------------------------------------------------------------------------------- */

static int listen_take(int code) {
    if (code == SDL_SCANCODE_ESCAPE) {
        port_log("[controls] rebinding cancelled\n");
    } else {
        binds[listen_action][listen_slot] = code;
        port_log("[controls] %s slot %d = %s\n", actions[listen_action].id, listen_slot, code_name(code));
    }
    listen_action = -1;
    held[code] = 1;
    swallowed[code] = 1; /* (its release does nothing either) */
    return 1;
}

static int is_combo(int a);

static int bound_to(int code, int action) {
    int s;

    for (s = 0; s < PORT_CONTROLS_MAX_BINDS; s++) {
        if (binds[action][s] == code) {
            return 1;
        }
    }
    return 0;
}

static void press(int code) {
    held[code] = 1;
    if (bound_to(code, PORT_ACT_RELEASE_MOUSE) && !swallowed[code]) {
        wants_capture = !wants_capture;
        update_capture();
        port_log("[controls] mouse %s\n", wants_capture ? "taken back" : "let go");
    }
    if (bound_to(code, PORT_ACT_MAP) && !swallowed[code] && !blocked) {
        port_automap_set_full_open(1); /* (only in play, with the automap on; it closes in its own view) */
    }
}

/* the code of a press event (a key, a mouse button, a controller button down); CODE_NONE for anything else */
static int press_code(const SDL_Event *e) {
    switch (e->type) {
    case SDL_EVENT_KEY_DOWN:
        return !e->key.repeat && e->key.scancode > 0 && e->key.scancode < SDL_SCANCODE_COUNT ? (int)e->key.scancode
                                                                                           : CODE_NONE;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        return e->button.button >= 1 && e->button.button <= 5 ? CODE_MOUSE + e->button.button : CODE_NONE;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        return e->gbutton.button < SDL_GAMEPAD_BUTTON_COUNT ? CODE_PAD + e->gbutton.button : CODE_NONE;
    default:
        return CODE_NONE;
    }
}

int port_controls_event_is(const void *sdl_event, int action) {
    int code = press_code(sdl_event);

    return code != CODE_NONE && action >= 0 && action < PORT_ACT_COUNT && bound_to(code, action);
}

int port_controls_pad_reserved(int sdl_button) {
    int code = CODE_PAD + sdl_button, a;

    if (sdl_button < 0 || sdl_button >= SDL_GAMEPAD_BUTTON_COUNT) {
        return 0;
    }
    for (a = 0; a < PORT_ACT_COUNT; a++) {
        if (actions[a].game == GAME_NONE && actions[a].play == 0 && actions[a].menu == 0 && !is_combo(a) &&
            a != PORT_ACT_LOOK_CENTER && bound_to(code, a)) {
            return 1;
        }
    }
    return 0;
}

static void release(int code) {
    held[code] = 0;
    swallowed[code] = 0;
}

int port_controls_event(const void *sdl_event) {
    const SDL_Event *e = sdl_event;
    int code;

    switch (e->type) {
    case SDL_EVENT_KEY_DOWN:
        if (e->key.repeat || e->key.scancode <= 0 || e->key.scancode >= SDL_SCANCODE_COUNT) {
            return 0;
        }
        code = (int)e->key.scancode;
        if (listen_action >= 0) {
            return listen_take(code);
        }
        if (code == SDL_SCANCODE_RETURN && (e->key.mod & SDL_KMOD_ALT)) {
            held[code] = swallowed[code] = 1; /* Alt+Enter is the full screen's */
            return 0;
        }
        press(code);
        return 0;
    case SDL_EVENT_KEY_UP:
        if (e->key.scancode > 0 && e->key.scancode < SDL_SCANCODE_COUNT) {
            release((int)e->key.scancode);
        }
        return 0;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        if (e->button.button < 1 || e->button.button > 5) {
            return 0;
        }
        code = CODE_MOUSE + e->button.button;
        if (listen_action >= 0) {
            return listen_take(code);
        }
        if (!mouse_live()) {
            /* a click in the window takes the mouse back (and does nothing else) */
            held[code] = swallowed[code] = 1;
            if (!blocked && window != NULL && focused && !wants_capture) {
                wants_capture = 1;
                update_capture();
                return 1;
            }
            return 0;
        }
        press(code);
        return 0;
    case SDL_EVENT_MOUSE_BUTTON_UP:
        if (e->button.button >= 1 && e->button.button <= 5) {
            release(CODE_MOUSE + e->button.button);
        }
        return 0;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        if (e->gbutton.button >= SDL_GAMEPAD_BUTTON_COUNT) {
            return 0;
        }
        code = CODE_PAD + e->gbutton.button;
        if (listen_action >= 0) {
            return listen_take(code);
        }
        press(code);
        return 0;
    case SDL_EVENT_GAMEPAD_BUTTON_UP:
        if (e->gbutton.button < SDL_GAMEPAD_BUTTON_COUNT) {
            release(CODE_PAD + e->gbutton.button);
        }
        return 0;
    case SDL_EVENT_MOUSE_WHEEL:
        if (e->wheel.y == 0.0f) {
            return 0;
        }
        code = e->wheel.y > 0.0f ? CODE_WHEEL_UP : CODE_WHEEL_DOWN;
        if (listen_action >= 0) {
            return listen_take(code);
        }
        if (mouse_live()) {
            wheel_until[code - CODE_WHEEL_UP] = port_vblank_count + WHEEL_VBLANKS;
        }
        return 0;
    case SDL_EVENT_MOUSE_MOTION:
        if (mouse_live() && mouse_look && in_play()) {
            double k = UNITS_PER_COUNT * sensitivity;

            /* right turns right (the yaw falls: TURN_RIGHT subtracts), down looks down (the pitch rises) */
            pending_yaw -= (double)e->motion.xrel * k;
            pending_pitch += (double)(invert_y ? -e->motion.yrel : e->motion.yrel) * k;
            pending_yaw = pending_yaw > MAX_PENDING ? MAX_PENDING : pending_yaw < -MAX_PENDING ? -MAX_PENDING : pending_yaw;
            pending_pitch = pending_pitch > MAX_PENDING ? MAX_PENDING
                            : pending_pitch < -MAX_PENDING ? -MAX_PENDING
                                                            : pending_pitch;
        }
        return 0;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        if (synth_path == NULL || e->window.windowID == 0) {
            focused = 0;
            release_all();
            update_capture();
        }
        return 0;
    case SDL_EVENT_WINDOW_FOCUS_GAINED:
        focused = 1;
        update_capture();
        return 0;
    default:
        return 0;
    }
}

void port_controls_sample_mouse(void) {
    SDL_Event ev[32];
    int n, i;

    if (!mouse_live() || !mouse_look || !mouse_lead) {
        return;
    }
    SDL_PumpEvents();
    /* only the motion: the rest waits for the vblank's event pump */
    while ((n = SDL_PeepEvents(ev, 32, SDL_GETEVENT, SDL_EVENT_MOUSE_MOTION, SDL_EVENT_MOUSE_MOTION)) > 0) {
        for (i = 0; i < n; i++) {
            port_controls_event(&ev[i]);
        }
    }
}

/* ---- pad 1 ---------------------------------------------------------------------------------------- */

static int code_live(int code) {
    if (code == CODE_WHEEL_UP || code == CODE_WHEEL_DOWN) {
        return port_vblank_count < wheel_until[code - CODE_WHEEL_UP];
    }
    if (code >= CODE_MOUSE && code <= CODE_MOUSE + 5 && !mouse_live()) {
        return 0;
    }
    return held[code] && !swallowed[code];
}

/* the buttons action `a` presses (not the magic keys) in play or out of it */
static unsigned int action_bits(int a, int play) {
    if (!play) {
        return actions[a].menu;
    }
    if (a == PORT_ACT_LOOK_CENTER) {
        return st_controls_game_button(GAME_LOOK_UP) | st_controls_game_button(GAME_LOOK_DOWN);
    }
    return actions[a].game != GAME_NONE ? st_controls_game_button(actions[a].game) : actions[a].play;
}

/* a combination key (magic, swap): its buttons come from combo() */
static int is_combo(int a) {
    return a == PORT_ACT_CAST_RIGHT || a == PORT_ACT_CAST_LEFT || a == PORT_ACT_SWAP_RIGHT ||
           a == PORT_ACT_SWAP_LEFT;
}

/* the buttons input `code` presses in play or out of it (out of play the mouse's left and right buttons are
 * CROSS and CIRCLE, whatever they are bound to); with `casts`, a combination key's too (as a value to compare:
 * CIRCLE in play, nothing out of it) */
static unsigned int code_bits(int code, int play, int casts) {
    unsigned int bits = 0;
    int a, s;

    if (!play && code == CODE_MOUSE + SDL_BUTTON_LEFT) {
        return PAD_CROSS;
    }
    if (!play && code == CODE_MOUSE + SDL_BUTTON_RIGHT) {
        return PAD_CIRCLE;
    }
    for (a = 0; a < PORT_ACT_COUNT; a++) {
        for (s = 0; s < PORT_CONTROLS_MAX_BINDS; s++) {
            if (binds[a][s] == code) {
                bits |= is_combo(a) ? (casts && play ? PAD_CIRCLE : 0) : action_bits(a, play);
            }
        }
    }
    return bits;
}

static int action_held(int action) {
    int s;

    for (s = 0; s < PORT_CONTROLS_MAX_BINDS; s++) {
        if (binds[action][s] != CODE_NONE && code_live(binds[action][s])) {
            return 1;
        }
    }
    return 0;
}

/* the combination keys. pad_read (src/game/input/pad.c) makes a combination of two presses of the hand, event and
 * magic/menu buttons in a row, the second within game_settings.combo_window vblanks of the first:
 * - a magic key (PAD_COMBO_CAST_*: magic/menu, then the hand): CIRCLE first, then the hand once the game has read
 *   CIRCLE (pad_state.held), both held while the key is;
 * - a swap key (PAD_COMBO_SWAP_*: event, then the hand; player_update_hands swaps the hand with its reserve):
 *   CROSS first, then the hand once the game has read CROSS, then nothing once it has read the hand (a held hand
 *   would raise the shield or hold back the weapon gauge), until the key is let go. One swap a press: once
 *   pressed it runs to its end (a wheel notch is 6 vblanks) unless play ends.
 * A key's first press waits while the game's combination window is open (an attack, an examine or the quick
 * items pressed in the last 20 vblanks): pressed then, it would end that window instead of starting its own, and
 * CROSS would examine, CIRCLE open the quick items. A swap also waits while a hand's action is under way, when
 * player_update_hands swaps nothing, and while the game holds CROSS or the hand already (F or Space held: no
 * press could be seen); it gives up after COMBO_GIVE_UP_VBLANKS. */
static unsigned int combo(int which, int play, int down) {
    unsigned int first = st_controls_game_button(combos[which].first);
    unsigned int hand = st_controls_game_button(combos[which].hand);
    int *stage = &combo_stage[which];

    if (!play || (!combos[which].swap && !down)) {
        *stage = 0;
        return 0;
    }
    if (!combos[which].swap) {
        if (*stage == 0 && !st_controls_combo_open()) {
            *stage = 1;
        } else if (*stage == 1 && (st_controls_game_held() & first) != 0) {
            *stage = 2;
        }
        return *stage == 2 ? first | hand : *stage == 1 ? first : 0;
    }
    if (*stage == 0) {
        if (!down) {
            return 0;
        }
        *stage = 1;
        combo_since[which] = port_vblank_count;
    }
    if (*stage >= 1 && *stage <= 3 && port_vblank_count - combo_since[which] > COMBO_GIVE_UP_VBLANKS) {
        port_log("[controls] %s: gave up (the hands stayed busy or the game read no pad)\n",
            actions[combos[which].action].id);
        *stage = 4;
    }
    if (*stage == 1 && !st_controls_combo_open() && !st_controls_hands_busy() &&
            (st_controls_game_held() & (first | hand)) == 0) {
        *stage = 2;
    } else if (*stage == 2 && (st_controls_game_held() & first) != 0) {
        *stage = 3;
    } else if (*stage == 3 && (st_controls_game_held() & hand) != 0) {
        *stage = 4;
    }
    if (*stage == 4) {
        if (!down) {
            *stage = 0;
        }
        return 0;
    }
    return *stage == 3 ? first | hand : *stage == 2 ? first : 0;
}

static unsigned int last_logged_bits;
static int last_logged_play = -1;

unsigned int port_controls_pad_buttons(void) {
    unsigned int bits = 0;
    int play = in_play(), c;

    if (play != was_in_play) {
        /* a key or button held as play starts or stops whose buttons differ between the two (A: L1 in play,
         * LEFT in a menu; Escape: SELECT, CIRCLE; the mouse's left button: attack, confirm) does nothing until
         * let go: the key that closed a menu does not act in play, a click in play does not confirm in the
         * menu that opened. W held across a load or a door keeps walking (UP either way). */
        if (was_in_play != -1) {
            for (c = 0; c < CODE_COUNT; c++) {
                if (held[c] && code_bits(c, play, 1) != code_bits(c, !play, 1)) {
                    swallowed[c] = 1;
                }
            }
            memset(combo_stage, 0, sizeof combo_stage);
        }
        was_in_play = play;
        pending_yaw = pending_pitch = 0.0;
    }
    if (blocked || listen_action >= 0) {
        return 0;
    }
    for (c = 0; c < CODE_COUNT; c++) {
        if ((held[c] || c >= CODE_WHEEL_UP) && code_live(c)) {
            bits |= code_bits(c, play, 0);
        }
    }
    if (!play && pages_seen && port_vblank_count - last_pages_vblank <= PAGES_VBLANKS) {
        /* a screen whose only sideways input is its two pages, L1 and R1 (the area list, a creature's entry):
         * the left and right keys (A, D, Q, E, the arrows) flip them, as the arrow it draws suggests */
        bits = (bits & ~(PAD_LEFT | PAD_RIGHT)) | ((bits & PAD_LEFT) ? PAD_L1 : 0) | ((bits & PAD_RIGHT) ? PAD_R1 : 0);
    }
    for (c = 0; c < COMBOS; c++) {
        bits |= combo(c, play, action_held(combos[c].action));
    }
    if (port_controls_log && ((bits & 0xffff) != last_logged_bits || play != last_logged_play)) {
        last_logged_bits = bits & 0xffff;
        last_logged_play = play;
        port_log("[kbm] vblank %u pad %04x %s\n", port_vblank_count, last_logged_bits, play ? "play" : "menu");
    }
    return bits & 0xffff;
}

/* ---- mouse look ------------------------------------------------------------------------------------ */

void port_hook_menu_page_flip(void) {
    last_pages_vblank = port_vblank_count;
    pages_seen = 1;
}

void port_controls_take_look(int *yaw, int *pitch) {
    *yaw = *pitch = 0;
    last_look_vblank = port_vblank_count;
    look_seen = 1;
    if (port_options.input != NULL) {
        port_input_take_look(port_vblank_count, yaw, pitch); /* a replay: its `look` lines */
        return;
    }
    if (!mouse_look || blocked) {
        pending_yaw = pending_pitch = 0.0;
        return;
    }
    /* the whole units (towards zero); the rest waits for the next tick */
    *yaw = (int)pending_yaw;
    *pitch = (int)pending_pitch;
    pending_yaw -= *yaw;
    pending_pitch -= *pitch;
}

void port_controls_applied(int yaw, int pitch, int view_yaw, int vpitch) {
    (void)view_yaw;
    turned_yaw += yaw;
    turned_pitch += pitch;
    view_pitch = vpitch;
    if (pitch != 0 || vpitch <= -700 || vpitch >= 700) {
        /* at a limit the movement past it is gone, not kept for later */
        if ((vpitch >= 700 && pending_pitch > 0) || (vpitch <= -700 && pending_pitch < 0)) {
            pending_pitch = 0.0;
        }
    }
}

void port_controls_camera_captured(void) {
    camera_yaw = turned_yaw;
    camera_pitch = turned_pitch;
}

void port_controls_camera_turn(int *yaw, int *pitch) {
    *yaw = camera_yaw;
    *pitch = camera_pitch;
}

int port_controls_lead(double *yaw, double *pitch) {
    double p;

    *yaw = *pitch = 0.0;
    if (!mouse_lead || !mouse_look || port_options.input != NULL || !mouse_live() || !in_play()) {
        return 0;
    }
    p = (double)view_pitch + pending_pitch;
    p = p > 700.0 ? 700.0 : p < -700.0 ? -700.0 : p;
    *yaw = (double)turned_yaw + pending_yaw;
    *pitch = (double)turned_pitch + p - (double)view_pitch;
    return 1;
}

void port_controls_state_loaded(void) {
    release_all();
    swallow_all();
    look_seen = 0;
    pages_seen = 0;
    /* --kbm-events: the events before the state's vblank belong to the run that saved it */
    while (synth_next < synth_count && synth[synth_next].vblank <= port_vblank_count) {
        synth_next++;
    }
    was_in_play = -1;
}

/* ---- the settings file ------------------------------------------------------------------------------- */

static const char *settings_path(void) {
    const char *p = render_settings.settings_path;

    return p != NULL && strcmp(p, "none") != 0 ? p : NULL;
}

int port_controls_is_key(const char *key) {
    int a;

    if (strcmp(key, "mouse_sensitivity") == 0 || strcmp(key, "mouse_invert_y") == 0 || strcmp(key, "mouse_look") == 0
        || strcmp(key, "mouse_lead") == 0) {
        return 1;
    }
    for (a = 0; a < PORT_ACT_COUNT; a++) {
        if (strcmp(key, actions[a].id) == 0) {
            return 1;
        }
    }
    return 0;
}

/* "key = value" of the [controls] section (value: the rest of the line, trimmed) */
static void set_key(const char *path, const char *key, const char *value) {
    int a;

    if (strcmp(key, "mouse_sensitivity") == 0) {
        port_controls_set_mouse_sensitivity(atof(value));
        return;
    }
    if (strcmp(key, "mouse_invert_y") == 0) {
        invert_y = atoi(value) != 0;
        return;
    }
    if (strcmp(key, "mouse_look") == 0) {
        mouse_look = atoi(value) != 0;
        return;
    }
    if (strcmp(key, "mouse_lead") == 0) {
        mouse_lead = atoi(value) != 0;
        return;
    }
    for (a = 0; a < PORT_ACT_COUNT; a++) {
        if (strcmp(key, actions[a].id) == 0) {
            parse_binds(a, value);
            return;
        }
    }
    port_log("[controls] %s: ignoring %s = %s\n", path, key, value);
}

/* the [controls] section of the file; 1 when it has one */
static int read_settings(const char *path) {
    FILE *f = fopen(path, "r");
    char line[512];
    int in_section = 0, found = 0;

    if (f == NULL) {
        return 0;
    }
    while (fgets(line, sizeof line, f)) {
        char *p = line, *eq, *end, *hash;

        while (isspace((unsigned char)*p)) {
            p++;
        }
        if (*p == '[') {
            in_section = strncmp(p, "[controls]", 10) == 0;
            found |= in_section;
            continue;
        }
        if (!in_section || *p == '#' || *p == 0 || (eq = strchr(p, '=')) == NULL) {
            continue;
        }
        *eq = 0;
        for (end = eq; end > p && isspace((unsigned char)end[-1]);) {
            *--end = 0;
        }
        eq++;
        if ((hash = strchr(eq, '#')) != NULL) {
            *hash = 0;
        }
        while (isspace((unsigned char)*eq)) {
            eq++;
        }
        for (end = eq + strlen(eq); end > eq && isspace((unsigned char)end[-1]);) {
            *--end = 0;
        }
        if (port_controls_is_key(p)) {
            set_key(path, p, eq);
        } /* (else a general key an earlier build appended after the section: port/render/render.c reads it) */
    }
    fclose(f);
    return found;
}

void port_controls_write_section(void *file) {
    FILE *f = file;
    int a, s;

    fprintf(f, "[controls]\n"
               "# The keyboard and mouse (docs/CONTROLS.md). Each action takes up to %d keys or mouse buttons,\n"
               "# comma-separated: SDL's key names (W, Up, Space, Left Ctrl, PageUp, Return, Escape, F8, ...),\n"
               "# Mouse Left, Mouse Right, Mouse Middle, Mouse X1, Mouse X2, Wheel Up, Wheel Down, a controller's\n"
               "# Pad a, Pad b, Pad x, Pad y, Pad back, Pad start, Pad leftshoulder, Pad rightstick, ...; empty: none.\n"
               "# In play the game's actions press the buttons of the game's own button configuration.\n"
               "# mouse_sensitivity: 1.0 turns 0.15 degrees a mouse count (0.05 .. 20)\n"
               "mouse_sensitivity = %.3f\n"
               "mouse_invert_y = %d\n"
               "# turn and look with the mouse\n"
               "mouse_look = %d\n"
               "# the picture turns with the mouse at once, before the game's next 20 Hz tick takes the turn\n"
               "mouse_lead = %d\n",
        PORT_CONTROLS_MAX_BINDS, sensitivity, invert_y, mouse_look, mouse_lead);
    for (a = 0; a < PORT_ACT_COUNT; a++) {
        int n = 0;

        fprintf(f, "%s =", actions[a].id);
        for (s = 0; s < PORT_CONTROLS_MAX_BINDS; s++) {
            if (binds[a][s] != CODE_NONE) {
                fprintf(f, "%s %s", n++ > 0 ? "," : "", code_name(binds[a][s]));
            }
        }
        fprintf(f, "\n");
    }
}

int port_controls_save(void) {
    if (settings_path() == NULL) {
        return -1;
    }
    return render_settings_write_controls(); /* (the whole file, [controls] afresh, in the file's layout) */
}

/* ---- --kbm-events ------------------------------------------------------------------------------------ */

static int load_synthetic(const char *path) {
    FILE *f = fopen(path, "r");
    char line[256];

    if (f == NULL) {
        port_log("[controls] cannot open %s\n", path);
        return -1;
    }
    while (fgets(line, sizeof line, f)) {
        SynthEvent s;
        unsigned int vblank;
        char kind[16], a1[64], rest[128];
        float x, y;
        int n;

        memset(&s, 0, sizeof s);
        rest[0] = 0;
        n = sscanf(line, " %u %15s %63s %127[^\r\n]", &vblank, kind, a1, rest);
        if (n < 3 || line[0] == '#') {
            continue;
        }
        s.vblank = vblank;
        if (strcmp(kind, "key") == 0 && n == 4) {
            int code = code_of(rest);

            if (code == CODE_NONE || code >= SDL_SCANCODE_COUNT) {
                port_log("[controls] %s: no key %s\n", path, rest);
                fclose(f);
                return -1;
            }
            s.e.type = strcmp(a1, "down") == 0 ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
            s.e.key.scancode = (SDL_Scancode)code;
            s.e.key.down = s.e.type == SDL_EVENT_KEY_DOWN;
        } else if (strcmp(kind, "button") == 0 && n == 4) {
            int code = code_of(rest);

            if (code < CODE_MOUSE + 1 || code > CODE_MOUSE + 5) {
                port_log("[controls] %s: no mouse button %s\n", path, rest);
                fclose(f);
                return -1;
            }
            s.e.type = strcmp(a1, "down") == 0 ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
            s.e.button.button = (Uint8)(code - CODE_MOUSE);
            s.e.button.down = s.e.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
        } else if (strcmp(kind, "pad") == 0 && n == 4) {
            int code = code_of(rest);

            if (code < CODE_PAD || code >= CODE_COUNT) {
                port_log("[controls] %s: no controller button %s\n", path, rest);
                fclose(f);
                return -1;
            }
            s.e.type = strcmp(a1, "down") == 0 ? SDL_EVENT_GAMEPAD_BUTTON_DOWN : SDL_EVENT_GAMEPAD_BUTTON_UP;
            s.e.gbutton.button = (Uint8)(code - CODE_PAD);
            s.e.gbutton.down = s.e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN;
        } else if (strcmp(kind, "motion") == 0 && sscanf(line, " %*u %*s %f %f", &x, &y) == 2) {
            s.e.type = SDL_EVENT_MOUSE_MOTION;
            s.e.motion.xrel = x;
            s.e.motion.yrel = y;
        } else if (strcmp(kind, "wheel") == 0) {
            s.e.type = SDL_EVENT_MOUSE_WHEEL;
            s.e.wheel.y = strcmp(a1, "up") == 0 ? 1.0f : -1.0f;
        } else if (strcmp(kind, "focus") == 0) {
            s.e.type = strcmp(a1, "lost") == 0 ? SDL_EVENT_WINDOW_FOCUS_LOST : SDL_EVENT_WINDOW_FOCUS_GAINED;
        } else {
            port_log("[controls] %s: cannot read \"%s\"\n", path, line);
            fclose(f);
            return -1;
        }
        synth = realloc(synth, sizeof *synth * (size_t)(synth_count + 1));
        synth[synth_count++] = s;
    }
    fclose(f);
    port_log("[controls] %d synthetic events from %s\n", synth_count, path);
    return 0;
}

int port_controls_synthetic(void) {
    return synth_path != NULL;
}

void port_controls_vblank(void) {
    while (synth_next < synth_count && synth[synth_next].vblank <= port_vblank_count) {
        SDL_Event e = synth[synth_next++].e;

        e.common.timestamp = SDL_GetTicksNS();
        if (!SDL_PushEvent(&e)) {
            port_log("[controls] SDL_PushEvent: %s\n", SDL_GetError());
        }
    }
}

/* ---- options, start ----------------------------------------------------------------------------------- */

int port_controls_parse_option(int argc, char **argv, int *i) {
    const char *arg = argv[*i];

    if (*i + 1 < argc && strcmp(arg, "--kbm-events") == 0) {
        synth_path = argv[++*i];
    } else if (strcmp(arg, "--kbm-log") == 0) {
        port_controls_log = 1;
    } else if (*i + 1 < argc && strcmp(arg, "--mouse-sensitivity") == 0) {
        cl_sensitivity = atof(argv[++*i]);
    } else if (*i + 1 < argc && strcmp(arg, "--mouse-invert-y") == 0) {
        cl_invert_y = atoi(argv[++*i]) != 0;
    } else if (*i + 1 < argc && strcmp(arg, "--mouse-look") == 0) {
        cl_mouse_look = atoi(argv[++*i]) != 0;
    } else if (*i + 1 < argc && strcmp(arg, "--mouse-lead") == 0) {
        cl_mouse_lead = atoi(argv[++*i]) != 0;
    } else {
        return 0;
    }
    return 1;
}

const char *port_controls_usage(void) {
    return "the keyboard and mouse (docs/CONTROLS.md; the settings file's [controls] section):\n"
           "  --mouse-sensitivity S  1.0: 0.15 degrees a mouse count (0.05 .. 20)\n"
           "  --mouse-invert-y 0|1, --mouse-look 0|1, --mouse-lead 0|1  (the picture turns with the mouse before\n"
           "                    the game's next tick takes the turn)\n"
           "  --kbm-events FILE synthetic keyboard and mouse events at given vblanks, headless too (tests):\n"
           "                    <vblank> key down|up NAME, button down|up Mouse Left, motion DX DY,\n"
           "                    wheel up|down, focus lost|gained\n"
           "  --kbm-log         a line per player_update_look: the view, the position, the buttons, the mouse's turn\n";
}

void port_controls_init(void) {
    const char *path = settings_path();
    int a, has_section = 0;

    for (a = 0; a < PORT_ACT_COUNT; a++) {
        parse_binds(a, actions[a].defaults);
    }
    if (path != NULL) {
        has_section = read_settings(path);
    }
    if (cl_sensitivity > 0.0) {
        port_controls_set_mouse_sensitivity(cl_sensitivity);
    }
    if (cl_invert_y >= 0) {
        invert_y = cl_invert_y;
    }
    if (cl_mouse_look >= 0) {
        mouse_look = cl_mouse_look;
    }
    if (cl_mouse_lead >= 0) {
        mouse_lead = cl_mouse_lead;
    }
    /* a window's settings file (the data folder's, which the renderer writes when missing) gets the section */
    if (path != NULL && !has_section && !port_options.headless && render_settings_write_controls() == 0) {
        port_log("[controls] wrote the default controls to %s\n", path);
    }
    if (synth_path != NULL && load_synthetic(synth_path) != 0) {
        port_exit(1, "--kbm-events");
    }
    port_log("[controls] mouse: sensitivity %.3f, invert y %d, look %d, lead %d%s\n", sensitivity, invert_y,
        mouse_look, mouse_lead, synth_path != NULL ? "; synthetic events" : "");
}
