/*
 * The platform layer on SDL3 (port/include/port/platform.h): the window and
 * its GL context, or with --headless a hidden window's context drawing
 * offscreen; the event pump; pad 1 from the keyboard and pads 1 and 2 from
 * gamepads; showing frames and pacing the simulated vblanks to real time.
 */
#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>
/* the program's main is its own (port/platform/main.c): SDL_main.h only for SDL_SetMainReady */
#define SDL_MAIN_HANDLED
#include <SDL3/SDL_main.h>

#include <port/host.h>
#include <port/platform.h>

#include "../gpu/gpu.h"
#include "keys.h"
#include "present_gl.h"
#include "../render/render.h"

/* The PS1's NTSC vblank: 263 lines of 3,413 clocks at 53.693175 MHz, 59.826 Hz. It is the simulated
 * vblank the SPU renders 737.24 samples for (port/audio/audio.h, AUDIO_VBLANK_NUM/DEN), so paced at
 * this rate the sound reaches the device at 44,100 Hz; paced at 59.94 Hz it came 0.19% fast and the
 * device's queue filled until a vblank's sound was dropped (a click every 8 s). */
#define VBLANK_NS 16717572ull /* rounded */
/* the time of the nth vblank since the pacing started: n * 1e9 * 263 * 3413 / 53693175 ns, exact to
 * the microsecond (no overflow for 90 hours) */
static Uint64 vblank_time_ns(unsigned int n) {
    return (Uint64)n * (263ull * 3413 * 1000000) / 53693175ull * 1000ull;
}

static int headless;
static int sdl_up;
static SDL_Window *window;
static SDL_GLContext gl;
static int gl_ready;
static SDL_Gamepad *gamepads[2];
static unsigned int last_shown = ~0u;
static Uint64 pace_start;
static unsigned int pace_vblanks;
static int fast_forward;
static Uint64 picture_ns;          /* the time of the picture being shown: real, or simulated headless */
static unsigned int render_shown = ~0u; /* the frames-shown count the native renderer last saw */

