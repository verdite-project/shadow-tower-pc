/*
 * The SDK calls the port does not carry out yet, counted by name; the counts
 * are printed when the run ends (port/platform/stubs.c). Safe to include from
 * game code.
 */
#ifndef PORT_STUBS_H
#define PORT_STUBS_H

/* counts one call of `name`; logs the first one */
void port_stub_hit(const char *name);
#define PORT_STUB() port_stub_hit(__func__)

void port_stubs_report(void);

#endif
