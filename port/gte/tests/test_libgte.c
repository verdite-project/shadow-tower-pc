/*
 * test_libgte.c - hand-checked vectors for libgte.c and rcpoly.c.
 * No retail data needed (the differential harness and
 * test_libgte_retail.c cover bit-exactness against the original code).
 * Build: gte.c libgte.c rcpoly.c, include dir port/gte. Returns nonzero on
 * failure.
 */
#include <stdio.h>
#include <string.h>

#include "libgte.h"
#include "rcpoly_prims.h"

static int failures;

#define CHECK_EQ(what, got, want)                                                       \
    do {                                                                                \
        long long g_ = (long long)(got), w_ = (long long)(want);                        \
        if (g_ != w_) {                                                                 \
            printf("FAIL %s:%d %s: got %lld, want %lld\n", __FILE__, __LINE__, what, g_, w_); \
            failures++;                                                                 \
        }                                                                               \
    } while (0)

static void set_identity(MATRIX *m)
{
    memset(m, 0, sizeof *m);
    m->m[0][0] = m->m[1][1] = m->m[2][2] = ONE;
}

static void check_matrix(const char *what, const MATRIX *m, const int16_t want[3][3])
{
    int i, j;
    for (i = 0; i < 3; i++)
        for (j = 0; j < 3; j++)
            if (m->m[i][j] != want[i][j]) {
                printf("FAIL %s: m[%d][%d] = %d, want %d\n", what, i, j, m->m[i][j], want[i][j]);
                failures++;
            }
}

static void test_trig(void)
{
    CHECK_EQ("rsin(0)", rsin(0), 0);
    CHECK_EQ("rsin(1024)", rsin(1024), 4096);
    CHECK_EQ("rsin(512)", rsin(512), 2896); /* 4096 * sin 45deg = 2896.3 */
    CHECK_EQ("rsin(2048)", rsin(2048), 0);
    CHECK_EQ("rsin(3072)", rsin(3072), -4096);
    CHECK_EQ("rsin(-1024)", rsin(-1024), -4096);
    CHECK_EQ("rsin(4096+1024)", rsin(4096 + 1024), 4096);
    CHECK_EQ("rcos(0)", rcos(0), 4096);
    CHECK_EQ("rcos(-1024)", rcos(-1024), 0);
    CHECK_EQ("rcos(2048)", rcos(2048), -4096);
    CHECK_EQ("rcos(-2048)", rcos(-2048), -4096);
    CHECK_EQ("rcos(3072)", rcos(3072), 0);
    CHECK_EQ("rcos(4096)", rcos(4096), 4096);

    CHECK_EQ("ratan2(0,0)", ratan2(0, 0), 0);
    CHECK_EQ("ratan2(0,1)", ratan2(0, 1), 0);
    CHECK_EQ("ratan2(1,0)", ratan2(1, 0), 1024);
    CHECK_EQ("ratan2(100,100)", ratan2(100, 100), 512);
    CHECK_EQ("ratan2(0,-1)", ratan2(0, -1), 2048);
    CHECK_EQ("ratan2(-1,0)", ratan2(-1, 0), -1024);
    CHECK_EQ("ratan2(100,-100)", ratan2(100, -100), 1536);
    CHECK_EQ("ratan2(-100,-100)", ratan2(-100, -100), -1536);
    CHECK_EQ("ratan2(-100,100)", ratan2(-100, 100), -512);
    CHECK_EQ("ratan2(1<<24,1<<24)", ratan2(1 << 24, 1 << 24), 512);

    /* catan is a 12-step CORDIC with a coarse table: catan(4096) ~ 45deg. */
    CHECK_EQ("catan(4096)", catan(4096), 511);
    CHECK_EQ("catan(0)", catan(0), 1);
}

static void test_roots(void)
{
    stgte_long b = -1, c = -1;

    CHECK_EQ("SquareRoot0(0)", SquareRoot0(0), 0);
    CHECK_EQ("SquareRoot0(1)", SquareRoot0(1), 1);
    CHECK_EQ("SquareRoot0(4)", SquareRoot0(4), 2);
    CHECK_EQ("SquareRoot0(4096)", SquareRoot0(4096), 64);
    CHECK_EQ("SquareRoot0(1<<24)", SquareRoot0(1 << 24), 4096);
    /* 0x7FFFFFFF: n = 127 -> floor(512 * sqrt 127) = 5769, * 2^15 >> 12. */
    CHECK_EQ("SquareRoot0(0x7FFFFFFF)", SquareRoot0(0x7FFFFFFF), 5769 * 8);
    CHECK_EQ("SquareRoot0 leaves LZCS", stgte_mfc2(30), 0x7FFFFFFF);

    InvSquareRoot(4096, &b, &c);
    CHECK_EQ("InvSquareRoot(4096) b", b, 4096);
    CHECK_EQ("InvSquareRoot(4096) c", c, 6);
    b = c = 1234;
    InvSquareRoot(0, &b, &c); /* LZCR = 32: outputs untouched */
    CHECK_EQ("InvSquareRoot(0) b", b, 1234);
}