/* LIBPAD's bits */
enum {
    PAD_SELECT = 1 << 0,
    PAD_L3 = 1 << 1,
    PAD_R3 = 1 << 2,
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

/* the keyboard (docs/BUILDING.md lists it) */
static const struct {
    SDL_Scancode key;
    unsigned int button;
} key_map[] = {
    { SDL_SCANCODE_UP, PAD_UP }, { SDL_SCANCODE_W, PAD_UP },
    { SDL_SCANCODE_DOWN, PAD_DOWN }, { SDL_SCANCODE_S, PAD_DOWN },
    { SDL_SCANCODE_LEFT, PAD_LEFT }, { SDL_SCANCODE_A, PAD_LEFT },
    { SDL_SCANCODE_RIGHT, PAD_RIGHT }, { SDL_SCANCODE_D, PAD_RIGHT },
    { SDL_SCANCODE_K, PAD_CROSS }, { SDL_SCANCODE_SPACE, PAD_CROSS },
    { SDL_SCANCODE_L, PAD_CIRCLE },
    { SDL_SCANCODE_J, PAD_SQUARE },
    { SDL_SCANCODE_I, PAD_TRIANGLE },
    { SDL_SCANCODE_Q, PAD_L1 }, { SDL_SCANCODE_E, PAD_R1 },
    { SDL_SCANCODE_Z, PAD_L2 }, { SDL_SCANCODE_C, PAD_R2 },
    { SDL_SCANCODE_RETURN, PAD_START },
    { SDL_SCANCODE_BACKSPACE, PAD_SELECT },
};

static const struct {
    SDL_GamepadButton button;
    unsigned int pad;
} gamepad_map[] = {
    { SDL_GAMEPAD_BUTTON_SOUTH, PAD_CROSS }, { SDL_GAMEPAD_BUTTON_EAST, PAD_CIRCLE },
    { SDL_GAMEPAD_BUTTON_WEST, PAD_SQUARE }, { SDL_GAMEPAD_BUTTON_NORTH, PAD_TRIANGLE },
    { SDL_GAMEPAD_BUTTON_BACK, PAD_SELECT }, { SDL_GAMEPAD_BUTTON_START, PAD_START },
    { SDL_GAMEPAD_BUTTON_LEFT_STICK, PAD_L3 }, { SDL_GAMEPAD_BUTTON_RIGHT_STICK, PAD_R3 },
    { SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, PAD_L1 }, { SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, PAD_R1 },
    { SDL_GAMEPAD_BUTTON_DPAD_UP, PAD_UP }, { SDL_GAMEPAD_BUTTON_DPAD_DOWN, PAD_DOWN },
    { SDL_GAMEPAD_BUTTON_DPAD_LEFT, PAD_LEFT }, { SDL_GAMEPAD_BUTTON_DPAD_RIGHT, PAD_RIGHT },
};

static int create_gl(int hidden) {
    static const struct {
        int es, major, minor;
    } tries[] = { { 0, 3, 3 }, { 1, 3, 0 } };
    size_t i;

    for (i = 0; i < sizeof tries / sizeof tries[0]; i++) {
        SDL_GL_ResetAttributes();
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, tries[i].major);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, tries[i].minor);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK,
            tries[i].es ? SDL_GL_CONTEXT_PROFILE_ES : SDL_GL_CONTEXT_PROFILE_CORE);
        SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
        window = SDL_CreateWindow(render_settings.mode == RENDER_NATIVE ? "Shadow Tower (native renderer)"
                                                                       : "Shadow Tower (M1 reference renderer)",
            render_settings.window_w > 0 ? render_settings.window_w : 1280,
            render_settings.window_h > 0 ? render_settings.window_h : 720,
            SDL_WINDOW_OPENGL | (hidden ? SDL_WINDOW_HIDDEN : SDL_WINDOW_RESIZABLE) |
                (!hidden && render_settings.fullscreen ? SDL_WINDOW_FULLSCREEN : 0));
        if (window == NULL) {
            continue;
        }
        gl = SDL_GL_CreateContext(window);
        if (gl != NULL && SDL_GL_MakeCurrent(window, gl) && present_gl_init(tries[i].es) == 0) {
            /* the native renderer on the same context (port/render; it is drawn with --renderer native
             * and beside the oracle with --render-compare) */
            (void)render_init(tries[i].es);
            return 0;
        }
        if (gl != NULL) {
            SDL_GL_DestroyContext(gl);
            gl = NULL;
        }
        SDL_DestroyWindow(window);
        window = NULL;
    }
    return -1;
}

int platform_init(int flags) {
    headless = (flags & PLATFORM_HEADLESS) != 0;
    SDL_SetMainReady();
    SDL_SetHint(SDL_HINT_APP_NAME, "Shadow Tower");
    if (headless) {
        /* no display needed: the system's video driver when there is one (a hidden window),
         * else SDL's offscreen driver; no audio, no gamepads */
        if (!SDL_Init(SDL_INIT_VIDEO)) {
            SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
            if (!SDL_Init(SDL_INIT_VIDEO)) {
                port_log("[platform] headless without SDL video (%s): no GL\n", SDL_GetError());
                return 0;
            }
        }
        sdl_up = 1;
        /* (the offscreen picture: --window's size, else 640x480) */
        if (create_gl(1) == 0 &&
                present_gl_offscreen(render_settings.window_w > 0 ? render_settings.window_w : 640,
                    render_settings.window_h > 0 ? render_settings.window_h : 480) == 0) {
            gl_ready = 1;
        } else {
            port_log("[platform] headless without a GL context (%s): frames are dumped from VRAM only\n",
                SDL_GetError());
        }
        return 0;
    }
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
        port_log("[platform] SDL_Init: %s\n", SDL_GetError());
        return -1;
    }
    sdl_up = 1;
    if (create_gl(0) != 0) {
        port_log("[platform] no OpenGL 3.3 or GLES 3.0 context: %s\n", SDL_GetError());
        return -1;
    }
    gl_ready = 1;
    SDL_GL_SetSwapInterval(1);
    pace_start = SDL_GetTicksNS();
    return 0;
}

