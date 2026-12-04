/*
 * libgte.h - clean-room replacement for the LIBGTE.H types and the LIBGTE
 * library functions Shadow Tower calls.
 *
 * Structure layouts follow the PS1 ABI with fixed-width types, so a VECTOR
 * is 16 bytes and a MATRIX 32 bytes on every host, whatever `long` is.
 * The only exception is pointers (DIVPOLYGON*, CRVECTOR*), which are host
 * pointers; no code may rely on those structures' PS1 byte offsets.
 *
 * Signatures follow the Runtime Library 4.2 prototypes with `long` spelled
 * int32_t.
 */
#ifndef ST_LIBGTE_H
#define ST_LIBGTE_H

#include <stddef.h>
#include <stdint.h>

#include "gte.h"

#ifdef __cplusplus
extern "C" {
#endif

#ifndef ONE
#define ONE 4096 /* 1.0 in GTE fixed point */
#endif

typedef struct {
    int16_t m[3][3]; /* 3x3 rotation matrix */
    int32_t t[3];    /* translation         */
} MATRIX;

typedef struct {
    int32_t vx, vy;
    int32_t vz, pad;
} VECTOR;

typedef struct {
    int16_t vx, vy;
    int16_t vz, pad;
} SVECTOR;

typedef struct {
    uint8_t r, g, b, cd;
} CVECTOR;

typedef struct {
    int16_t vx, vy;
} DVECTOR;

/* Division vertex for RCpoly*: 24 bytes, no pointers. */
typedef struct {
    SVECTOR v;
    uint8_t uv[2];
    uint16_t pad;
    CVECTOR c;
    DVECTOR sxy;
    uint32_t sz; /* clip z */
} RVECTOR;

typedef struct {
    RVECTOR r01, r12, r20;
    RVECTOR *r0, *r1, *r2;
    uint32_t *rtn;
} CRVECTOR3;

typedef struct {
    uint32_t ndiv;     /* number of divisions */
    uint32_t pih, piv; /* clipping area       */
    uint16_t clut, tpage;
    CVECTOR rgbc;
    uint32_t *ot;
    RVECTOR r0, r1, r2;
    CRVECTOR3 cr[5];
} DIVPOLYGON3;

typedef struct {
    RVECTOR r01, r02, r31, r32, rc;
    RVECTOR *r0, *r1, *r2, *r3;
    uint32_t *rtn;
} CRVECTOR4;

typedef struct {
    uint32_t ndiv;
    uint32_t pih, piv;
    uint16_t clut, tpage;
    CVECTOR rgbc;
    uint32_t *ot;
    RVECTOR r0, r1, r2, r3;
    CRVECTOR4 cr[5];
} DIVPOLYGON4;

/* ---- trigonometry and roots (CPU, table driven) ------------------------- */
int rsin(int a);
int rcos(int a);
/* `catan` is also C99's complex arc tangent (<complex.h>; the name is
 * reserved for external linkage and clang treats it as a builtin), so the
 * LIBGTE one is linked as stgte_catan. */
#define catan stgte_catan
int catan(int a);
int32_t ratan2(int32_t y, int32_t x);
int32_t SquareRoot0(int32_t a);
void InvSquareRoot(int32_t a, int32_t *b, int32_t *c);
int32_t VectorNormalS(VECTOR *v0, SVECTOR *v1);
int32_t VectorNormalSS(SVECTOR *v0, SVECTOR *v1);
void MatrixNormal(MATRIX *m, MATRIX *n);

/* ---- setup ------------------------------------------------------------- */
void InitGeom(void);
void SetTransMatrix(MATRIX *m);
void gteMIMefunc(SVECTOR *otp, SVECTOR *dfp, int32_t n, int32_t p);

/* ---- matrices ---------------------------------------------------------- */
MATRIX *MulMatrix(MATRIX *m0, MATRIX *m1);
MATRIX *MulMatrix2(MATRIX *m0, MATRIX *m1);
MATRIX *CompMatrix(MATRIX *m0, MATRIX *m1, MATRIX *m2);
VECTOR *ApplyMatrix(MATRIX *m, SVECTOR *v0, VECTOR *v1);
SVECTOR *ApplyMatrixSV(MATRIX *m, SVECTOR *v0, SVECTOR *v1);
MATRIX *TransMatrix(MATRIX *m, VECTOR *v);
MATRIX *ScaleMatrix(MATRIX *m, VECTOR *v);
MATRIX *TransposeMatrix(MATRIX *m0, MATRIX *m1);
MATRIX *RotMatrix(SVECTOR *r, MATRIX *m);
MATRIX *RotMatrixYXZ(SVECTOR *r, MATRIX *m);
MATRIX *RotMatrixZYX(SVECTOR *r, MATRIX *m);
MATRIX *RotMatrixX(int32_t r, MATRIX *m);
MATRIX *RotMatrixY(int32_t r, MATRIX *m);
MATRIX *RotMatrixZ(int32_t r, MATRIX *m);
MATRIX *RotMatrixZYX_gte(SVECTOR *r, MATRIX *m);

/* RCpoly* (recursive polygon subdivision) live in rcpoly.c and are
 * declared by the decomp's psyq/divpoly.h, because they need LIBGPU's
 * primitive types (rcpoly_prims.h declares them for builds without
 * LIBGPU.H).
 *
 * Primitive linking: RCpoly* write `*ot = addr & 0xFFFFFF` and
 * `prim->tag = old_ot_word | (len << 24)`. What a primitive's 24-bit
 * "address" is on the PC is up to the port; this hook supplies it.
 * Default: (uint32_t)(uintptr_t)prim & 0xFFFFFF. Never NULL. */
typedef uint32_t (*StGtePrimAddrFn)(const void *prim);
extern StGtePrimAddrFn stgte_prim_addr;

/* ---- table image (tests) ----------------------------------------------- */
/* Build the LIBGTE lookup tables (done lazily by every function that needs
 * them; InitGeom also does it). */
void stgte_tables_init(void);
/* The generated table block, laid out like ST.EXE's (0x80081710 onwards,
 * little-endian halfwords): sin[1025], gap, catan[12] words, sqrt[192],
 * gap, isqrt[192], gap, sincos[4096] words, ratan[1025]. */
const int16_t *stgte_tables_image(size_t *halfwords);

#ifdef __cplusplus
}
#endif

#endif /* ST_LIBGTE_H */
