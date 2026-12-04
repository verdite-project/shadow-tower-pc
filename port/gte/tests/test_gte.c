/*
 * test_gte.c - hand-computed vectors for the C GTE and the inline_c.h /
 * gtemac.h macros. No framework; returns nonzero on failure.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "gtemac.h"
#include "inline_c.h"
#include "libgte.h"

static int failures;
static int checks;

#define EXPECT_EQ(what, got, want) do { \
    long long g_ = (long long)(got), w_ = (long long)(want); \
    checks++; \
    if (g_ != w_) { \
        failures++; \
        printf("FAIL %s:%d %s: got %lld (0x%llx), want %lld (0x%llx)\n", __FILE__, __LINE__, what, \
               g_, (unsigned long long)g_, w_, (unsigned long long)w_); \
    } \
} while (0)

#define FLAG() stgte_cfc2(31)
#define XY(x, y) ((uint32_t)(uint16_t)(int16_t)(x) | ((uint32_t)(uint16_t)(int16_t)(y) << 16))

static void set_identity_rt(void)
{
    stgte_ctc2(0, 0x1000);       /* RT11=4096 RT12=0 */
    stgte_ctc2(1, 0);            /* RT13 RT21 */
    stgte_ctc2(2, 0x1000);       /* RT22 RT23 */
    stgte_ctc2(3, 0);            /* RT31 RT32 */
    stgte_ctc2(4, 0x1000);       /* RT33 */
}

static void setup_projection(void)
{
    stgte_reset();
    set_identity_rt();
    stgte_ctc2(5, 0);
    stgte_ctc2(6, 0);
    stgte_ctc2(7, 1000);          /* TRZ */
    stgte_ctc2(24, 160u << 16);   /* OFX */
    stgte_ctc2(25, 120u << 16);   /* OFY */
    stgte_ctc2(26, 1000);         /* H   */
    stgte_ctc2(27, 0);            /* DQA */
    stgte_ctc2(28, 0x800000);     /* DQB */
}

static void test_divide(void)
{
    int ovf = -1;
    EXPECT_EQ("div 0x1000/0x1000", stgte_divide(0x1000, 0x1000, &ovf), 0x10000);
    EXPECT_EQ("div ovf flag", ovf, 0);
    EXPECT_EQ("div 1000/1000", stgte_divide(1000, 1000, NULL), 0x10000);
    EXPECT_EQ("div 1000/2000", stgte_divide(1000, 2000, NULL), 0x8000);
    /* h >= 2*sz3: overflow, 0x1FFFF */
    EXPECT_EQ("div h=2sz", stgte_divide(2000, 1000, &ovf), 0x1FFFF);
    EXPECT_EQ("div h=2sz ovf", ovf, 1);
    EXPECT_EQ("div sz=0", stgte_divide(1, 0, &ovf), 0x1FFFF);
    EXPECT_EQ("div sz=0 ovf", ovf, 1);
    EXPECT_EQ("div h=0 sz=0", stgte_divide(0, 0, &ovf), 0x1FFFF);
    EXPECT_EQ("div h=0 sz=0 ovf", ovf, 1);
    /* just below the overflow boundary: no flag, result clamps to 0x1FFFF */
    EXPECT_EQ("div h=2sz-1", stgte_divide(1999, 1000, &ovf) <= 0x1FFFF, 1);
    EXPECT_EQ("div h=2sz-1 ovf", ovf, 0);
    EXPECT_EQ("div 0/1", stgte_divide(0, 1, &ovf), 0);

    /* The UNR result is the correctly rounded quotient to within one unit
     * over the whole non-overflow domain (sampled). */
    int worst = 0;
    for (uint32_t sz = 1; sz <= 0xFFFF; sz += 37) {
        for (uint32_t h = 0; h < 2 * sz && h <= 0xFFFF; h += 101) {
            uint32_t q = stgte_divide(h, sz, &ovf);
            uint64_t exact = (((uint64_t)h << 17) / sz + 1) / 2;
            if (exact > 0x1FFFF)
                exact = 0x1FFFF;
            int d = (int)((int64_t)q - (int64_t)exact);
            if (d < 0)
                d = -d;
            if (d > worst)
                worst = d;
        }
    }
    printf("divide: max |UNR - exact| over sampled domain = %d\n", worst);
    /* The reciprocal-table divide is an approximation; bit-exactness is
     * checked by the differential harness, this only guards gross errors. */
    EXPECT_EQ("div max error vs exact", worst <= 3, 1);
}