int platform_headless(void) {
    return headless;
}

static void gamepad_added(SDL_JoystickID id) {
    int i;

    for (i = 0; i < 2; i++) {
        if (gamepads[i] == NULL) {
            gamepads[i] = SDL_OpenGamepad(id);
            if (gamepads[i] != NULL) {
                port_log("[platform] pad %d: %s\n", i + 1, SDL_GetGamepadName(gamepads[i]));
            }
            return;
        }
    }
}

static void gamepad_removed(SDL_JoystickID id) {
    int i;

    for (i = 0; i < 2; i++) {
        if (gamepads[i] != NULL && SDL_GetGamepadID(gamepads[i]) == id) {
            SDL_CloseGamepad(gamepads[i]);
            gamepads[i] = NULL;
        }
    }
}

/* the save states' and quick saves' keys (port/platform/keys.c, docs/SAVE_STATES.md) */
static void state_key(SDL_Scancode key, int shift) {
    switch (key) {
    case SDL_SCANCODE_F2: port_key(PORT_KEY_F2, shift); break;
    case SDL_SCANCODE_F4: port_key(PORT_KEY_F4, shift); break;
    case SDL_SCANCODE_F5: port_key(PORT_KEY_F5, shift); break;
    case SDL_SCANCODE_F6: port_key(PORT_KEY_F6, shift); break;
    case SDL_SCANCODE_F7: port_key(PORT_KEY_F7, shift); break;
    case SDL_SCANCODE_F9: port_key(PORT_KEY_F9, shift); break;
    case SDL_SCANCODE_F10: port_key(PORT_KEY_F10, shift); break;
    default: break;
    }
}

void platform_pump(void) {
    SDL_Event e;

    if (!sdl_up || headless) {
        return;
    }
    while (SDL_PollEvent(&e)) {
        switch (e.type) {
        case SDL_EVENT_QUIT:
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
            port_exit(0, "the window was closed");
        case SDL_EVENT_KEY_DOWN:
            if (!e.key.repeat && (e.key.scancode == SDL_SCANCODE_F11 ||
                                     (e.key.scancode == SDL_SCANCODE_RETURN && (e.key.mod & SDL_KMOD_ALT)))) {
                SDL_SetWindowFullscreen(window, !(SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN));
            }
            if (!e.key.repeat) {
                state_key(e.key.scancode, (e.key.mod & SDL_KMOD_SHIFT) != 0);
            }
            break;
        case SDL_EVENT_GAMEPAD_ADDED:
            gamepad_added(e.gdevice.which);
            break;
        case SDL_EVENT_GAMEPAD_REMOVED:
            gamepad_removed(e.gdevice.which);
            break;
        default:
            break;
        }
    }
    fast_forward = SDL_GetKeyboardState(NULL)[SDL_SCANCODE_TAB];
}

