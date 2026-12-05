/* port/platform/quicksave.c: quick saves and the teleport, the host's side. Host code. */
#ifndef PORT_QUICKSAVE_HOST_H
#define PORT_QUICKSAVE_HOST_H

/* (each vblank, on the host's stack) moves the command line's requests on, drops stale ones */
void port_quick_vblank(void);
/* a save state was loaded: a request under way belongs to the game left behind, dropped */
void port_quick_forget(void);
/* --quick-save-at, --quick-load, --quick-image-only, --teleport: 1 when taken */
int port_quick_parse_option(int argc, char **argv, int *i);
const char *port_quick_usage(void);

#endif
