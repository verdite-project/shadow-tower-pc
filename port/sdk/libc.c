/*
 * The Psy-Q C library calls that are not the host's: printf (to the log),
 * exit, itoa, index and rand (the PS1's sequence, so a run draws the same
 * numbers as the original).
 */
#include <kf/lib/null.h>
#include <stdarg.h>
#include <psyq/libc.h>
#include <port/host.h>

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

static unsigned int rand_next = 1;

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
