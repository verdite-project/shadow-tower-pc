/*
 * rcpoly_prims.h - the four GPU primitive types RCpoly* write, in the PS1
 * layout, for builds that do not have the port's LIBGPU.H (the tests, and
 * until the scaffold provides it). Member names follow the Runtime Library
 * 4.2 primitives so rcpoly.c compiles against either definition.
 *
 * Define STGTE_HAVE_LIBGPU to use <LIBGPU.H> instead.
 */
#ifndef ST_RCPOLY_PRIMS_H
#define ST_RCPOLY_PRIMS_H

#include <stdint.h>

#include "libgte.h"

#ifdef __cplusplus
extern "C" {
#endif

#ifdef STGTE_HAVE_LIBGPU
#include <LIBGPU.H>
#else

/* Flat textured triangle, 32 bytes. */
typedef struct {
    uint32_t tag;
    uint8_t r0, g0, b0, code;
    int16_t x0, y0;
    uint8_t u0, v0;
    uint16_t clut;
    int16_t x1, y1;
    uint8_t u1, v1;
    uint16_t tpage;
    int16_t x2, y2;
    uint8_t u2, v2;
    uint16_t pad1;
} POLY_FT3;

/* Flat textured quadrangle, 40 bytes. */
typedef struct {
    uint32_t tag;
    uint8_t r0, g0, b0, code;
    int16_t x0, y0;
    uint8_t u0, v0;
    uint16_t clut;
    int16_t x1, y1;
    uint8_t u1, v1;
    uint16_t tpage;
    int16_t x2, y2;
    uint8_t u2, v2;
    uint16_t pad1;
    int16_t x3, y3;
    uint8_t u3, v3;
    uint16_t pad2;
} POLY_FT4;

/* Gouraud textured triangle, 40 bytes. */
typedef struct {
    uint32_t tag;
    uint8_t r0, g0, b0, code;
    int16_t x0, y0;
    uint8_t u0, v0;
    uint16_t clut;
    uint8_t r1, g1, b1, p1;
    int16_t x1, y1;
    uint8_t u1, v1;
    uint16_t tpage;
    uint8_t r2, g2, b2, p2;
    int16_t x2, y2;
    uint8_t u2, v2;
    uint16_t pad2;
} POLY_GT3;

/* Gouraud textured quadrangle, 52 bytes. */
typedef struct {
    uint32_t tag;
    uint8_t r0, g0, b0, code;
    int16_t x0, y0;
    uint8_t u0, v0;
    uint16_t clut;
    uint8_t r1, g1, b1, p1;
    int16_t x1, y1;
    uint8_t u1, v1;
    uint16_t tpage;
    uint8_t r2, g2, b2, p2;
    int16_t x2, y2;
    uint8_t u2, v2;
    uint16_t pad2;
    uint8_t r3, g3, b3, p3;
    int16_t x3, y3;
    uint8_t u3, v3;
    uint16_t pad3;
} POLY_GT4;

#endif /* STGTE_HAVE_LIBGPU */

/* Subdivide divp (whose cr[0].r0.. must point at the corner RVECTORs, as
 * the game sets them) into 4^ndiv primitives, culling sub-polygons that lie
 * wholly in front of H/2 or wholly outside the pih x piv window around
 * (OFX, OFY). Returns the primitive pointer past the last one written. */
uint32_t *RCpolyFT3(POLY_FT3 *s, DIVPOLYGON3 *divp);
uint32_t *RCpolyFT4(POLY_FT4 *s, DIVPOLYGON4 *divp);
uint32_t *RCpolyGT3(POLY_GT3 *s, DIVPOLYGON3 *divp);
uint32_t *RCpolyGT4(POLY_GT4 *s, DIVPOLYGON4 *divp);

#ifdef __cplusplus
}
#endif

#endif /* ST_RCPOLY_PRIMS_H */