static void test_normal(void)
{
    SVECTOR in = { 4096, 0, 0, 0 }, out;
    VECTOR vin = { 0, -300, 400, 0 };
    MATRIX m, n;
    static const int16_t ident[3][3] = { { 4096, 0, 0 }, { 0, 4096, 0 }, { 0, 0, 4096 } };

    CHECK_EQ("VectorNormalSS sum", VectorNormalSS(&in, &out), 4096 * 4096);
    CHECK_EQ("VectorNormalSS x", out.vx, 4096);
    CHECK_EQ("VectorNormalSS y", out.vy, 0);
    CHECK_EQ("VectorNormalSS IR0", (int32_t)stgte_mfc2(8), 4096);

    /* (0, -3, 4) * 100: length 500, normalised (0, -0.6, 0.8). The table
     * lookup truncates, so allow the retail result (-2456, 3275 here). */
    CHECK_EQ("VectorNormalS sum", VectorNormalS(&vin, &out), 250000);
    CHECK_EQ("VectorNormalS x", out.vx, 0);
    if (out.vy > -2448 || out.vy < -2464 || out.vz < 3268 || out.vz > 3284) {
        printf("FAIL VectorNormalS (0,-300,400) -> (%d,%d,%d)\n", out.vx, out.vy, out.vz);
        failures++;
    }

    set_identity(&m);
    stgte_ctc2(0, 0x12345678); /* RT is saved and restored around the cross products */
    MatrixNormal(&m, &n);
    check_matrix("MatrixNormal(identity)", &n, ident);
    CHECK_EQ("MatrixNormal restores RT", stgte_cfc2(0), 0x12345678);
}

static void test_matrices(void)
{
    MATRIX a, b, r;
    SVECTOR sv = { 1, -2, 3, 0 }, sout, ang = { 0, 0, 0, 0 };
    VECTOR v = { 2048, 4096, 8192, 0 }, vout;
    static const int16_t ident[3][3] = { { 4096, 0, 0 }, { 0, 4096, 0 }, { 0, 0, 4096 } };
    static const int16_t rz90[3][3] = { { 0, -4096, 0 }, { 4096, 0, 0 }, { 0, 0, 4096 } };
    static const int16_t sample[3][3] = { { 1, 2, 3 }, { -4, 5, -6 }, { 700, -800, 900 } };
    static const int16_t sampleT[3][3] = { { 1, -4, 700 }, { 2, 5, -800 }, { 3, -6, 900 } };
    static const int16_t scaled[3][3] = { { 2048, 0, 0 }, { 0, 4096, 0 }, { 0, 0, 8192 } };
    int i, j;

    InitGeom();
    CHECK_EQ("InitGeom H", stgte_cfc2(26), 1000);
    CHECK_EQ("InitGeom DQA", (int32_t)stgte_cfc2(27), -4194);
    CHECK_EQ("InitGeom ZSF3", stgte_cfc2(29), 341);

    memset(&r, 0x55, sizeof r);
    RotMatrix(&ang, &r);
    check_matrix("RotMatrix(0,0,0)", &r, ident);
    RotMatrixYXZ(&ang, &r);
    check_matrix("RotMatrixYXZ(0,0,0)", &r, ident);
    RotMatrixZYX(&ang, &r);
    check_matrix("RotMatrixZYX(0,0,0)", &r, ident);
    RotMatrixZYX_gte(&ang, &r);
    check_matrix("RotMatrixZYX_gte(0,0,0)", &r, ident);
    set_identity(&r);
    RotMatrixZ(1024, &r);
    check_matrix("RotMatrixZ(90deg)", &r, rz90);
    set_identity(&r);
    RotMatrixX(4096, &r); /* full turn */
    check_matrix("RotMatrixX(360deg)", &r, ident);

    set_identity(&a);
    memset(&b, 0, sizeof b);
    for (i = 0; i < 3; i++)
        for (j = 0; j < 3; j++)
            b.m[i][j] = sample[i][j];
    MulMatrix(&a, &b);
    check_matrix("MulMatrix(I, B)", &a, sample);
    CHECK_EQ("MulMatrix leaves RT = I", stgte_cfc2(0), 4096);
    set_identity(&a);
    MulMatrix2(&a, &b);
    check_matrix("MulMatrix2(I, B)", &b, sample);

    set_identity(&a);
    a.t[0] = 10;
    a.t[1] = 20;
    a.t[2] = 30;
    b.t[0] = 1;
    b.t[1] = 2;
    b.t[2] = 3;
    CompMatrix(&a, &b, &r);
    check_matrix("CompMatrix(I, B)", &r, sample);
    CHECK_EQ("CompMatrix t0", r.t[0], 11);
    CHECK_EQ("CompMatrix t2", r.t[2], 33);

    TransposeMatrix(&b, &r);
    check_matrix("TransposeMatrix", &r, sampleT);
    TransposeMatrix(&r, &r);
    check_matrix("TransposeMatrix in place", &r, sample);

    set_identity(&a);
    ScaleMatrix(&a, &v);
    check_matrix("ScaleMatrix", &a, scaled);

    set_identity(&a);
    ApplyMatrix(&a, &sv, &vout);
    CHECK_EQ("ApplyMatrix x", vout.vx, 1);
    CHECK_EQ("ApplyMatrix y", vout.vy, -2);
    CHECK_EQ("ApplyMatrix z", vout.vz, 3);
    ApplyMatrixSV(&a, &sv, &sout);
    CHECK_EQ("ApplyMatrixSV y", sout.vy, -2);

    TransMatrix(&a, &v);
    CHECK_EQ("TransMatrix", a.t[2], 8192);
    SetTransMatrix(&a);
    CHECK_EQ("SetTransMatrix", (int32_t)stgte_cfc2(7), 8192);

    {
        SVECTOR ot[2] = { { 100, 100, 100, 0 }, { 0, 0, 0, 0 } };
        SVECTOR df[2] = { { 4096, -4096, 2048, 0 }, { 8, 16, 24, 0 } };
        gteMIMefunc(ot, df, 2, 2048); /* += df * 0.5 */
        CHECK_EQ("gteMIMefunc x0", ot[0].vx, 2148);
        CHECK_EQ("gteMIMefunc y0", ot[0].vy, -1948);
        CHECK_EQ("gteMIMefunc z1", ot[1].vz, 12);
    }
}

