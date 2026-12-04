/* LIBGTE's recursive polygon division: the C GTE's (port/gte/). */
#ifndef PORT_PSYQ_DIVPOLY_H
#define PORT_PSYQ_DIVPOLY_H

#include <sys/types.h>
#include <LIBGTE.H>
#include <LIBGPU.H>

u_long *RCpolyF3(POLY_F3 *s, DIVPOLYGON3 *divp);
u_long *RCpolyF4(POLY_F4 *s, DIVPOLYGON4 *divp);
u_long *RCpolyFT3(POLY_FT3 *s, DIVPOLYGON3 *divp);
u_long *RCpolyFT4(POLY_FT4 *s, DIVPOLYGON4 *divp);
u_long *RCpolyG3(POLY_G3 *s, DIVPOLYGON3 *divp);
u_long *RCpolyG4(POLY_G4 *s, DIVPOLYGON4 *divp);
u_long *RCpolyGT3(POLY_GT3 *s, DIVPOLYGON3 *divp);
u_long *RCpolyGT4(POLY_GT4 *s, DIVPOLYGON4 *divp);

#endif
