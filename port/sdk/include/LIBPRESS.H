/* LIBPRESS: the MDEC (port/sdk/press.c; M0 decodes nothing). */
#ifndef PORT_LIBPRESS_H
#define PORT_LIBPRESS_H

#include <sys/types.h>

void DecDCTReset(int mode);
void DecDCTin(u_long *buf, int mode);
void DecDCTout(u_long *buf, int size);
int DecDCTvlc(u_long *bs, u_long *buf);
int DecDCToutCallback(void (*func)(void));

#endif