/* ---- RCpoly ---------------------------------------------------------------- */

static void rc_setup_gte(void)
{
    MATRIX m;
    InitGeom();
    stgte_ctc2(24, 160u << 16);
    stgte_ctc2(25, 120u << 16);
    set_identity(&m);
    m.t[2] = 1000;
    stgte_ctc2(0, 4096);
    stgte_ctc2(1, 0);
    stgte_ctc2(2, 4096);
    stgte_ctc2(3, 0);
    stgte_ctc2(4, 4096);
    SetTransMatrix(&m);
}

static void rc_vertex(RVECTOR *r, int x, int y, int sx, int sy, uint32_t sz, int u, int v)
{
    memset(r, 0, sizeof *r);
    r->v.vx = (int16_t)x;
    r->v.vy = (int16_t)y;
    r->sxy.vx = (int16_t)sx;
    r->sxy.vy = (int16_t)sy;
    r->sz = sz;
    r->uv[0] = (uint8_t)u;
    r->uv[1] = (uint8_t)v;
    r->c.r = 0x80;
    r->c.g = 0x40;
    r->c.b = 0x20;
}

static void rc_tri(DIVPOLYGON3 *d, uint32_t *ot, uint32_t ndiv, uint32_t sz, int dx)
{
    memset(d, 0, sizeof *d);
    d->ndiv = ndiv;
    d->pih = 320;
    d->piv = 240;
    d->clut = 0x1234;
    d->tpage = 0x0025;
    d->rgbc.r = 0x80;
    d->rgbc.g = 0x80;
    d->rgbc.b = 0x80;
    d->rgbc.cd = 0x24;
    d->ot = ot;
    /* model x/y 0..1000 at z 1000 project to 160..1160 / 120..1120 with H 1000 */
    rc_vertex(&d->r0, -100, -100, 60 + dx, 20, sz, 0, 0);
    rc_vertex(&d->r1, 100, -100, 260 + dx, 20, sz, 64, 0);
    rc_vertex(&d->r2, -100, 100, 60 + dx, 220, sz, 0, 64);
    d->cr[0].r0 = &d->r0;
    d->cr[0].r1 = &d->r1;
    d->cr[0].r2 = &d->r2;
}

