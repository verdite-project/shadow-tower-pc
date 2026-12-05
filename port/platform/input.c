/*
 * Input replay (--input): pad 1's buttons from a PCSX-Redux drive script
 * (tools/state-compare/README.md). The script's lines are
 *
 *     <frame> press <BUTTON> <frames>
 *     <frame> look <yaw> <pitch>      (the port's own: mouse look, port/include/port/controls.h)
 *
 * where <frame> counts PCSX-Redux vertical blanks from the emulator's start
 * and the button is held for <frames> of them (other commands are ignored).
 * The port skips TITLE.EXE and OPTXT.EXE and loads faster, so its vblanks are
 * not the script's: --input-sync F names the script frame at which the retail
 * run reached its first main-loop frame (the drive script logs it), and the
 * port maps that frame to its own first main-loop frame:
 *
 *     script frame = F + (port vblank - port vblank at the first main-loop frame) + delay
 *
 * --input-delay shifts the mapping by whole vblanks (default 0). Script
 * frames before the sync point (the title screens) are never reached; a press
 * made before it and still held there counts. Each ST.EXE session (a game over
 * starts another) has its own sync point: --input-sync F1,F2,... The front-end
 * programs, when they run, sync at each run's first frame (--input-fe).
 *
 * --poke F:GROUP:ENTITY:OFFSET:VALUE,... writes a byte of a watched game global at script frame F
 * of an ST.EXE session: the script's `poke8 <retail address> <value>` lines, which run_case.sh
 * resolves to the port's layout (poke_map.py: the watched group, its entity and the port's offset
 * of the byte). A RAM write is seen at once, a press a vblank later, so a poke maps without
 * --input-delay. Pokes outside the watched groups (s_end's mailbox) are not passed.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <port/host.h>
#include <port/replay.h>
#include <port/savestate.h>

typedef struct {
    long start; /* script frame of the press */
    long end; /* first frame it is released */
    unsigned int mask;
} Press;

static Press *presses;
static int press_count;
static int synced;
static unsigned int sync_vblank;
static long sync_frame; /* this session's sync point (script frame) */
static int session; /* sessions started (port_input_new_session) */
static int session_synced; /* the session's sync point is taken */

typedef struct {
    long frame; /* script frame of the write */
    char group[32];
    int entity;
    unsigned int offset; /* the byte, from the entity's start in the port's layout */
    unsigned int value;
    int done;
} Poke;

static Poke *pokes;
static int poke_count;
static int st_synced; /* the sync point taken is an ST.EXE session's (not a front-end run's) */

/* mouse look: `<frame> look <yaw> <pitch>` (port/include/port/controls.h), given at the first look hook at or
 * after the frame */
typedef struct {
    long frame;
    int yaw, pitch;
} Look;

static Look *looks;
static int look_count;
static long looks_given_to = -1; /* the script frame up to which the looks were given (in a save state) */

static const char *const button_names[16] = {
    "SELECT", "L3", "R3", "START", "UP", "RIGHT", "DOWN", "LEFT",
    "L2", "R2", "L1", "R1", "TRIANGLE", "CIRCLE", "CROSS", "SQUARE",
};

