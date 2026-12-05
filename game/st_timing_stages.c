/*
 * The main loop's stage functions for the timing replay (port/sdk/timing.c;
 * tools/state-compare/README.md, "Timing replay"): their addresses, from the
 * generated list. No game header is included: the functions are only named
 * here, never called.
 */
#define STAGE(name) void name(void);
#include "st_timing_stages.inc"
#undef STAGE

#define STAGE(name) (const void *)name,
const void *const port_timing_stage_fns[] = {
#include "st_timing_stages.inc"
};
#undef STAGE

#define STAGE(name) #name,
const char *const port_timing_stage_names[] = {
#include "st_timing_stages.inc"
};
#undef STAGE

const int port_timing_stage_count = (int)(sizeof port_timing_stage_fns / sizeof port_timing_stage_fns[0]);
