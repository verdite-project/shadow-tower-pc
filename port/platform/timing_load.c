/*
 * Reads a timing trace (--timing; tools/state-compare/README.md, "Timing
 * replay"): what PCSX-Redux's state.lua wrote while the retail game ran. One
 * event per line, on the ST clock (vblanks since ST.EXE's main was entered):
 *
 *   M <clock>                  ST.EXE's main (the clock's start)
 *   V <clock> <mode>           a VSync(mode) returned
 *   C <clock> <function> <arg> the game called LIBCD (command byte, or CdRead's sector count)
 *   c <clock> <function> <arg> the same from inside a LIBCD callback
 *   E <clock> <function>       a main-thread LIBCD call returned
 *   K <clock> <function>       the game called another SDK function that takes time on the
 *                              PS1 (the memory card's _bu_init, PadInitDirect after it)
 *   P <clock> <value>          a CdReadSync poll returned value
 *   Q <clock> <value>          a CdSync call returned value
 *   R|S|D|X <clock> <status> <stage>
 *                              LIBCD called the game's ready / sync / read / XA ready callback;
 *                              stage: the main-loop stages entered since the last VSync when
 *                              the interrupt landed in the game's code, -1 while it waited
 *   H <clock> <times>          the game's vblank handler ran this many times (not once) in
 *                              the vblank starting at clock
 *   I <clock> <stage>          that vblank's interrupt landed in the game's code, after this
 *                              many main-loop stages since the last VSync
 *
 * Every ST.EXE session (one M each: a new game, the game after a game over) is kept;
 * port_timing_select picks the one the port is running (port/sdk/timing.c).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <port/host.h>
#include <port/replay.h>

PortTimingEvent *port_timing_events;
int port_timing_count;

typedef struct {
    PortTimingEvent *events;
    int count;
    int capacity;
} Session;
static Session *sessions;
static int session_count;

int port_timing_select(int session) {
    if (session < 0 || session >= session_count) {
        port_timing_events = NULL;
        port_timing_count = 0;
        return 0;
    }
    port_timing_events = sessions[session].events;
    port_timing_count = sessions[session].count;
    return 1;
}

int port_timing_load(const char *path) {
    FILE *f = fopen(path, "r");
    char line[256];
    int main_events = 0;
    int total = 0;
    Session *cur = NULL;

    if (f == NULL) {
        port_log("[timing] cannot open %s\n", path);
        return -1;
    }
    while (fgets(line, sizeof line, f) != NULL) {
        PortTimingEvent e;
        char kind;
        char word[32];
        int clock;
        int fields;

        memset(&e, 0, sizeof e);
        e.b = -1;
        fields = sscanf(line, " %c %d %31s %d", &kind, &clock, word, &e.b);
        if (fields < 2) {
            continue;
        }
        if (kind == 'M') {
            sessions = realloc(sessions, sizeof *sessions * (size_t)(session_count + 1));
            cur = &sessions[session_count++];
            cur->events = NULL;
            cur->count = cur->capacity = 0;
            main_events = 0;
            continue;
        }
        if (cur == NULL) {
            continue;
        }
        e.kind = kind;
        e.clock = clock;
        if (kind == 'C' || kind == 'c' || kind == 'E' || kind == 'K') {
            snprintf(e.name, sizeof e.name, "%s", word);
            e.a = e.b;
        } else if (fields >= 3) {
            e.a = (int)strtol(word, NULL, 10);
        }
        e.main_before = main_events;
        if (kind == 'V' || kind == 'C' || kind == 'E' || kind == 'K' || kind == 'P' || kind == 'Q') {
            main_events++;
        }
        /* grown by half each time: a long run has a million events (by one each, the copies were
         * quadratic: minutes under AddressSanitizer, whose realloc always moves) */
        if (cur->count == cur->capacity) {
            cur->capacity = cur->capacity < 1024 ? 1024 : cur->capacity + cur->capacity / 2;
            cur->events = realloc(cur->events, sizeof e * (size_t)cur->capacity);
            if (cur->events == NULL) {
                port_exit(1, "out of memory reading the timing trace");
            }
        }
        cur->events[cur->count++] = e;
        total++;
    }
    fclose(f);
    port_log("[timing] %d events in %d ST.EXE session(s) from %s\n", total, session_count, path);
    port_timing_select(0);
    return 0;
}
