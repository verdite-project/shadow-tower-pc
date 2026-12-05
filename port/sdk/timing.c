/*
 * Timing replay (--timing; tools/state-compare/README.md, "Timing replay").
 *
 * The port has no CPU time and its CD drive answers at once, so on its own the
 * game's vsync clock runs differently from the PS1's while it loads: sound
 * timers, fades and the loading screen's end come out at other frames. Given
 * a trace of the retail run, the port meets the PS1's timing where the game
 * observes it:
 *
 * - main-thread events (a VSync returns, a LIBCD call and its return, a slow
 *   BIOS call, a CdReadSync/CdSync result; timing_load.c lists them) are
 *   consumed in order; each advances the clock (simulated
 *   vblanks, with their interrupt work) to the recorded vblank, and polls
 *   return the recorded result;
 * - a LIBCD callback is delivered once the clock has reached its recorded
 *   vblank and the main thread has reached the event that followed it in the
 *   trace;
 * - a callback whose interrupt landed in the game's code (not in a wait) is
 *   delivered on entering the next main-loop stage, as below;
 * - the game's vblank handler runs as often as the PS1 ran it in each vblank
 *   (H: a few vblanks go unhandled);
 * - a vblank whose interrupt came while the main thread was running the game's
 *   code (I: about once a frame, during the drawing) is delivered on entering
 *   the next main-loop stage (game/st_timing_stages.c): ST.EXE's units are
 *   compiled with -finstrument-functions, and the hook below counts stage
 *   entries since the last VSync as the trace does.
 *
 * The clock is vblanks since ST.EXE's main was entered. If the game asks for
 * something the trace does not hold next (a divergence), replay stops with a
 * log line and the port's own timing takes over.
 */
#include <port/draw_census.h>
#include <kf/lib/null.h>
#include <port/host.h>
#include <port/replay.h>
#include <port/savestate.h>
#include "sdk.h"

static int active;
static unsigned int st0;
static int main_index; /* next main-thread event */
static int main_count; /* main-thread events consumed */
static int callback_index[4]; /* next R S D X event */
static int handler_index; /* next H event */
static int pad_index; /* next J event */
static int irq_index; /* next I event */
static int stage_count; /* main-loop stages entered since the last VSync */
static int delivering;
static int at_main_event; /* the main thread has reached its next trace event */
static int in_callback;
static int drift_logged;

static unsigned int clock_now(void) {
    return port_vblank_count - st0;
}

static int str_eq(const char *a, const char *b) {
    while (*a && *a == *b) {
        a++, b++;
    }
    return *a == *b;
}

int port_timing_active(void) {
    return active;
}

void port_timing_st_start(void) {
    static int session;
    int i;

    port_state_new_session();
    port_input_new_session();
    port_timing_select(session++);
    st0 = port_vblank_count;
    active = port_timing_count > 0;
    drift_logged = 0;
    main_index = main_count = handler_index = pad_index = irq_index = stage_count = 0;
    for (i = 0; i < 4; i++) {
        callback_index[i] = 0;
    }
    if (active) {
        port_log("[timing] session %d: replaying %d events from ST.EXE's start (vblank %u)\n", session - 1,
            port_timing_count, st0);
    }
}

void port_timing_st_end(void) {
    if (active) {
        port_log("[timing] ST.EXE returned at ST clock %u: replay over\n", clock_now());
    }
    active = 0;
}

static void stop(const char *why, const PortTimingEvent *e) {
    port_log("[timing] replay stops at ST clock %u, main event %d: %s", clock_now(), main_count, why);
    if (e != NULL) {
        port_log(" (trace: %c %d %s %d)", e->kind, e->clock, e->name, e->a);
    }
    port_log("\n");
    active = 0;
}

static void advance_to(int clock) {
    if ((int)clock_now() > clock && !drift_logged) {
        drift_logged = 1;
        port_log("[timing] the port is past the trace: ST clock %u, trace %d (main event %d)\n", clock_now(), clock,
            main_count);
    }
    while ((int)clock_now() < clock && active) {
        port_vblank();
    }
}

void port_cd_deliver_due(void);

