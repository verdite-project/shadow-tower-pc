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
/* LIBCD's streaming (cd.c, cd_stream.c): a data sector of a CdRead2 stream (its 2048 data bytes),
 * and whether the drive is still reading one */
void port_cd_stream_sector(const unsigned char *data);
int port_cd_streaming(void);
/* KF_BUSY_WAIT's pass: one vertical blank (etc.c) */
void port_busy_wait(void);

#endif