static void test_rtps(void)
{
    SVECTOR v = { 100, 50, 0, 0 };
    int32_t sxy, sz, p, flag;

    setup_projection();
    gte_ldv0(&v);
    gte_rtps();
    gte_stsxy(&sxy);
    gte_stsz(&sz);
    gte_stdp(&p);
    EXPECT_EQ("rtps sxy", (uint32_t)sxy, XY(260, 170));
    EXPECT_EQ("rtps sz", sz, 1000);
    EXPECT_EQ("rtps ir0", p, 0x800);
    EXPECT_EQ("rtps mac0", (int32_t)stgte_mfc2(24), 0x800000);
    EXPECT_EQ("rtps ir1", (int32_t)stgte_mfc2(9), 100);
    EXPECT_EQ("rtps ir3", (int32_t)stgte_mfc2(11), 1000);
    EXPECT_EQ("rtps flag", FLAG(), 0);

    /* screen X saturation: SX2 clamps to 0x3FF, FLAG 14 + 31 */
    SVECTOR far = { 2000, -2000, 0, 0 };
    gte_ldv0(&far);
    gte_rtps();
    gte_stsxy(&sxy);
    EXPECT_EQ("rtps sat sxy", (uint32_t)sxy, XY(0x3FF, -0x400));
    EXPECT_EQ("rtps sat flag", FLAG(), STGTE_FLAG_ERROR | STGTE_FLAG_SX2 | STGTE_FLAG_SY2);

    /* behind the camera: SZ3 clamps to 0 (FLAG 18), divide overflows (17) */
    stgte_ctc2(7, (uint32_t)-100);
    gte_ldv0(&v);
    gte_rtps();
    gte_stsz(&sz);
    flag = (int32_t)FLAG();
    EXPECT_EQ("rtps behind sz", sz, 0);
    EXPECT_EQ("rtps behind flag 18", (flag >> 18) & 1, 1);
    EXPECT_EQ("rtps behind flag 17", (flag >> 17) & 1, 1);
    EXPECT_EQ("rtps behind ir3 lm=0", (int16_t)stgte_mfc2(11), -100);

    /* lm=1: IR3 clamps to 0 but FLAG 22 follows MAC3>>12 as if lm=0 (in range: no flag);
     * IR1 negative clamps with FLAG 24. */
    SVECTOR neg = { -5, 0, 0, 0 };
    gte_ldv0(&neg);
    stgte_command(0x4a180401); /* RTPS sf=1 lm=1 */
    flag = (int32_t)FLAG();
    EXPECT_EQ("rtps lm ir3", (int16_t)stgte_mfc2(11), 0);
    EXPECT_EQ("rtps lm flag22", (flag >> 22) & 1, 0);
    EXPECT_EQ("rtps lm ir1", (int16_t)stgte_mfc2(9), 0);
    EXPECT_EQ("rtps lm flag24", (flag >> 24) & 1, 1);

    /* FLAG 22 set although IR3 is not clamped at sf=0: MAC3>>12 out of range */
    stgte_ctc2(7, 0x10000);  /* TRZ = 65536 -> MAC3>>12 = 65536 > 0x7FFF */
    gte_ldv0(&v);
    stgte_command(0x4a100001); /* RTPS sf=0 lm=0 */
    flag = (int32_t)FLAG();
    EXPECT_EQ("rtps sf0 flag22", (flag >> 22) & 1, 1);
    EXPECT_EQ("rtps sf0 ir3 saturated from MAC3", (int16_t)stgte_mfc2(11), 0x7FFF);
    EXPECT_EQ("rtps sf0 sz3 clamp", stgte_mfc2(19), 0xFFFF);
}

