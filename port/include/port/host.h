/*
 * What the host gives the PS1 side: logging, the run's options and its end.
 * Safe to include from game code: no host headers, and no `long` (game-side
 * code is compiled with long as int on Linux, the host with its own long).
 */
#ifndef PORT_HOST_H
#define PORT_HOST_H

/* printf-style; to stderr, one line per call is the caller's business */
void port_log(const char *format, ...) __attribute__((format(printf, 1, 2)));
void port_vlog(const char *format, __builtin_va_list args);
/* ends the run (stub report, then exit) */
_Noreturn void port_exit(int code, const char *why);
/* logs the call stack */
void port_backtrace(void);
/* logs a crash (where, the call stack, the stubs) before the process ends */
void port_install_crash_handler(void);

typedef struct {
    const char *disc; /* the retail disc image (.bin or .cue) */
    int frames; /* stop after this many main-loop frames (0: never) */
    int max_vblanks; /* stop with an error after this many vblanks (0: never) */
    int verbose;
} PortOptions;

extern PortOptions port_options;

/* one simulated vertical blank: called by VSync (port/sdk/etc.c) */
extern unsigned int port_vblank_count;

#endif
