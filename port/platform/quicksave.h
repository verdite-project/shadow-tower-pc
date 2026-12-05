/* port/platform/quicksave.c: quick saves and the teleport, the host's side. Host code. */
#ifndef PORT_QUICKSAVE_HOST_H
#define PORT_QUICKSAVE_HOST_H

/* (port_vblank's safe point) moves a request on, and drops a stale one */
void port_quick_vblank(void);

#endif