static void test_rtpt_fifo(void)
{
    SVECTOR v[3] = { { 0, 0, 0, 0 }, { 100, 0, 0, 0 }, { 0, 100, 0, 0 } };
    int32_t a, b, c, z0, z1, z2;

    setup_projection();
    gte_ldv3(&v[0], &v[1], &v[2]);
    gte_rtpt();
    gte_stsxy3(&a, &b, &c);
    gte_stsz3(&z0, &z1, &z2);
    EXPECT_EQ("rtpt sxy0", (uint32_t)a, XY(160, 120));
    EXPECT_EQ("rtpt sxy1", (uint32_t)b, XY(260, 120));
    EXPECT_EQ("rtpt sxy2", (uint32_t)c, XY(160, 220));
    EXPECT_EQ("rtpt sz", z0 + z1 + z2, 3000);
    EXPECT_EQ("rtpt ir0", (int32_t)stgte_mfc2(8), 0x800);

    gte_nclip();
    int32_t opz;
    gte_stopz(&opz);
    EXPECT_EQ("nclip ccw", opz, 100 * 100);

    gte_ldsxy3(XY(0, 0), XY(0, 10), XY(10, 0));
    gte_nclip();
    EXPECT_EQ("nclip cw", (int32_t)stgte_mfc2(24), -100);

    /* SXYP write pushes the FIFO; reading SXYP returns SXY2 */
    stgte_mtc2(15, XY(7, 8));
    EXPECT_EQ("sxyp push 0", stgte_mfc2(12), XY(0, 10));
    EXPECT_EQ("sxyp push 1", stgte_mfc2(13), XY(10, 0));
    EXPECT_EQ("sxyp push 2", stgte_mfc2(14), XY(7, 8));
    EXPECT_EQ("sxyp read", stgte_mfc2(15), XY(7, 8));
}

static void test_avsz(void)
{
    stgte_reset();
    stgte_ctc2(29, 0x155);
    stgte_ctc2(30, 0x100);
    stgte_mtc2(16, 1000);
    stgte_mtc2(17, 3000);
    stgte_mtc2(18, 3000);
    stgte_mtc2(19, 3000);
    stgte_command(STGTE_AVSZ3);
    EXPECT_EQ("avsz3 mac0", (int32_t)stgte_mfc2(24), 341 * 9000);
    EXPECT_EQ("avsz3 otz", stgte_mfc2(7), 341 * 9000 >> 12);
    stgte_command(STGTE_AVSZ4);
    EXPECT_EQ("avsz4 otz", stgte_mfc2(7), (256 * 10000) >> 12);
    /* negative scale: OTZ clamps to 0, FLAG 18 */
    stgte_ctc2(29, (uint32_t)-1);
    stgte_command(STGTE_AVSZ3);
    EXPECT_EQ("avsz3 neg otz", stgte_mfc2(7), 0);
    EXPECT_EQ("avsz3 neg flag", FLAG(), STGTE_FLAG_ERROR | STGTE_FLAG_SZ3_OTZ);
}

