/*
 * The CD's audio and movie streams on the host side (port/movie): the XA audio
 * sectors LIBCD's drive meets in a real-time read go here instead of to a ready
 * callback, as the PS1's CD controller sends them to the SPU. Safe to include from
 * game code.
 */
#ifndef PORT_MOVIE_H
#define PORT_MOVIE_H

/* an XA audio sector, the 2340 bytes after its sync pattern (header, subheader, data) */
void port_xa_sector(const unsigned char *raw);
/* a new XA stream starts (a read was started or stopped): the decoder's history is cleared */
void port_xa_reset(void);
/* XA sectors decoded so far (tests, logs) */
unsigned int port_xa_sectors_played(void);

#endif
