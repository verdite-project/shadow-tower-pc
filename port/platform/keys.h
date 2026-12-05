/* port/platform/keys.c: the save states', quick saves' and teleport's keys. Host code. */
#ifndef PORT_KEYS_H
#define PORT_KEYS_H

enum { PORT_KEY_F2 = 2, PORT_KEY_F4 = 4, PORT_KEY_F5, PORT_KEY_F6, PORT_KEY_F7, PORT_KEY_F9 = 9, PORT_KEY_F10 };

/* a key pressed (the window's, or --press's) */
void port_key(int key, int shift);
/* (each vblank, on the host's stack) the --press keys due */
void port_keys_vblank(void);
/* --press: 1 when taken */
int port_keys_parse_option(int argc, char **argv, int *i);
const char *port_keys_usage(void);

#endif