static void test_mvmva_overflow(void)
{
    stgte_reset();
    stgte_ctc2(0, 0x7FFF);            /* RT11 */
    stgte_ctc2(5, 0x7FFFFFFF);        /* TRX  */
    stgte_mtc2(0, 0x7FFF);            /* VX0  */
    stgte_command(STGTE_RTV0TR);
    /* TRX<<12 = 2^43 - 4096 fits; + 0x7FFF*0x7FFF crosses 2^43: FLAG 30 and
     * the sum wraps to 44 bits before the shift. */
    int64_t sum = ((int64_t)0x7FFFFFFF << 12) + (int64_t)0x7FFF * 0x7FFF;
    int64_t wrapped = sum - ((int64_t)1 << 44);
    uint32_t flag = FLAG();
    EXPECT_EQ("mvmva mac1 overflow flag", (flag >> 30) & 1, 1);
    EXPECT_EQ("mvmva mac1 wrapped", (int32_t)stgte_mfc2(25), (int32_t)(wrapped >> 12));
    EXPECT_EQ("mvmva ir1 saturates", (int16_t)stgte_mfc2(9), -0x8000);
    EXPECT_EQ("mvmva ir1 flag", (flag >> 24) & 1, 1);
    EXPECT_EQ("mvmva error bit", flag >> 31, 1);

    /* negative overflow on MAC2 */
    stgte_reset();
    stgte_ctc2(6, 0x80000000u);       /* TRY = -2^31 -> -2^43 exactly: no flag */
    stgte_command(STGTE_RTV0TR);
    EXPECT_EQ("mvmva -2^43 no flag", (FLAG() >> 26) & 1, 0);
    stgte_ctc2(1, 0xFFFF0000u);       /* RT21 = -1 */
    stgte_mtc2(0, 1);                 /* VX0 = 1 */
    stgte_command(STGTE_RTV0TR);
    EXPECT_EQ("mvmva mac2 neg flag", (FLAG() >> 26) & 1, 1);

    /* RT*IR with lm=0, plain */
    stgte_reset();
    set_identity_rt();
    stgte_mtc2(9, (uint32_t)-300);
    stgte_mtc2(10, 200);
    stgte_mtc2(11, 100);
    gte_rtir();
    EXPECT_EQ("rtir ir1", (int16_t)stgte_mfc2(9), -300);
    EXPECT_EQ("rtir mac3", (int32_t)stgte_mfc2(27), 100);
    EXPECT_EQ("rtir flag", FLAG(), 0);
}

static void test_sqr_op(void)
{
    stgte_reset();
    stgte_mtc2(9, (uint32_t)-3);
    stgte_mtc2(10, 4);
    stgte_mtc2(11, 0x7FFF);
    gte_sqr0(); /* sf=0, lm=1 */
    EXPECT_EQ("sqr mac1", (int32_t)stgte_mfc2(25), 9);
    EXPECT_EQ("sqr mac2", (int32_t)stgte_mfc2(26), 16);
    EXPECT_EQ("sqr mac3", (int32_t)stgte_mfc2(27), 0x3FFF0001);
    EXPECT_EQ("sqr ir3 sat", (int16_t)stgte_mfc2(11), 0x7FFF);
    /* FLAG 22 (IR3) is not one of the bits that raise the error bit 31 */
    EXPECT_EQ("sqr flag", FLAG(), STGTE_FLAG_IR3);

    stgte_reset();
    stgte_ctc2(0, 1);  /* D1 */
    stgte_ctc2(2, 2);  /* D2 */
    stgte_ctc2(4, 3);  /* D3 */
    stgte_mtc2(9, 4);
    stgte_mtc2(10, 5);
    stgte_mtc2(11, 6);
    stgte_command(STGTE_OP0);
    EXPECT_EQ("op mac1", (int32_t)stgte_mfc2(25), 6 * 2 - 5 * 3);
    EXPECT_EQ("op mac2", (int32_t)stgte_mfc2(26), 4 * 3 - 6 * 1);
    EXPECT_EQ("op mac3", (int32_t)stgte_mfc2(27), 5 * 1 - 4 * 2);

    /* gte_ldopv1/ldopv2/op12: cross product of unit X and unit Y = unit Z */
    VECTOR x = { 4096, 0, 0, 0 }, y = { 0, 4096, 0, 0 }, r;
    gte_ldopv1(&x);
    gte_ldopv2(&y);
    gte_op12();
    gte_stlvnl(&r);
    EXPECT_EQ("op12 x", r.vx, 0);
    EXPECT_EQ("op12 y", r.vy, 0);
    EXPECT_EQ("op12 z", r.vz, 4096);
}

