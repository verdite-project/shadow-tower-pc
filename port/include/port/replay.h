/*
 * Input replay and state capture for the M0 comparison with PCSX-Redux
 * (tools/state-compare/README.md). Shared by game-side and host code: no host
 * headers, no `long`.
 *
 * All of it is built only with -DST_STATE_COMPARE=ON (PORT_STATE_COMPARE; the
 * *-compare presets). A normal build gets the inline stand-ins at the end:
 * no input or timing replay, no state capture, no instrumented game code.
 */
#ifndef PORT_REPLAY_H
#define PORT_REPLAY_H

/* one event of a timing trace (port/platform/timing_load.c) */
typedef struct {
    char kind; /* V C c E K P Q R S D X H (timing_load.c) */
    char name[23]; /* C/c/E/K: the SDK function (card_wait_sw_event is the longest) */
    int clock; /* vblanks since ST.EXE's main was entered */
    int a; /* V: mode; C: command; P/Q: result; R/S/D/X: status; H: handler runs */
    int b; /* R/S/D/X: the main-loop stage the interrupt came at (-1: in a wait) */
    int main_before; /* main-thread events (V C E K P Q) before it */
} PortTimingEvent;

#ifdef PORT_STATE_COMPARE

/* --- input (port/platform/input.c) --- */

/* Pad 1's buttons held at vblank `vblank` (active high, LIBPAD bit order:
 * bit 0 SELECT .. bit 15 SQUARE), from the --input script; 0 without one or
 * before the sync point. */
unsigned int port_input_buttons(unsigned int vblank);
/* the first main-loop frame: --input-sync's script frame is this vblank */
void port_input_sync(unsigned int vblank);
/* a vblank starts: the --poke writes whose script frame it reaches */
void port_input_vblank(unsigned int vblank);
/* game side (game/st_state_watch.c): writes a byte of a watched group's entity, at the port's
 * offset; nonzero when there is no such byte */
int port_watch_poke(const char *group, int entity, unsigned int offset, unsigned int value);
/* the script frame vblank `vblank` stands for, as the presses are mapped; -1 before a sync point */
long port_input_script_frame(unsigned int vblank);
/* mouse look in a replay (port/include/port/controls.h): the script's `<frame> look <yaw> <pitch>` lines whose
 * frame vblank `vblank` has reached and that were not given yet, summed (whole units, 4096 a turn); 0 when
 * there are none */
int port_input_take_look(unsigned int vblank, int *yaw, int *pitch);

/* --- state capture (game/st_state_watch.c, port/platform/state_out.c) --- */

/* called once per main-loop frame, before the area's frame handler */
void port_state_capture(void);
/* host side: opens the outputs (game side passes the group names and entity counts) */
int port_state_enabled(void);
void port_state_header(int groups, const char *const *names, const int *counts, unsigned int values);
/* host side: the start of a vblank (a --vram-at-vblank dump waits for it) */
void port_state_vblank(void);
/* host side: one frame's hashes (one per group entity) and, inside --state-full's
 * range, its values */
void port_state_write(unsigned int frame, unsigned int vblank_rel, const unsigned int *hashes, int nh,
    const unsigned int *values, int nv);

/* --- timing replay (port/platform/timing_load.c, port/sdk/timing.c) --- */


extern PortTimingEvent *port_timing_events;
extern int port_timing_count;

/* the replay is running (it stops when the game leaves the trace or the trace ends) */
int port_timing_active(void);
/* points port_timing_events/count at the trace's n-th ST.EXE session (0 when it has none) */
int port_timing_select(int session);
/* an ST.EXE session starts: the next capture is its frame 0 (game/st_state_watch.c) and the
 * next --input-sync point applies (port/platform/input.c) */
void port_state_new_session(void);
void port_input_new_session(void);
/* ST.EXE's main is entered: the ST clock starts */
void port_timing_st_start(void);
/* ST.EXE returned: the trace (one session) is over */
void port_timing_st_end(void);
/* a main-thread meeting with the PS1's timing: advances the clock to the
 * recorded one and returns the event, or NULL when not replaying */
const PortTimingEvent *port_timing_main(char kind, const char *name, int a);
/* how many times the game's vblank handler runs in the vblank now starting (1 without a trace) */
int port_timing_handler_runs(void);
/* how many times the controller interrupt ran in this vblank (1 unless the trace says) */
int port_timing_pad_runs(void);
/* whether a callback of this kind may be delivered now (always without a trace) */
int port_timing_callback_due(char kind);
/* callbacks run inside these (main-thread events are not consumed there) */
void port_timing_callback_enter(void);
void port_timing_callback_leave(void);

/* --- the front-end programs (game/st_frontend_watch.c; README.md, "Front-end programs") --- */

/* a front-end program (PSX.EXE's index: 0 STR, 1 TITLE, 2 OPTXT, 4 END) starts its run-th run */
void port_frontend_start(int program, int run);
void port_frontend_end(void);
/* VSync(mode) was called: VSync(0) is a front-end program's frame (captured, and the run's
 * first one syncs the input replay) */
void port_frontend_vsync(int mode);
/* the input replay's sync for front-end run `run` (--input-fe), taken at its first frame;
 * port_input_frontend_start drops input until then */
void port_input_frontend_start(void);
void port_input_frontend_sync(int run, unsigned int vblank);
/* one DecDCTout transfer's pixels (--movie-dump) */
void port_movie_slice(const unsigned int *words, int count);
/* --fe-vram-out (port/platform/state_out.c): the whole VRAM at a front-end frame */
void port_fe_vram_dump(int run, const char *program, unsigned int frame);

#else /* a normal build: the hooks do nothing */

static inline void port_frontend_start(int program, int run) {
    (void)program, (void)run;
}
static inline void port_frontend_end(void) {
}
static inline void port_frontend_vsync(int mode) {
    (void)mode;
}
static inline void port_movie_slice(const unsigned int *words, int count) {
    (void)words, (void)count;
}

static inline unsigned int port_input_buttons(unsigned int vblank) {
    (void)vblank;
    return 0;
}
static inline void port_input_sync(unsigned int vblank) {
    (void)vblank;
}
static inline void port_input_vblank(unsigned int vblank) {
    (void)vblank;
}
static inline int port_input_take_look(unsigned int vblank, int *yaw, int *pitch) {
    (void)vblank;
    *yaw = *pitch = 0;
    return 0;
}
static inline void port_state_capture(void) {
}
static inline void port_state_new_session(void) {
}
static inline void port_state_vblank(void) {
}
static inline int port_timing_active(void) {
    return 0;
}
static inline void port_timing_st_start(void) {
}
static inline void port_timing_st_end(void) {
}
static inline const PortTimingEvent *port_timing_main(char kind, const char *name, int a) {
    (void)kind, (void)name, (void)a;
    return 0;
}
static inline int port_timing_handler_runs(void) {
    return 1;
}
static inline int port_timing_pad_runs(void) {
    return 1;
}
static inline int port_timing_callback_due(char kind) {
    (void)kind;
    return 1;
}
static inline void port_timing_callback_enter(void) {
}
static inline void port_timing_callback_leave(void) {
}

#endif /* PORT_STATE_COMPARE */

/* --- the BIOS rand() seed (port/sdk/libc.c) --- */
unsigned int port_rand_state(void);
void port_rand_seed(unsigned int seed);

#endif