int port_input_load(const char *path) {
    FILE *f = fopen(path, "r");
    char line[512];

    if (f == NULL) {
        port_log("[input] cannot open %s\n", path);
        return -1;
    }
    while (fgets(line, sizeof line, f) != NULL) {
        long frame, frames = 3;
        char cmd[32], button[32];
        int fields = sscanf(line, " %ld %31s %31s %ld", &frame, cmd, button, &frames);
        int bit;

        if (fields >= 3 && strcmp(cmd, "look") == 0) {
            int yaw, pitch;

            if (sscanf(line, " %ld %31s %d %d", &frame, cmd, &yaw, &pitch) != 4) {
                port_log("[input] %s: a look line wants <frame> look <yaw> <pitch>: %s", path, line);
                fclose(f);
                return -1;
            }
            looks = realloc(looks, sizeof *looks * (size_t)(look_count + 1));
            looks[look_count].frame = frame;
            looks[look_count].yaw = yaw;
            looks[look_count].pitch = pitch;
            look_count++;
            continue;
        }
        if (fields < 3 || strcmp(cmd, "press") != 0) {
            continue;
        }
        for (bit = 0; bit < 16 && strcmp(button_names[bit], button) != 0; bit++) {
        }
        if (bit == 16) {
            port_log("[input] %s: unknown button %s\n", path, button);
            fclose(f);
            return -1;
        }
        presses = realloc(presses, sizeof *presses * (size_t)(press_count + 1));
        presses[press_count].start = frame;
        presses[press_count].end = frame + frames;
        presses[press_count].mask = 1u << bit;
        press_count++;
    }
    fclose(f);
    if (port_options.poke_list != NULL) {
        const char *p = port_options.poke_list;

        while (*p != 0) {
            Poke k;
            int used = 0;

            memset(&k, 0, sizeof k);
            if (sscanf(p, "%ld:%31[^:]:%d:%u:%u%n", &k.frame, k.group, &k.entity, &k.offset, &k.value, &used) != 5) {
                port_log("[input] bad --poke entry: %s\n", p);
                return -1;
            }
            pokes = realloc(pokes, sizeof *pokes * (size_t)(poke_count + 1));
            pokes[poke_count++] = k;
            p += used;
            if (*p == ',') {
                p++;
            }
        }
        port_log("[input] %d pokes\n", poke_count);
    }
    port_log("[input] %d presses from %s, sync at script frame %d (delay %d)\n", press_count, path,
        port_options.input_sync, port_options.input_delay);
    if (look_count > 0) {
        port_log("[input] %d mouse looks\n", look_count);
    }
    return 0;
}

/* --input-sync is one script frame per ST.EXE session, comma-separated (a game over goes back
 * through TITLE.EXE and OPTXT.EXE, which the port skips, so each session has its own sync point:
 * state.lua logs one `sync` line each) */
static long session_sync(int n) {
    const char *p = port_options.input_sync_list;
    long v = port_options.input_sync;
    int i;

    for (i = 0; p != NULL && *p != 0; i++) {
        char *end;

        v = strtol(p, &end, 10);
        if (i == n) {
            return v;
        }
        p = *end == ',' ? end + 1 : end;
    }
    return n == 0 ? port_options.input_sync : -1;
}

/* --input-st F1,F2,...: the script frame at which each session's ST.EXE main was entered. With
 * it (and the timing replay, which keeps the port's ST clock on the PS1's), the session syncs at
 * ST.EXE's start, so a press made while it loads reaches the game as it did on the PS1. */
static long session_st(int n) {
    const char *p = port_options.input_st_list;
    int i;

    for (i = 0; p != NULL && *p != 0; i++) {
        char *end;
        long v = strtol(p, &end, 10);

        if (i == n) {
            return v;
        }
        p = *end == ',' ? end + 1 : end;
    }
    return -1;
}

void port_input_new_session(void) {
    long st = session_st(session);

    session++;
    session_synced = 0;
    synced = 0; /* nothing pressed while the session loads, until its sync point */
    if (st >= 0) {
        session_synced = synced = st_synced = 1;
        sync_vblank = port_vblank_count;
        sync_frame = st;
        port_log("[input] session %d synced at ST.EXE's start, script frame %ld\n", session, sync_frame);
    }
}

/* --input-fe F1,F2,...: the script frame of each front-end program run's first frame (STR, TITLE,
 * OPTXT and END runs, counted from the port's start). A run syncs there: its presses map onto the
 * port's run from its first frame on, whatever the loads before it took on either side. */
static long frontend_frame(int n) {
    const char *p = port_options.input_fe_list;
    int i;

    for (i = 0; p != NULL && *p != 0; i++) {
        char *end;
        long v = strtol(p, &end, 10);

        if (i == n) {
            return v;
        }
        p = *end == ',' ? end + 1 : end;
    }
    return -1;
}