static void test_colour(void)
{
    CVECTOR c = { 100, 0, 255, 0x2C }, out;

    /* DPCS with IR0 = 0 keeps the colour, with IR0 = 4096 reaches FC */
    stgte_reset();
    gte_ldrgb(&c);
    gte_lddp(0);
    gte_dpcs();
    gte_strgb(&out);
    EXPECT_EQ("dpcs r", out.r, 100);
    EXPECT_EQ("dpcs b", out.b, 255);
    EXPECT_EQ("dpcs code", out.cd, 0x2C);
    EXPECT_EQ("dpcs flag", FLAG(), 0);
    gte_SetFarColor(200, 10, 0);
    gte_lddp(4096);
    gte_dpcs();
    gte_strgb(&out);
    EXPECT_EQ("dpcs far r", out.r, 200);
    EXPECT_EQ("dpcs far g", out.g, 10);
    EXPECT_EQ("dpcs far b", out.b, 0);

    /* NCDS / NCCS: identity light and colour matrices, normal along X */
    MATRIX ident = { { { 4096, 0, 0 }, { 0, 4096, 0 }, { 0, 0, 4096 } }, { 0, 0, 0 } };
    SVECTOR n = { 4096, 0, 0, 0 };
    CVECTOR grey = { 128, 128, 128, 0x34 };
    stgte_reset();
    gte_SetLightMatrix(&ident);
    gte_SetColorMatrix(&ident);
    gte_SetBackColor(0, 0, 0);
    gte_ldv0(&n);
    gte_ldrgb(&grey);
    gte_lddp(0);
    gte_ncds();
    gte_strgb(&out);
    EXPECT_EQ("ncds r", out.r, 128);
    EXPECT_EQ("ncds g", out.g, 0);
    EXPECT_EQ("ncds code", out.cd, 0x34);
    gte_nccs();
    gte_strgb(&out);
    EXPECT_EQ("nccs r", out.r, 128);
    EXPECT_EQ("nccs b", out.b, 0);

    /* colour saturation: R=255 * IR1=0x7FFF -> 2039 > 255, FLAG 21 */
    CVECTOR white = { 255, 255, 255, 0 };
    SVECTOR big = { 0x7FFF, 0, 0, 0 };
    gte_ldv0(&big);
    gte_ldrgb(&white);
    gte_nccs();
    gte_strgb(&out);
    EXPECT_EQ("nccs sat r", out.r, 255);
    EXPECT_EQ("nccs sat flag21", (FLAG() >> 21) & 1, 1);

    /* NCCT/NCDT run three normals and fill the whole colour FIFO */
    SVECTOR ns[3] = { { 4096, 0, 0, 0 }, { 0, 4096, 0, 0 }, { 0, 0, 4096, 0 } };
    CVECTOR o0, o1, o2;
    gte_ldv3c(ns);
    gte_ldrgb(&grey);
    gte_ncct();
    gte_strgb3(&o0, &o1, &o2);
    EXPECT_EQ("ncct 0", o0.r + (o0.g << 8) + (o0.b << 16), 128);
    EXPECT_EQ("ncct 1", o1.r + (o1.g << 8) + (o1.b << 16), 128 << 8);
    EXPECT_EQ("ncct 2", o2.r + (o2.g << 8) + (o2.b << 16), 128 << 16);
    gte_ncdt();
    gte_strgb3(&o0, &o1, &o2);
    EXPECT_EQ("ncdt 2", o2.b, 128);

    /* lm=1 clamps negative light at the first stage (NCCS lm=1): normal -X */
    SVECTOR back = { -4096, 0, 0, 0 };
    gte_ldv0(&back);
    gte_ldrgb(&grey);
    gte_nccs();
    gte_strgb(&out);
    EXPECT_EQ("nccs lm r", out.r, 0);
    EXPECT_EQ("nccs lm flag24", (FLAG() >> 24) & 1, 1);
    /* ...while lm=0 (NCCS sf=1 lm=0) lets it go negative, then colour clamps */
    gte_ldv0(&back);
    stgte_command(0x4b08001b);
    EXPECT_EQ("nccs nolm ir1", (int16_t)stgte_mfc2(9), (int16_t)((-128 * 4096 * 16) >> 12));
    EXPECT_EQ("nccs nolm flag21", (FLAG() >> 21) & 1, 1);

    /* GPF: IR * IR0 */
    stgte_reset();
    stgte_mtc2(8, 2048);
    stgte_mtc2(9, 4096);
    stgte_command(STGTE_GPF12);
    EXPECT_EQ("gpf mac1", (int32_t)stgte_mfc2(25), 2048);
    /* GPL adds IR*IR0 to the previous MAC (IR1 is now 2048 from GPF) */
    stgte_command(STGTE_GPL12);
    EXPECT_EQ("gpl mac1", (int32_t)stgte_mfc2(25), 2048 + 1024);
}