static void test_rcpoly(void)
{
    static POLY_FT3 ft3[80];
    static POLY_GT3 gt3[80];
    static POLY_FT4 ft4[80];
    static POLY_GT4 gt4[80];
    DIVPOLYGON3 d3;
    DIVPOLYGON4 d4;
    uint32_t ot = 0;
    uint32_t *end;

    rc_setup_gte();

    /* in view, ndiv 1 -> 4 primitives, linked through the OT word */
    rc_tri(&d3, &ot, 1, 1000, 0);
    end = RCpolyFT3(ft3, &d3);
    CHECK_EQ("FT3 ndiv1 count", (POLY_FT3 *)end - ft3, 4);
    CHECK_EQ("FT3 first tag", ft3[0].tag, 0x07000000u);
    CHECK_EQ("FT3 second tag", ft3[1].tag, 0x07000000u | ((uint32_t)(uintptr_t)&ft3[0] & 0xFFFFFF));
    CHECK_EQ("FT3 ot", ot, (uint32_t)(uintptr_t)&ft3[3] & 0xFFFFFF);
    CHECK_EQ("FT3 clut", ft3[0].clut, 0x1234);
    CHECK_EQ("FT3 tpage", ft3[0].tpage, 0x0025);
    CHECK_EQ("FT3 code", ft3[0].code, 0x24);
    /* first primitive is (r1, r12, r01): u of r12 = (64 + 0) / 2 */
    CHECK_EQ("FT3 u0", ft3[0].u0, 64);
    CHECK_EQ("FT3 u1", ft3[0].u1, 32);
    CHECK_EQ("FT3 x0", ft3[0].x0, 260);
    /* the midpoint r01 = (0,-100,0) projects to (160, 20) */
    CHECK_EQ("FT3 x2 (projected midpoint)", ft3[0].x2, 160);
    CHECK_EQ("FT3 y2 (projected midpoint)", ft3[0].y2, 20);

    rc_tri(&d3, &ot, 2, 1000, 0);
    end = RCpolyFT3(ft3, &d3);
    CHECK_EQ("FT3 ndiv2 count", (POLY_FT3 *)end - ft3, 16);
    rc_tri(&d3, &ot, 3, 1000, 0);
    end = RCpolyFT3(ft3, &d3);
    CHECK_EQ("FT3 ndiv3 count", (POLY_FT3 *)end - ft3, 64);

    /* every corner nearer than H/2 = 500: culled */
    rc_tri(&d3, &ot, 1, 499, 0);
    end = RCpolyFT3(ft3, &d3);
    CHECK_EQ("FT3 near cull", (POLY_FT3 *)end - ft3, 0);
    /* every corner right of OFX + pih/2 = 320: culled */
    rc_tri(&d3, &ot, 1, 1000, 300);
    end = RCpolyFT3(ft3, &d3);
    CHECK_EQ("FT3 right cull", (POLY_FT3 *)end - ft3, 0);

    /* GT3: the code byte is written into the leading corner */
    rc_tri(&d3, &ot, 1, 1000, 0);
    end = RCpolyGT3(gt3, &d3);
    CHECK_EQ("GT3 ndiv1 count", (POLY_GT3 *)end - gt3, 4);
    CHECK_EQ("GT3 tag len", gt3[0].tag >> 24, 9);
    CHECK_EQ("GT3 corner code", d3.r1.c.cd, 0x24);
    CHECK_EQ("GT3 r0", gt3[0].r0, 0x80);
    CHECK_EQ("GT3 code", gt3[0].code, 0x24);

    /* quads */
    memset(&d4, 0, sizeof d4);
    d4.ndiv = 2;
    d4.pih = 320;
    d4.piv = 240;
    d4.rgbc.cd = 0x2c;
    d4.ot = &ot;
    rc_vertex(&d4.r0, -100, -100, 60, 20, 1000, 0, 0);
    rc_vertex(&d4.r1, 100, -100, 260, 20, 1000, 64, 0);
    rc_vertex(&d4.r2, -100, 100, 60, 220, 1000, 0, 64);
    rc_vertex(&d4.r3, 100, 100, 260, 220, 1000, 64, 64);
    d4.cr[0].r0 = &d4.r0;
    d4.cr[0].r1 = &d4.r1;
    d4.cr[0].r2 = &d4.r2;
    d4.cr[0].r3 = &d4.r3;
    end = RCpolyFT4(ft4, &d4);
    CHECK_EQ("FT4 ndiv2 count", (POLY_FT4 *)end - ft4, 16);
    CHECK_EQ("FT4 tag len", ft4[0].tag >> 24, 9);
    /* first quad (r0, r01, r02, rc) of the first child */
    CHECK_EQ("FT4 x0", ft4[0].x0, 60);
    CHECK_EQ("FT4 u3 (centre of first child)", ft4[0].u3, 16);
    CHECK_EQ("FT4 centre z", d4.cr[0].rc.sz, 1000);
    end = RCpolyGT4(gt4, &d4);
    CHECK_EQ("GT4 ndiv2 count", (POLY_GT4 *)end - gt4, 16);
    CHECK_EQ("GT4 tag len", gt4[0].tag >> 24, 12);
    CHECK_EQ("GT4 corner code", d4.r0.c.cd, 0x2c);
}

int main(void)
{
    test_trig();
    test_roots();
    test_normal();
    test_matrices();
    test_rcpoly();
    if (failures) {
        printf("test_libgte: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_libgte: all passed\n");
    return 0;
}
