/* STUB: replaced by m0/gte */
/* The LIBGTE functions the game calls, just enough to link and not crash. */
/* game-side code: no host headers (long is int on Linux); the math is the compiler's builtins */
#include <MEMORY.H>
#include <LIBGTE.H>
#include <LIBGPU.H>
#include <psyq/divpoly.h>

static void identity(MATRIX *m) {
    memset(m, 0, sizeof(*m));
    m->m[0][0] = m->m[1][1] = m->m[2][2] = ONE;
}

void InitGeom(void) {}
VECTOR *ApplyMatrix(MATRIX *m, SVECTOR *v0, VECTOR *v1) {
    (void)m;
    v1->vx = v0->vx, v1->vy = v0->vy, v1->vz = v0->vz;
    return v1;
}
SVECTOR *ApplyMatrixSV(MATRIX *m, SVECTOR *v0, SVECTOR *v1) {
    (void)m;
    *v1 = *v0;
    return v1;
}
MATRIX *MulMatrix(MATRIX *m0, MATRIX *m1) { (void)m1; return m0; }
MATRIX *MulMatrix2(MATRIX *m0, MATRIX *m1) { (void)m0; return m1; }
MATRIX *RotMatrix(SVECTOR *r, MATRIX *m) { (void)r; identity(m); return m; }
MATRIX *RotMatrixX(long r, MATRIX *m) { (void)r; return m; }
MATRIX *RotMatrixY(long r, MATRIX *m) { (void)r; return m; }
MATRIX *RotMatrixZ(long r, MATRIX *m) { (void)r; return m; }
MATRIX *RotMatrixZYX(SVECTOR *r, MATRIX *m) { (void)r; identity(m); return m; }
MATRIX *RotMatrixZYX_gte(SVECTOR *r, MATRIX *m) { (void)r; identity(m); return m; }
MATRIX *ScaleMatrix(MATRIX *m, VECTOR *v) { (void)v; return m; }
MATRIX *TransMatrix(MATRIX *m, VECTOR *v) {
    m->t[0] = v->vx, m->t[1] = v->vy, m->t[2] = v->vz;
    return m;
}
long SquareRoot0(long a) { return a > 0 ? (long)__builtin_sqrt((double)a) : 0; }
long VectorNormalS(VECTOR *v0, SVECTOR *v1) {
    (void)v0;
    v1->vx = v1->vy = 0, v1->vz = ONE;
    return 0;
}
int catan(int a) { return (int)(__builtin_atan(a / 4096.0) * 2048.0 / 3.14159265358979); }
long ratan2(long y, long x) { return (long)(__builtin_atan2((double)y, (double)x) * 2048.0 / 3.14159265358979); }
int rsin(int a) { return (int)(__builtin_sin(a * 3.14159265358979 / 2048.0) * 4096.0); }
int rcos(int a) { return (int)(__builtin_cos(a * 3.14159265358979 / 2048.0) * 4096.0); }
void gteMIMefunc(SVECTOR *otp, SVECTOR *dfp, long n, long p) { (void)otp, (void)dfp, (void)n, (void)p; }

u_long *RCpolyF3(POLY_F3 *s, DIVPOLYGON3 *divp) { (void)divp; return (u_long *)s; }
u_long *RCpolyF4(POLY_F4 *s, DIVPOLYGON4 *divp) { (void)divp; return (u_long *)s; }
u_long *RCpolyFT3(POLY_FT3 *s, DIVPOLYGON3 *divp) { (void)divp; return (u_long *)s; }
u_long *RCpolyFT4(POLY_FT4 *s, DIVPOLYGON4 *divp) { (void)divp; return (u_long *)s; }
u_long *RCpolyG3(POLY_G3 *s, DIVPOLYGON3 *divp) { (void)divp; return (u_long *)s; }
u_long *RCpolyG4(POLY_G4 *s, DIVPOLYGON4 *divp) { (void)divp; return (u_long *)s; }
u_long *RCpolyGT3(POLY_GT3 *s, DIVPOLYGON3 *divp) { (void)divp; return (u_long *)s; }
u_long *RCpolyGT4(POLY_GT4 *s, DIVPOLYGON4 *divp) { (void)divp; return (u_long *)s; }
