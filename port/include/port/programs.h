/*
 * The program state machine that stands in for PSX.EXE (game/st_programs.c).
 * Safe to include from game code.
 */
#ifndef PORT_PROGRAMS_H
#define PORT_PROGRAMS_H

/* Runs the programs from the first one PSX.EXE would load, for good. */
_Noreturn void port_programs_run(void);

#endif
