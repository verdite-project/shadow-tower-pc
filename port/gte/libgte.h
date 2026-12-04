/* STUB: replaced by m0/gte */
/*
 * LIBGTE's types and the LIBGTE functions the game calls. The SDK's `long`
 * fields are 32-bit here on every host (int), so the records keep their PS1
 * sizes where the game copies them from disc or scratchpad.
 */
#ifndef PORT_GTE_LIBGTE_H
#define PORT_GTE_LIBGTE_H

#include <sys/types.h>

#define ONE 4096

typedef struct {
    short m[3][3];
    long t[3];
} MATRIX;

typedef struct {
    long vx, vy;
    long vz, pad;
} VECTOR;

typedef struct {
    short vx, vy;
    short vz, pad;
} SVECTOR;

typedef struct {
    u_char r, g, b, cd;
} CVECTOR;

typedef struct {
    short vx, vy;
} DVECTOR;

/* the recursive polygon division buffers (RCpoly*, psyq/divpoly.h) */
typedef struct {
    SVECTOR v;
    u_char uv[2];
    u_short pad;
    CVECTOR c;
    DVECTOR sxy;
    u_long sz;
} RVECTOR;

typedef struct {
    RVECTOR r01, r12, r20;
    RVECTOR *r0, *r1, *r2;
    u_long *rtn;
} CRVECTOR3;

typedef struct {
    u_long ndiv;
    u_long pih, piv;
    u_short clut, tpage;
    CVECTOR rgbc;
    u_long *ot;
    RVECTOR r0, r1, r2;
    CRVECTOR3 cr[5];
} DIVPOLYGON3;

typedef struct {
    RVECTOR r01, r02, r31, r32, rc;
    RVECTOR *r0, *r1, *r2, *r3;
    u_long *rtn;
} CRVECTOR4;

typedef struct {
    u_long ndiv;
    u_long pih, piv;
    u_short clut, tpage;
    CVECTOR rgbc;
    u_long *ot;
    RVECTOR r0, r1, r2, r3;
    CRVECTOR4 cr[5];
} DIVPOLYGON4;

void InitGeom(void);
VECTOR *ApplyMatrix(MATRIX *m, SVECTOR *v0, VECTOR *v1);
SVECTOR *ApplyMatrixSV(MATRIX *m, SVECTOR *v0, SVECTOR *v1);
MATRIX *MulMatrix(MATRIX *m0, MATRIX *m1);
MATRIX *MulMatrix2(MATRIX *m0, MATRIX *m1);
MATRIX *RotMatrix(SVECTOR *r, MATRIX *m);
MATRIX *RotMatrixX(long r, MATRIX *m);
MATRIX *RotMatrixY(long r, MATRIX *m);
MATRIX *RotMatrixZ(long r, MATRIX *m);
MATRIX *RotMatrixZYX(SVECTOR *r, MATRIX *m);
MATRIX *RotMatrixZYX_gte(SVECTOR *r, MATRIX *m);
MATRIX *ScaleMatrix(MATRIX *m, VECTOR *v);
MATRIX *TransMatrix(MATRIX *m, VECTOR *v);
long SquareRoot0(long a);
long VectorNormalS(VECTOR *v0, SVECTOR *v1);
/* catan is also C99's complex arc tangent: the game's is renamed */
#define catan(a) gte_catan(a)
int catan(int a);
long ratan2(long y, long x);
int rcos(int a);
int rsin(int a);
void gteMIMefunc(SVECTOR *otp, SVECTOR *dfp, long n, long p);

#endif