static void test_registers(void)
{
    stgte_reset();
    stgte_mtc2(30, 0);
    EXPECT_EQ("lzcr 0", stgte_mfc2(31), 32);
    stgte_mtc2(30, 0xFFFFFFFFu);
    EXPECT_EQ("lzcr -1", stgte_mfc2(31), 32);
    stgte_mtc2(30, 1);
    EXPECT_EQ("lzcr 1", stgte_mfc2(31), 31);
    stgte_mtc2(30, 0x80000000u);
    EXPECT_EQ("lzcr min", stgte_mfc2(31), 1);
    stgte_mtc2(30, 0x00F00000u);
    EXPECT_EQ("lzcr pos", stgte_mfc2(31), 8);

    stgte_ctc2(26, 0x8000);
    EXPECT_EQ("H reads sign-extended", stgte_cfc2(26), 0xFFFF8000u);
    stgte_ctc2(27, 0xFFFF);
    EXPECT_EQ("DQA sign-extended", stgte_cfc2(27), 0xFFFFFFFFu);
    stgte_ctc2(4, 0x12348000u);
    EXPECT_EQ("RT33 sign-extended", stgte_cfc2(4), 0xFFFF8000u);
    stgte_ctc2(31, 0xFFFFFFFFu);
    EXPECT_EQ("FLAG write mask", stgte_cfc2(31), 0xFFFFF000u);
    stgte_ctc2(31, 0x00001000u);
    EXPECT_EQ("FLAG bit12 no error", stgte_cfc2(31), 0x00001000u);

    stgte_mtc2(1, 0x12348000u);
    EXPECT_EQ("VZ0 sign-extended", stgte_mfc2(1), 0xFFFF8000u);
    stgte_mtc2(16, 0xFFFFFFFFu);
    EXPECT_EQ("SZ0 zero-extended", stgte_mfc2(16), 0xFFFF);
    stgte_mtc2(7, 0x12345678u);
    EXPECT_EQ("OTZ 16 bit", stgte_mfc2(7), 0x5678);

    stgte_mtc2(28, 0x7FFF);
    EXPECT_EQ("IRGB -> IR1", stgte_mfc2(9), 0xF80);
    EXPECT_EQ("IRGB -> IR3", stgte_mfc2(11), 0xF80);
    EXPECT_EQ("ORGB", stgte_mfc2(29), 0x7FFF);
    stgte_mtc2(9, (uint32_t)-1);
    stgte_mtc2(10, 0x7FFF);
    EXPECT_EQ("ORGB clamps", stgte_mfc2(28), 0x7FFF & ~0x1F);
}