void port_input_frontend_start(void) {
    synced = st_synced = 0;
}

void port_input_frontend_sync(int run, unsigned int vblank) {
    long f = frontend_frame(run);

    if (f < 0) {
        return;
    }
    synced = 1;
    sync_vblank = vblank;
    sync_frame = f;
    port_log("[input] front-end run %d synced at script frame %ld\n", run, sync_frame);
}

void port_input_sync(unsigned int vblank) {
    if (!session_synced) {
        session_synced = 1;
        synced = st_synced = 1;
        sync_vblank = vblank;
        sync_frame = session_sync(session > 0 ? session - 1 : 0);
        if (session > 1) {
            port_log("[input] session %d synced at script frame %ld\n", session, sync_frame);
        }
    }
}

long port_input_script_frame(unsigned int vblank) {
    if (!synced || sync_frame < 0) {
        return -1;
    }
    return sync_frame + (long)(vblank - sync_vblank) + port_options.input_delay;
}

unsigned int port_input_buttons(unsigned int vblank) {
    unsigned int mask = 0;
    long frame;
    int i;

    if (!synced || press_count == 0 || sync_frame < 0) {
        return 0;
    }
    frame = sync_frame + (long)(vblank - sync_vblank) + port_options.input_delay;
    for (i = 0; i < press_count; i++) {
        /* drive.lua: pressed at the vblank that reaches `start`, released at the one that reaches `end` */
        /* (a press made before the sync point and still held there counts: frames before it are
         * never asked for) */
        if (frame >= presses[i].start && frame < presses[i].end) {
            mask |= presses[i].mask;
        }
    }
    return mask;
}

void port_input_vblank(unsigned int vblank) {
    long frame;
    int i;

    if (!synced || !st_synced || poke_count == 0 || sync_frame < 0) {
        return;
    }
    frame = sync_frame + (long)(vblank - sync_vblank);
    for (i = 0; i < poke_count; i++) {
        if (!pokes[i].done && frame >= pokes[i].frame) {
            pokes[i].done = 1;
            if (port_watch_poke(pokes[i].group, pokes[i].entity, pokes[i].offset, pokes[i].value) != 0) {
                port_log("[input] poke %s[%d]+%u: no such watched byte\n", pokes[i].group, pokes[i].entity,
                    pokes[i].offset);
            } else if (port_options.verbose) {
                port_log("[input] script frame %ld: poke %s[%d]+%u = %u\n", frame, pokes[i].group,
                    pokes[i].entity, pokes[i].offset, pokes[i].value);
            }
        }
    }
}

/* save states (port/include/port/savestate.h): where the replay is (the presses are the run's) */
void port_input_state(PortStateIo *io) {
    /* a state saved in a run without a replay ends this run's replay when it loads: its presses
     * belong to the run they were timed for (CMakeLists.txt, state_from_menu) */
    int replaying = press_count > 0 || poke_count > 0 || look_count > 0;

    PORT_STATE(io, synced);
    PORT_STATE(io, sync_vblank);
    PORT_STATE(io, sync_frame);
    PORT_STATE(io, session);
    PORT_STATE(io, session_synced);
    PORT_STATE(io, st_synced);
    PORT_STATE(io, replaying);
    PORT_STATE(io, looks_given_to);
    if (io->loading && !replaying && (press_count > 0 || poke_count > 0 || look_count > 0)) {
        port_log("[input] the state loaded was saved without a replay: the replay ends\n");
        press_count = poke_count = look_count = 0;
    }
}

int port_input_take_look(unsigned int vblank, int *yaw, int *pitch) {
    long frame = port_input_script_frame(vblank);
    int i, n = 0;

    *yaw = *pitch = 0;
    if (look_count == 0 || frame < 0) {
        return 0;
    }
    for (i = 0; i < look_count; i++) {
        if (looks[i].frame > looks_given_to && looks[i].frame <= frame) {
            *yaw += looks[i].yaw;
            *pitch += looks[i].pitch;
            n++;
        }
    }
    looks_given_to = frame;
    return n;
}
