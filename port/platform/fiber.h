/* port/platform/fiber.c: the game's fiber. Host code. */
#ifndef PORT_FIBER_H
#define PORT_FIBER_H

/* lays out a fresh game fiber that will run entry() at its first switch */
void port_fiber_create(void (*entry)(void));
/* (host) runs the game until it switches back */
void port_fiber_to_game(void);
/* (game) lets the host run until it switches back */
void port_fiber_to_host(void);
/* whether `here` (a local's address) is on the game's stack */
int port_fiber_on_game(const void *here);

#endif