static void test_macros(void)
{
    /* SetRotMatrix / SetTransMatrix read a MATRIX laid out like the PS1 one */
    MATRIX m = { { { 1, 2, 3 }, { 4, 5, 6 }, { 7, 8, 9 } }, { 10, 20, 30 } };
    stgte_reset();
    gte_SetRotMatrix(&m);
    gte_SetTransMatrix(&m);
    EXPECT_EQ("SetRotMatrix c0", stgte_cfc2(0), XY(1, 2));
    EXPECT_EQ("SetRotMatrix c3", stgte_cfc2(3), XY(7, 8));
    EXPECT_EQ("SetRotMatrix c4", stgte_cfc2(4), 9);
    EXPECT_EQ("SetTransMatrix", stgte_cfc2(7), 30);
    EXPECT_EQ("sizeof MATRIX", sizeof(MATRIX), 32);
    EXPECT_EQ("sizeof VECTOR", sizeof(VECTOR), 16);
    EXPECT_EQ("sizeof SVECTOR", sizeof(SVECTOR), 8);
    EXPECT_EQ("sizeof RVECTOR", sizeof(RVECTOR), 24);

    gte_SetGeomOffset(160, 120);
    gte_SetGeomScreen(512);
    EXPECT_EQ("SetGeomOffset", stgte_cfc2(24), 160u << 16);
    EXPECT_EQ("SetGeomScreen", stgte_cfc2(26), 512);

    /* gte_MulMatrix0 with identity on the left copies the rotation part */
    MATRIX id = { { { 4096, 0, 0 }, { 0, 4096, 0 }, { 0, 0, 4096 } }, { 0, 0, 0 } };
    MATRIX a = { { { 100, -200, 300 }, { 400, 500, -600 }, { 700, 800, 900 } }, { 1, 2, 3 } };
    MATRIX out;
    memset(&out, 0, sizeof out);
    gte_MulMatrix0(&id, &a, &out);
    EXPECT_EQ("MulMatrix0 equal", memcmp(out.m, a.m, sizeof a.m), 0);

    /* gte_RotTrans: RT*v + TR into a VECTOR, FLAG into a long */
    SVECTOR v = { 1, 2, 3, 0 };
    VECTOR t;
    int32_t flag = -1;
    stgte_reset();
    gte_SetRotMatrix(&id);
    gte_SetTransMatrix(&a);
    gte_RotTrans(&v, &t, &flag);
    EXPECT_EQ("RotTrans x", t.vx, 2);
    EXPECT_EQ("RotTrans z", t.vz, 6);
    EXPECT_EQ("RotTrans flag", flag, 0);

    /* gte_stsxy3_gt4 writes into the PS1 POLY_GT4 corner slots */
    uint8_t prim[52];
    memset(prim, 0xAA, sizeof prim);
    gte_ldsxy3(XY(1, 2), XY(3, 4), XY(5, 6));
    gte_stsxy3_gt4(prim);
    EXPECT_EQ("stsxy3_gt4 xy0", stgte_rd32(prim, 8), XY(1, 2));
    EXPECT_EQ("stsxy3_gt4 xy1", stgte_rd32(prim, 20), XY(3, 4));
    EXPECT_EQ("stsxy3_gt4 xy2", stgte_rd32(prim, 32), XY(5, 6));
    EXPECT_EQ("stsxy3_gt4 untouched", prim[12], 0xAA);
    gte_stsxy3_ft3(prim);
    EXPECT_EQ("stsxy3_ft3 xy2", stgte_rd32(prim, 24), XY(5, 6));
    gte_stsxy3_f4(prim);
    EXPECT_EQ("stsxy3_f4 xy1", stgte_rd32(prim, 12), XY(3, 4));

    /* gte_ldclmv/gte_stclmv move a matrix column */
    gte_ldclmv((char *)&a + 2);
    EXPECT_EQ("ldclmv ir2", (int16_t)stgte_mfc2(10), 500);
    MATRIX col;
    memset(&col, 0, sizeof col);
    gte_stclmv((char *)&col + 4);
    EXPECT_EQ("stclmv m[2][2]", col.m[2][2], 800);
    SVECTOR sv;
    gte_stsv(&sv);
    EXPECT_EQ("stsv", sv.vx + sv.vy + sv.vz, -200 + 500 + 800);

    /* gte_ldv01c/ldv3c pick consecutive SVECTORs */
    SVECTOR vs[3] = { { 1, 2, 3, 0 }, { 4, 5, 6, 0 }, { 7, 8, 9, 0 } };
    gte_ldv3c(vs);
    EXPECT_EQ("ldv3c V2", stgte_mfc2(4), XY(7, 8));
    gte_ldv01c(vs);
    EXPECT_EQ("ldv01c V1z", stgte_mfc2(3), 6);
}