unsigned int platform_pad_buttons(int port) {
    unsigned int held = 0;
    size_t i;

    if (!sdl_up || headless || port < 0 || port > 1) {
        return 0;
    }
    if (port == 0) {
        const bool *keys = SDL_GetKeyboardState(NULL);
        SDL_Keymod mod = SDL_GetModState();

        for (i = 0; i < sizeof key_map / sizeof key_map[0]; i++) {
            if (keys[key_map[i].key] && !(key_map[i].key == SDL_SCANCODE_RETURN && (mod & SDL_KMOD_ALT))) {
                held |= key_map[i].button;
            }
        }
    }
    if (gamepads[port] != NULL) {
        SDL_Gamepad *g = gamepads[port];
        int lx = SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTX), ly = SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTY);
        const int dead = 16000;

        for (i = 0; i < sizeof gamepad_map / sizeof gamepad_map[0]; i++) {
            if (SDL_GetGamepadButton(g, gamepad_map[i].button)) {
                held |= gamepad_map[i].pad;
            }
        }
        if (SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > dead) {
            held |= PAD_L2;
        }
        if (SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > dead) {
            held |= PAD_R2;
        }
        /* the left stick as the d-pad (the game is digital) */
        held |= lx < -dead ? PAD_LEFT : lx > dead ? PAD_RIGHT : 0;
        held |= ly < -dead ? PAD_UP : ly > dead ? PAD_DOWN : 0;
    }
    return held;
}

int platform_pad_connected(int port) {
    if (port == 0) {
        return 1;
    }
    return port == 1 && gamepads[1] != NULL;
}

void platform_present(void) {
    int w = 0, h = 0;

    if (!gl_ready) {
        return;
    }
    if (render_settings.mode == RENDER_NATIVE) {
        unsigned int fbo = 0;

        if (headless) {
            fbo = present_gl_target(&w, &h);
        } else {
            SDL_GetWindowSizeInPixels(window, &w, &h);
        }
        render_present(fbo, w, h, picture_ns);
        if (!headless) {
            SDL_GL_SwapWindow(window);
        }
        return;
    }
    if (headless) {
        present_gl_draw(0, 0);
        return;
    }
    SDL_GetWindowSizeInPixels(window, &w, &h);
    present_gl_draw(w, h);
    SDL_GL_SwapWindow(window);
}

/* the simulated vblank at real time: 59.826 a second, with a window (Tab held: as fast as it
 * goes); a run more than a few frames behind starts counting again rather than racing */
static void pace(void) {
    Uint64 now = SDL_GetTicksNS();
    Uint64 due;

    pace_vblanks++;
    due = pace_start + vblank_time_ns(pace_vblanks);
    if (fast_forward || now > due + 6 * VBLANK_NS) {
        pace_start = now;
        pace_vblanks = 0;
        return;
    }
    if (due > now) {
        SDL_DelayPrecise(due - now);
    }
}

void platform_vblank(void) {
    unsigned int shown;

    if (!sdl_up) {
        return;
    }
    platform_pump();
    shown = gpu_frames_shown();
    /* the native renderer's clock: each frame record is stamped with the time of the vblank that
     * closed it (headless: simulated time, so runs repeat exactly) */
    picture_ns = headless ? vblank_time_ns(port_vblank_count) : SDL_GetTicksNS();
    render_records_stamp(picture_ns);
    if (headless) {
        if (shown != last_shown) {
            last_shown = shown;
            platform_present();
        }
    } else if (!fast_forward || (pace_vblanks & 7) == 0) {
        /* fast forward: a picture every 8th vblank, so the swap's wait for the display does not
         * hold it back */
        platform_present();
    }
    /* a new frame shown: native --dump-frames, --render-compare (on the host's stack) */
    if (gl_ready && shown != render_shown) {
        if (render_shown != ~0u || shown > 0) {
            render_frame_shown(shown - 1);
        }
        render_shown = shown;
    }
    if (!headless) {
        pace();
    }
}

void platform_shutdown(void) {
    int i;

    if (port_options.verbose) {
        gpu_report();
    }
    render_shutdown();
    if (!sdl_up) {
        return;
    }
    for (i = 0; i < 2; i++) {
        if (gamepads[i] != NULL) {
            SDL_CloseGamepad(gamepads[i]);
            gamepads[i] = NULL;
        }
    }
    if (gl != NULL) {
        SDL_GL_DestroyContext(gl);
        gl = NULL;
    }
    if (window != NULL) {
        SDL_DestroyWindow(window);
        window = NULL;
    }
    SDL_Quit();
    sdl_up = 0;
}