const PortTimingEvent *port_timing_main(char kind, const char *name, int a) {
    const PortTimingEvent *e;

    if (!active || in_callback) {
        return NULL;
    }
    /* the next main-thread event */
    while (main_index < port_timing_count) {
        char k = port_timing_events[main_index].kind;

        if (k == 'V' || k == 'C' || k == 'E' || k == 'K' || k == 'P' || k == 'Q') {
            break;
        }
        main_index++;
    }
    if (main_index >= port_timing_count) {
        stop("the trace has ended", NULL);
        return NULL;
    }
    e = &port_timing_events[main_index];
    if (e->kind != kind || (name != NULL && !str_eq(e->name, name)) || ((kind == 'C' || kind == 'V') && e->a != a)) {
        port_log("[timing] the game asks for %c %s %d\n", kind, name != NULL ? name : "", a);
        stop("the game left the trace", e);
        return NULL;
    }
    /* callbacks the PS1 made before this point, then the wait */
    at_main_event = 1;
    port_cd_deliver_due();
    advance_to(e->clock);
    port_cd_deliver_due();
    at_main_event = 0;
    if (port_options.timing_log) {
        port_log("[timing] %u main %c %s %d (trace %d)\n", clock_now(), e->kind, e->name, e->a, e->clock);
    }
    if (kind == 'V') {
        stage_count = 0;
    }
    main_index++;
    main_count++;
    return e;
}

int port_timing_handler_runs(void) {
    if (!active) {
        return 1;
    }
    while (handler_index < port_timing_count && (port_timing_events[handler_index].kind != 'H' ||
                                                    port_timing_events[handler_index].clock < (int)clock_now())) {
        handler_index++;
    }
    if (handler_index < port_timing_count && port_timing_events[handler_index].clock == (int)clock_now()) {
        return port_timing_events[handler_index].a;
    }
    return 1;
}

/* the controller interrupt (LIBPAD's vblank routine) also misses a vblank now and then, not always
 * with the game's handler: the trace's J <clock> <times> */
int port_timing_pad_runs(void) {
    if (!active) {
        return 1;
    }
    while (pad_index < port_timing_count && (port_timing_events[pad_index].kind != 'J' ||
                                                port_timing_events[pad_index].clock < (int)clock_now())) {
        pad_index++;
    }
    if (pad_index < port_timing_count && port_timing_events[pad_index].clock == (int)clock_now()) {
        return port_timing_events[pad_index].a;
    }
    return 1;
}

int port_timing_callback_due(char kind) {
    int q = kind == 'R' ? 0 : kind == 'S' ? 1 : kind == 'D' ? 2 : 3;
    int i;

    if (!active) {
        return 1;
    }
    for (i = callback_index[q]; i < port_timing_count; i++) {
        const PortTimingEvent *e = &port_timing_events[i];

        if (e->kind != kind) {
            continue;
        }
        /* only the statuses the port's drive gives: data ready, complete */
        if ((kind == 'R' && e->a != 0x01) || ((kind == 'S' || kind == 'D') && e->a != 0x02)) {
            continue;
        }
        callback_index[q] = i;
        if (e->main_before > main_count || (int)clock_now() < e->clock) {
            return 0;
        }
        /* Between two main events the port is in the game's code (a stage hook): a callback that
         * came while the PS1's main thread waited (-1) waits for the next main event, one that
         * landed in the game's code for the main thread to be past that stage. */
        if (e->main_before == main_count && !at_main_event && (e->b < 0 || stage_count <= e->b)) {
            return 0;
        }
        callback_index[q] = i + 1;
        if (port_options.timing_log) {
            port_log("[timing] %u callback %c %d (trace %d)\n", clock_now(), kind, e->a, e->clock);
        }
        return 1;
    }
    callback_index[q] = port_timing_count;
    stop(kind == 'R' ? "the port has more ready callbacks than the trace"
                     : "the port has more sync/read callbacks than the trace",
        NULL);
    return 1;
}

void port_timing_callback_enter(void) {
    in_callback++;
}

void port_timing_callback_leave(void) {
    in_callback--;
}

/* --- the main loop's stages (-finstrument-functions on ST.EXE's units) --- */

extern const void *const port_timing_stage_fns[];
extern const char *const port_timing_stage_names[];
extern const int port_timing_stage_count;

#define STAGE_SLOTS 128
static const void *stage_slots[STAGE_SLOTS];
static int stage_slot_index[STAGE_SLOTS];
static int stage_slots_ready;

static unsigned int stage_slot(const void *fn) {
    /* sizeof's type is the host's pointer-sized unsigned type: game-side code has long as int on Linux,
     * so no type spelled with `long` (not even __UINTPTR_TYPE__) holds a pointer here */
    typedef __typeof__(sizeof 0) uptr;

    return (unsigned int)(((uptr)fn >> 4) * 2654435761u) % STAGE_SLOTS;
}

/* the stage fn is (its index + 1), or 0 */
static int is_stage(const void *fn) {
    unsigned int i;

    if (!stage_slots_ready) {
        int k;

        stage_slots_ready = 1;
        for (k = 0; k < port_timing_stage_count; k++) {
            for (i = stage_slot(port_timing_stage_fns[k]); stage_slots[i] != NULL; i = (i + 1) % STAGE_SLOTS) {
            }
            stage_slots[i] = port_timing_stage_fns[k];
            stage_slot_index[i] = k;
        }
    }
    for (i = stage_slot(fn); stage_slots[i] != NULL; i = (i + 1) % STAGE_SLOTS) {
        if (stage_slots[i] == fn) {
            return stage_slot_index[i] + 1;
        }
    }
    return 0;
}

