/*
 * The program state machine: PSX.EXE's loop (decomp src/boot/main.c) as host
 * code. PSX.EXE loads program 0 and, each time a program returns, the one whose
 * index the program left in the mailbox's next-program byte. Only ST.EXE is
 * ported; the others are skipped to where their usual path leads, so the run
 * always reaches ST:
 *
 *   0 STR.EXE   (attract movie)        -> 1 TITLE
 *   1 TITLE.EXE (title menu)           -> 2 OPTXT, as "new game" (mailbox byte 1 = 0)
 *   2 OPTXT.EXE (opening text)         -> 3 ST
 *   3 ST.EXE                           ported: runs; its .data/.bss start over each time
 *   4 END.EXE   (ending)               -> 1 TITLE
 *   5 VS.EXE    (versus mode)          -> 1 TITLE
 */
#include <kf/lib/types.h>
#include <kf/lib/memory_layout.h>
#include <port/host.h>
#include <port/images.h>
#include <port/programs.h>
#include <port/replay.h>

enum {
    PROGRAM_STR,
    PROGRAM_TITLE,
    PROGRAM_OPTXT,
    PROGRAM_ST,
    PROGRAM_END,
    PROGRAM_VS,
    PROGRAM_COUNT
};

static const char *const program_names[PROGRAM_COUNT] = {
    "STR.EXE", "TITLE.EXE", "OPTXT.EXE", "ST.EXE", "END.EXE", "VS.EXE",
};

/* where a program that is not ported leads */
static const u8 program_skip_to[PROGRAM_COUNT] = {
    PROGRAM_TITLE, PROGRAM_OPTXT, PROGRAM_ST, PROGRAM_ST, PROGRAM_TITLE, PROGRAM_TITLE,
};

int st_main(void);
void port_st_bounds_init(void);

_Noreturn void port_programs_run(void) {
    /* PSX.EXE's start: program 0, the mailbox cleared */
    int program = PROGRAM_STR;

    *NEXT_PROGRAM_BYTE = 0;
    *MAILBOX_BYTE_1 = 0;
    *MAILBOX_BYTE_2 = 0;
    *MAILBOX_BYTE_8 = 0;
    for (;;) {
        if (program != PROGRAM_ST) {
            int next = program < PROGRAM_COUNT ? program_skip_to[program] : PROGRAM_TITLE;

            port_log("[programs] %s is not ported: skipped to %s\n",
                program < PROGRAM_COUNT ? program_names[program] : "?", program_names[next]);
            if (program == PROGRAM_TITLE) {
                *MAILBOX_BYTE_1 = 0; /* a new game, not "continue" */
            }
            program = next;
            continue;
        }
        port_log("[programs] running ST.EXE\n");
        port_image_reset("st");
        port_st_bounds_init();
        port_timing_st_start();
        st_main();
        port_timing_st_end();
        program = *NEXT_PROGRAM_BYTE;
        port_log("[programs] ST.EXE returned; next program %d\n", program);
    }
}
