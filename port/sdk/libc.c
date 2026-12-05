/*
 * The Psy-Q C library calls that are not the host's: printf (to the log),
 * exit, itoa, index and rand (the PS1's sequence, so a run draws the same
 * numbers as the original).
 */
#include <kf/lib/null.h>
#include <stdarg.h>
#include <psyq/libc.h>
#include <port/host.h>
#include <port/replay.h>
#include <port/savestate.h>

int printf(const char *format, ...) {
    va_list args;

    va_start(args, format);
    port_log("[game] ");
    port_vlog(format, args);
    va_end(args);
    return 0;
}

void exit(int status) {
    port_exit(status, "the game called exit");
}

char *itoa(int value) {
    static char buf[16];
    char *p = buf + sizeof buf - 1;
    unsigned int u = value < 0 ? 0u - (unsigned int)value : (unsigned int)value;

    *p = '\0';
    do {
        *--p = (char)('0' + u % 10);
        u /= 10;
    } while (u != 0);
    if (value < 0) {
        *--p = '-';
    }
    return p;
}

char *index(char *s, char c) {
    for (;; s++) {
        if (*s == c) {
            return s;
        }
        if (*s == '\0') {
            return NULL;
        }
    }
}

/* ST's rand is the BIOS's (A(2Fh)), so the seed lives in the BIOS and is not
 * reset when ST.EXE starts again. Its start value is the BIOS's: --rand-seed
 * sets it (OpenBIOS, which tools/state-compare runs under PCSX-Redux, starts
 * at 0). */
static unsigned int rand_next = 1;

unsigned int port_rand_state(void) {
    return rand_next;
}

void port_rand_seed(unsigned int seed) {
    rand_next = seed;
}

int rand(void) {
    rand_next = rand_next * 1103515245 + 12345;
    return (int)((rand_next >> 16) & 0x7fff);
}

void srand(unsigned int seed) {
    rand_next = seed;
}

/* LIBC's memcpy as src/game/sound/xa.c declares it, with an int size (CMakeLists.txt,
 * ST_UNIT_PORT_DEFINES_st.xa) */
void *port_memcpy_int(void *dst, void *src, int size) {
    return memcpy(dst, src, (__typeof__(sizeof(0)))size);
}

/* save states (port/include/port/savestate.h): the BIOS's rand seed */
void port_libc_state(PortStateIo *io) {
    PORT_STATE(io, rand_next);
}