static void stage_entered(int stage) {
    const PortTimingEvent *e;

    stage_count++;
    if (port_options.timing_log > 1) {
        port_log("[timing] %u stage %d %s\n", clock_now(), stage_count, port_timing_stage_names[stage - 1]);
    }
    /* callbacks that came after the previous stage */
    port_cd_deliver_due();
    /* every vblank due before this stage: a stage can outlast a vblank, so two interrupts can
     * land in the same one (s_combat frame 527: I 2875 22, I 2876 22, both before
     * world_draw_objects reads the vsync count) */
    for (;;) {
        while (irq_index < port_timing_count &&
                (port_timing_events[irq_index].kind != 'I' || port_timing_events[irq_index].clock <= (int)clock_now())) {
            irq_index++;
        }
        if (irq_index >= port_timing_count) {
            return;
        }
        e = &port_timing_events[irq_index];
        /* the PS1's interrupt came between the same two main events (this frame), after this
         * many stages */
        if (stage_count <= e->a || e->main_before != main_count) {
            return;
        }
        if (port_options.timing_log) {
            port_log("[timing] %d interrupt at stage %d (trace %d)\n", e->clock, stage_count, e->a);
        }
        irq_index++;
        delivering = 1;
        /* a vblank whose interrupt the PS1 did not service (H 0) has no I of its own: it passed
         * before this one (s_soak frame 466: H 2661 0, then I 2662 22) */
        while ((int)clock_now() + 1 < e->clock) {
            port_vblank();
        }
        port_vblank();
        delivering = 0;
    }
}

void area_run_frame_hook(void);
void game_loop(void);
void frame_rate_update(void);
void world_render_frame(); /* only their addresses (decomp: core/game_loop.h, world/world.h) */
int card_wait_sw_event(void);
int card_wait_hw_event(void); /* decomp: game/save/card.h */
void card_screen_draw(void); /* decomp: game/save/card.h */
extern unsigned int port_frame_hook_calls;

/* the call depth of the game's code (every function -finstrument-functions sees), and
 * game_loop's: a loop of its own is told by its caller, as state.lua tells it by ra */
static int call_depth;
static int game_loop_depth = -1;

__attribute__((no_instrument_function)) void __cyg_profile_func_enter(void *fn, void *site) {
    (void)site;
    int stage;

    port_census_enter(fn);
    call_depth++;
    if (fn == (void *)game_loop) {
        game_loop_depth = call_depth;
    }
    if (active && !in_callback && !delivering && (stage = is_stage(fn)) != 0) {
        stage_entered(stage);
    }
    /* a main-loop frame: PCSX-Redux captures at this function's first instruction, after an
     * interrupt the trace places before this stage (stage_entered, above) */
    if (fn == (void *)area_run_frame_hook && !in_callback) {
        port_frame_hook_calls++;
        port_state_capture();
    }
    /* a frame of a loop of its own (a menu page, picking an item up): it calls frame_rate_update
     * or world_render_frame itself, not game_loop, and runs no main-loop frame; the memory card
     * screen draws with card_screen_draw alone */
    if ((fn == (void *)frame_rate_update || fn == (void *)world_render_frame || fn == (void *)card_screen_draw) &&
            !in_callback &&
            call_depth != game_loop_depth + 1 && port_frame_hook_calls > 0) {
        port_frame_hook_calls++;
        port_state_capture();
    }
    /* the game's memory card event waits: they return when the card answers, vblanks later on the
     * PS1 (the trace's C card_wait_*_event 0 ... E card_wait_*_event; the port's card answers at once) */
    if (fn == (void *)card_wait_sw_event) {
        port_timing_main('C', "card_wait_sw_event", 0);
    } else if (fn == (void *)card_wait_hw_event) {
        port_timing_main('C', "card_wait_hw_event", 0);
    }
}

__attribute__((no_instrument_function)) void __cyg_profile_func_exit(void *fn, void *site) {
    (void)site;
    port_census_exit(fn);
    call_depth--;
    if (fn == (void *)card_wait_sw_event) {
        port_timing_main('E', "card_wait_sw_event", 0);
    } else if (fn == (void *)card_wait_hw_event) {
        port_timing_main('E', "card_wait_hw_event", 0);
    }
}

/* save states (port/include/port/savestate.h): the game's call depth, which a state's game stack
 * goes with (the frame counting above reads it); the replay's own place is not kept, as states
 * are off while it runs */
__attribute__((no_instrument_function)) void port_timing_state(PortStateIo *io) {
    PORT_STATE(io, call_depth);
    PORT_STATE(io, game_loop_depth);
}