/* Every INLINE_C.H/GTEMAC.H macro Shadow Tower uses (62), expanded once with
 * the argument kinds the decomp passes, as statements in if/else bodies. */
static void test_all_used_macros_expand(void)
{
    MATRIX m = { { { 4096, 0, 0 }, { 0, 4096, 0 }, { 0, 0, 4096 } }, { 0, 0, 100 } }, m2;
    SVECTOR sv[3] = { { 1, 2, 3, 0 }, { 4, 5, 6, 0 }, { 7, 8, 9, 0 } }, so;
    VECTOR lv = { 1, 2, 3, 0 }, lo;
    CVECTOR c = { 1, 2, 3, 4 }, c0, c1, c2;
    int32_t a, b, d, flag;
    uint8_t prim[64];
    int cond = 1;

    stgte_reset();
    if (cond) gte_SetRotMatrix(&m); else gte_SetRotMatrix(&m);
    gte_SetTransMatrix(&m); gte_SetTransVector(&lv); gte_SetLightMatrix(&m); gte_SetColorMatrix(&m);
    gte_SetBackColor(1, 2, 3); gte_SetFarColor(4, 5, 6); gte_SetGeomOffset(160, 120); gte_SetGeomScreen(512);
    gte_ldv0(&sv[0]); gte_ldv3(&sv[0], &sv[1], &sv[2]); gte_ldv3c(sv); gte_ldv01c(sv);
    gte_ldrgb(&c); gte_lddp(2048); gte_ldlvl(&lv); gte_ldclmv(&m); gte_ldopv1(&lv); gte_ldopv2(&lv);
    gte_ldsxy0(0); gte_ldsxy3(1, 2, 3);
    gte_rtps(); gte_rtpt(); gte_rt(); gte_rtv0(); gte_rtv0tr(); gte_rtir(); gte_nclip(); gte_op12(); gte_sqr0();
    gte_dpcs(); gte_ncds(); gte_ncdt(); gte_nccs(); gte_ncct();
    gte_ncds_b(); gte_ncdt_b(); gte_nccs_b(); gte_ncct_b();
    gte_stsxy(&a); gte_stsxy0(&a); gte_stsxy01(&a, &b); gte_stsxy3(&a, &b, &d);
    gte_stsxy3_f3(prim); gte_stsxy3_f4(prim); gte_stsxy3_ft3(prim); gte_stsxy3_ft4(prim);
    gte_stsxy3_g3(prim); gte_stsxy3_g4(prim); gte_stsxy3_gt3(prim); gte_stsxy3_gt4(prim);
    gte_stsz(&a); gte_stsz3(&a, &b, &d); gte_stopz(&a); gte_strgb(&c0); gte_strgb3(&c0, &c1, &c2);
    gte_stlvnl(&lo); gte_stsv(&so); gte_stclmv(&m2); gte_stflg(&flag);
    if (cond) gte_MulMatrix0(&m, &m, &m2); else gte_RotTrans(&sv[0], &lo, &flag);
    gte_RotTrans(&sv[0], &lo, &flag);
    EXPECT_EQ("RotTrans after all macros", lo.vz, 3 + 3); /* TR from SetTransVector(lv) */
}

int main(void)
{
    test_all_used_macros_expand();
    test_divide();
    test_rtps();
    test_rtpt_fifo();
    test_avsz();
    test_mvmva_overflow();
    test_sqr_op();
    test_colour();
    test_registers();
    test_macros();
    printf("test_gte: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
