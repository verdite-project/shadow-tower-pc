/*
 * The host buffers that stand in for the PS1's fixed memory: main RAM (an
 * arena for the game's heap and the FDAT overlay area), the scratchpad and the
 * program mailbox. Safe to include from game code: no host headers.
 */
#ifndef PORT_MEMORY_H
#define PORT_MEMORY_H

/* The arena's size: the PS1's 2 MB, doubled for the records that hold
 * pointers. A power of two, and the arena is aligned to it. */
#define PORT_MAIN_RAM_BYTES 0x400000
/* The scratchpad: the PS1's 1 KB, with room for 64-bit records. */
#define PORT_SCRATCHPAD_BYTES 0x4000

extern unsigned char *port_main_ram;
extern unsigned char port_scratchpad[PORT_SCRATCHPAD_BYTES];
extern unsigned char port_mailbox[16];

/* Allocates the arena; the first thing main does. */
void port_memory_init(void);

#endif
