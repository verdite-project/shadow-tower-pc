/* What the SDK replacements share among themselves (port/sdk/*.c). */
#ifndef PORT_SDK_H
#define PORT_SDK_H

/* run on each simulated vertical blank, by VSync (etc.c) */
void port_cd_vblank(void);
/* the vblank interrupt's root-counter events; returns how often the game's handler ran (0: the
 * PS1 serviced no vblank interrupt then, port/sdk/timing.c) */
int port_events_vblank(void);
void port_pad_vblank(void);
/* one vertical blank: the interrupts' work, then the frame limits */
void port_vblank(void);

#endif
