/*
 * test_mdec.c - unit tests for port/mdec. Plain C, exits 0 when all pass,
 * prints each failure. Expected values are derived by hand from psx-spx
 * (the derivations are in the comments) or from independent references
 * written here (double-precision IDCT, a string-table VLC encoder).
 */
#include "mdec.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_fail = 0;
static int g_checks = 0;

#define CHECK(cond, ...)                                                   \
    do {                                                                   \
        g_checks++;                                                        \
        if (!(cond)) {                                                     \
            g_fail++;                                                      \
            printf("FAIL %s:%d: ", __FILE__, __LINE__);                    \
            printf(__VA_ARGS__);                                           \
            printf("\n");                                                  \
        }                                                                  \
    } while (0)

/* ------------------------------------------------------------------ */
/* Tables                                                              */
/* ------------------------------------------------------------------ */

/* psx-spx set_scale_table listing, typed in as unsigned hex. */
static const unsigned short spx_scale[64] = {
    0x5A82, 0x5A82, 0x5A82, 0x5A82, 0x5A82, 0x5A82, 0x5A82, 0x5A82,
    0x7D8A, 0x6A6D, 0x471C, 0x18F8, 0xE707, 0xB8E3, 0x9592, 0x8275,
    0x7641, 0x30FB, 0xCF04, 0x89BE, 0x89BE, 0xCF04, 0x30FB, 0x7641,
    0x6A6D, 0xE707, 0x8275, 0xB8E3, 0x471C, 0x7D8A, 0x18F8, 0x9592,
    0x5A82, 0xA57D, 0xA57D, 0x5A82, 0x5A82, 0xA57D, 0xA57D, 0x5A82,
    0x471C, 0x8275, 0x18F8, 0x6A6D, 0x9592, 0xE707, 0x7D8A, 0xB8E3,
    0x30FB, 0x89BE, 0x7641, 0xCF04, 0xCF04, 0x7641, 0x89BE, 0x30FB,
    0x18F8, 0xB8E3, 0x6A6D, 0x8275, 0x7D8A, 0x9592, 0x471C, 0xE707,
};

/* MPEG-1 default intra quantiser matrix, raster order (ISO 11172-2). */
static const unsigned char mpeg1_intra[64] = {
    8,  16, 19, 22, 26, 27, 29, 34,
    16, 16, 22, 24, 27, 29, 34, 37,
    19, 22, 26, 27, 29, 34, 34, 38,
    22, 22, 26, 27, 29, 34, 37, 40,
    22, 26, 27, 29, 32, 35, 40, 48,
    26, 27, 29, 32, 35, 40, 48, 58,
    26, 27, 29, 34, 38, 46, 56, 69,
    27, 29, 35, 38, 46, 56, 69, 83,
};

static void test_tables(void)
{
    int i;
    MdecState s;

    /* Scale table equals psx-spx's listing. */
    for (i = 0; i < 64; i++)
        CHECK((unsigned short)mdec_default_scale[i] == spx_scale[i], "scale[%d] = %04X, psx-spx %04X", i,
              (unsigned short)mdec_default_scale[i], spx_scale[i]);

    /* And with psx-spx's description: s_k = scalefactor[k]*sqrt(2)*4000h, where
       scalefactor[0]=1 and scalefactor[k]=cos(k*pi/16)*sqrt(2), signs from the
       cosine of the basis. Within 1 of the rounded value. */
    {
        const double pi = acos(-1.0);
        int z, x;
        for (z = 0; z < 8; z++)
            for (x = 0; x < 8; x++) {
                double c = (z == 0 ? 1.0 / sqrt(2.0) : 1.0) * cos((2 * x + 1) * z * pi / 16.0);
                double want = c * 2.0 * 16384.0;
                CHECK(fabs(mdec_default_scale[z * 8 + x] - want) <= 1.0, "scale[%d][%d] = %d, basis %.2f", z, x,
                      mdec_default_scale[z * 8 + x], want);
            }
    }

    /* Quant table: psx-spx "02h,10h,10h,13h,..,53h". */
    CHECK(mdec_default_quant[0] == 0x02 && mdec_default_quant[1] == 0x10 && mdec_default_quant[2] == 0x10 &&
              mdec_default_quant[3] == 0x13 && mdec_default_quant[63] == 0x53,
          "quant endpoints differ from psx-spx");
    /* Full table = MPEG-1 intra matrix through the zigzag, DC = 2. */
    for (i = 0; i < 64; i++) {
        int want = i == 0 ? 2 : mpeg1_intra[i];
        CHECK(mdec_default_quant[mdec_zigzag[i]] == want, "quant at raster %d = %d, want %d", i,
              mdec_default_quant[mdec_zigzag[i]], want);
    }
    for (i = 0; i < 64; i++)
        CHECK(mdec_zagzig[mdec_zigzag[i]] == i, "zagzig not inverse at %d", i);

    mdec_init(&s);
    mdec_load_default_tables(&s);
    CHECK(memcmp(s.qt_luma, mdec_default_quant, 64) == 0 && memcmp(s.qt_chroma, mdec_default_quant, 64) == 0,
          "default tables not loaded");
    CHECK(memcmp(s.scale, mdec_default_scale, sizeof(s.scale)) == 0, "default scale not loaded");

    /* MDEC(2)/(3) through mdec_begin: bytes / halfwords little-endian in words. */
    {
        unsigned int cmd[33];
        MdecState t;
        mdec_init(&t);
        cmd[0] = 0x40000001u;
        for (i = 0; i < 32; i++) {
            int b;
            cmd[1 + i] = 0;
            for (b = 0; b < 4; b++)
                cmd[1 + i] |= (unsigned int)((i * 4 + b + 1) & 0xFF) << (8 * b);
        }
        mdec_begin(&t, cmd);
        for (i = 0; i < 64; i++) {
            CHECK(t.qt_luma[i] == i + 1, "MDEC(2) luma[%d] = %d", i, t.qt_luma[i]);
            CHECK(t.qt_chroma[i] == i + 65, "MDEC(2) chroma[%d] = %d", i, t.qt_chroma[i]);
        }
        cmd[0] = 0x60000000u;
        for (i = 0; i < 32; i++)
            cmd[1 + i] = spx_scale[2 * i] | ((unsigned int)spx_scale[2 * i + 1] << 16);
        mdec_begin(&t, cmd);
        CHECK(memcmp(t.scale, mdec_default_scale, sizeof(t.scale)) == 0, "MDEC(3) scale mismatch");
    }
}

/* ------------------------------------------------------------------ */
/* IDCT                                                                */
/* ------------------------------------------------------------------ */

/* Orthonormal 8x8 IDCT in double precision; F raster, row = vertical freq. */
static void ref_idct(const double *F, double *f)
{
    const double pi = acos(-1.0);
    int x, y, u, v;
    for (y = 0; y < 8; y++)
        for (x = 0; x < 8; x++) {
            double sum = 0;
            for (v = 0; v < 8; v++)
                for (u = 0; u < 8; u++) {
                    double cu = u ? 1.0 : 1.0 / sqrt(2.0), cv = v ? 1.0 : 1.0 / sqrt(2.0);
                    sum += cu * cv * F[v * 8 + u] * cos((2 * x + 1) * u * pi / 16) * cos((2 * y + 1) * v * pi / 16);
                }
            f[y * 8 + x] = sum / 4.0;
        }
}

/* psx-spx real_idct_core for a DC-only block, by hand: each pass
   floor((v*(5A82h>>3) + 0FFFh) / 2000h), 5A82h>>3 = 2896. */
static int dc_flat(int d)
{
    int p1 = (int)floor((d * 2896.0 + 4095.0) / 8192.0);
    return (int)floor((p1 * 2896.0 + 4095.0) / 8192.0);
}

static void test_idct(void)
{
    static const int dcs[] = {0, 1, 7, 8, 200, -200, 1023, -1024, 513, -77};
    static const int hand[][2] = {{200, 25}, {-200, -25}, {1023, 128}, {-1024, -128}};
    static const int amps[] = {1023, -1024, 300, -300, 37, -37, 1, -1};
    int blk[64];
    unsigned i;
    int j, pos, a, off1 = 0, total = 0, worst = 0;

    /* Hand-computed: 200 -> p1 = floor(583295/8192) = 71 -> floor(209711/8192) = 25;
       1023 -> 362 -> 128; -1024 -> -362 -> -128. */
    for (i = 0; i < sizeof(hand) / sizeof(hand[0]); i++)
        CHECK(dc_flat(hand[i][0]) == hand[i][1], "hand DC %d", hand[i][0]);

    for (i = 0; i < sizeof(dcs) / sizeof(dcs[0]); i++) {
        memset(blk, 0, sizeof(blk));
        blk[0] = dcs[i];
        mdec_idct(mdec_default_scale, blk);
        for (j = 0; j < 64; j++)
            CHECK(blk[j] == dc_flat(dcs[i]), "DC %d: sample %d = %d, want %d", dcs[i], j, blk[j], dc_flat(dcs[i]));
        /* and that is the true DC/8 within 1 */
        CHECK(abs(blk[0] * 8 - dcs[i]) <= 8, "DC %d -> %d not ~DC/8", dcs[i], blk[0]);
    }

    /* Single-coefficient blocks against the double reference. */
    for (pos = 0; pos < 64; pos++)
        for (a = 0; a < (int)(sizeof(amps) / sizeof(amps[0])); a++) {
            double F[64], f[64];
            memset(F, 0, sizeof(F));
            memset(blk, 0, sizeof(blk));
            F[pos] = amps[a];
            blk[pos] = amps[a];
            ref_idct(F, f);
            mdec_idct(mdec_default_scale, blk);
            for (j = 0; j < 64; j++) {
                int r = (int)floor(f[j] + 0.5), d = abs(blk[j] - r);
                total++;
                if (d == 1)
                    off1++;
                if (d > worst)
                    worst = d;
                CHECK(d <= 1, "coef %d amp %d sample %d: %d, ref %.3f", pos, amps[a], j, blk[j], f[j]);
            }
        }
    printf("idct: %d single-coefficient samples, %d differ from round(ref) by exactly 1, worst %d\n", total, off1,
           worst);

    /* A mixed block too (DC + two ACs + a corner). */
    {
        double F[64], f[64];
        memset(F, 0, sizeof(F));
        memset(blk, 0, sizeof(blk));
        blk[0] = 400; blk[1] = -150; blk[9] = 90; blk[63] = 60;
        for (j = 0; j < 64; j++) F[j] = blk[j];
        ref_idct(F, f);
        mdec_idct(mdec_default_scale, blk);
        for (j = 0; j < 64; j++)
            CHECK(fabs(blk[j] - f[j]) <= 1.5, "mixed sample %d: %d ref %.3f", j, blk[j], f[j]);
    }
}

/* ------------------------------------------------------------------ */
/* YUV -> RGB                                                           */
/* ------------------------------------------------------------------ */

static void test_yuv(void)
{
    /* (Y,Cb,Cr) -> by hand from psx-spx yuv_to_rgb:
       R = Y + 1.402 Cr, G = Y - 0.3437 Cb - 0.7143 Cr, B = Y + 1.772 Cb,
       each chroma term rounded, sum clamped to -128..127, unsigned: +128.
       15-bit: upper 5 bits of each output byte.

       a) (0,0,0): 0,0,0. unsigned 80h,80h,80h; 15-bit unsigned 16,16,16 = 4210h.
       b) (10,-30,20): R = 10+round(28.04)=38, G = 10+round(10.311-14.286)=6,
          B = 10+round(-53.16)=-43. signed bytes 26h,06h,D5h; unsigned A6h,86h,55h.
          15-bit unsigned: 20,16,10 = 2A14h; signed: 4,0,26 = 6804h.
       c) (120,0,50): R = 120+70.1 -> 127, G = 120+round(-35.715) = 84, B = 120.
          signed 7Fh,54h,78h; unsigned FFh,D4h,F8h.
       d) (-120,-60,0): R = -120, G = -120+round(20.622) = -99, B = -120-106.32 -> -128.
          signed 88h,9Dh,80h; unsigned 08h,1Dh,00h. */
    CHECK(mdec_yuv_to_rgb24(0, 0, 0, 1) == 0x000000u, "a signed");
    CHECK(mdec_yuv_to_rgb24(0, 0, 0, 0) == 0x808080u, "a unsigned");
    CHECK(mdec_rgb24_to_15(mdec_yuv_to_rgb24(0, 0, 0, 0), 0) == 0x4210, "a 15");
    CHECK(mdec_yuv_to_rgb24(10, -30, 20, 1) == 0xD50626u, "b signed: %06X", mdec_yuv_to_rgb24(10, -30, 20, 1));
    CHECK(mdec_yuv_to_rgb24(10, -30, 20, 0) == 0x5586A6u, "b unsigned: %06X", mdec_yuv_to_rgb24(10, -30, 20, 0));
    CHECK(mdec_rgb24_to_15(mdec_yuv_to_rgb24(10, -30, 20, 0), 0) == 0x2A14, "b 15u");
    CHECK(mdec_rgb24_to_15(mdec_yuv_to_rgb24(10, -30, 20, 0), 1) == 0xAA14, "b 15u stp");
    CHECK(mdec_rgb24_to_15(mdec_yuv_to_rgb24(10, -30, 20, 1), 0) == 0x6804, "b 15s");
    CHECK(mdec_yuv_to_rgb24(120, 0, 50, 1) == 0x78547Fu, "c signed: %06X", mdec_yuv_to_rgb24(120, 0, 50, 1));
    CHECK(mdec_yuv_to_rgb24(120, 0, 50, 0) == 0xF8D4FFu, "c unsigned: %06X", mdec_yuv_to_rgb24(120, 0, 50, 0));
    CHECK(mdec_yuv_to_rgb24(-120, -60, 0, 1) == 0x809D88u, "d signed: %06X", mdec_yuv_to_rgb24(-120, -60, 0, 1));
    CHECK(mdec_yuv_to_rgb24(-120, -60, 0, 0) == 0x001D08u, "d unsigned: %06X", mdec_yuv_to_rgb24(-120, -60, 0, 0));

    /* Sweep against the float formula: equal except within 0.005 of a .5 tie,
       where the 16.16 constants may round the other way (skipped, counted). */
    {
        int y, cb, cr, bad = 0, ties = 0;
        for (y = -140; y <= 140; y += 7)
            for (cb = -300; cb <= 300; cb += 11)
                for (cr = -300; cr <= 300; cr += 13) {
                    double tr = 1.402 * cr, tg = -0.3437 * cb - 0.7143 * cr, tb = 1.772 * cb;
                    double r = y + floor(tr + 0.5), g = y + floor(tg + 0.5), b = y + floor(tb + 0.5);
                    int ri = r < -128 ? -128 : r > 127 ? 127 : (int)r;
                    int gi = g < -128 ? -128 : g > 127 ? 127 : (int)g;
                    int bi = b < -128 ? -128 : b > 127 ? 127 : (int)b;
                    unsigned int want = ((unsigned)ri & 255u) | (((unsigned)gi & 255u) << 8) | (((unsigned)bi & 255u) << 16);
                    if (fabs(fabs(tr - floor(tr)) - 0.5) < 0.005 || fabs(fabs(tg - floor(tg)) - 0.5) < 0.005 ||
                        fabs(fabs(tb - floor(tb)) - 0.5) < 0.005) {
                        ties++;
                        continue;
                    }
                    if (mdec_yuv_to_rgb24(y, cb, cr, 1) != want)
                        bad++;
                }
        CHECK(bad == 0, "%d yuv sweep mismatches against the float formula", bad);
        printf("yuv: float-formula sweep equal except %d near-tie inputs skipped\n", ties);
    }

    /* y_to_mono: 9-bit wrap then clamp (psx-spx). 300 = 12Ch -> -212 -> -128;
       -300 & 1FFh = D4h = 212 -> 127; 200 -> 127; -5 -> FBh / 7Bh. */
    CHECK(mdec_y_to_mono(300, 1) == 0x80, "mono 300");
    CHECK(mdec_y_to_mono(-300, 1) == 0x7F, "mono -300");
    CHECK(mdec_y_to_mono(200, 1) == 0x7F, "mono 200");
    CHECK(mdec_y_to_mono(-5, 1) == 0xFB, "mono -5 signed");
    CHECK(mdec_y_to_mono(-5, 0) == 0x7B, "mono -5 unsigned");
}

/* ------------------------------------------------------------------ */
/* Run-level decoding                                                  */
/* ------------------------------------------------------------------ */

static unsigned int pack_hws(unsigned int *words, const unsigned short *hw, int n)
{
    int i;
    for (i = 0; i < (n + 1) / 2; i++)
        words[i] = hw[2 * i] | ((unsigned int)(2 * i + 1 < n ? hw[2 * i + 1] : 0xFE00) << 16);
    return (unsigned int)((n + 1) / 2);
}

/* Build the expected 16x16 macroblock from raster coefficient blocks. */
static void expect_mb(const MdecState *s, int cr[64], int cb[64], int y[4][64], int is_signed, unsigned int px[256])
{
    int b, xx, yy, x, yv;
    mdec_idct(s->scale, cr);
    mdec_idct(s->scale, cb);
    for (b = 0; b < 4; b++) {
        mdec_idct(s->scale, y[b]);
        xx = (b & 1) * 8;
        yy = (b >> 1) * 8;
        for (yv = 0; yv < 8; yv++)
            for (x = 0; x < 8; x++) {
                int c = (x + xx) / 2 + (yv + yy) / 2 * 8;
                px[(x + xx) + (yv + yy) * 16] = mdec_yuv_to_rgb24(y[b][x + yv * 8], cb[c], cr[c], is_signed);
            }
    }
}

static void test_runlevel(void)
{
    /* Hand-made stream, see the dequantised values below. */
    static const unsigned short hw[] = {
        0xFE00, 0xFE00,         /* padding before the macroblock: skipped */
        0x080A, 0x0003, 0x0BFB, 0xFE00, /* Cr: q=2 DC=10; k=1 lvl 3; run 2 -> k=4 lvl -5 */
        0xFE00,                 /* padding after EOB: skipped */
        0x0007, 0x0406, 0xFE00, /* Cb: q=0 DC=7; run 1 -> k=2 lvl 6 (no zigzag) */
        0x07CE, 0x0001, 0xFE00, /* Y1: q=1 DC=-50; k=1 lvl 1 */
        0xFDFF, 0x01FF, 0x0200, 0xFE00, /* Y2: q=63 DC=511; k=1 lvl 511; k=2 lvl -512 (saturate) */
        0x13FD, 0x03FF, 0xF401, /* Y3: q=4 DC=-3; k=1 lvl -1; run 61 -> k=63 lvl 1: block full, no EOB */
        0xFE00,                 /* ...so this one is padding */
        0x0400, 0xFE00,         /* Y4: q=1 DC=0 */
        0xFE00,                 /* trailing padding */
    };
    unsigned int cmd[1 + 32];
    unsigned char qtc[64];
    unsigned int got[192], want_px[256];
    int cr[64], cb[64], y[4][64];
    int i, n;
    MdecState s;

    mdec_init(&s);
    for (i = 0; i < 64; i++)
        qtc[i] = (unsigned char)(i == 0 ? 2 : mdec_default_quant[i] + 1);
    mdec_set_quant(&s, mdec_default_quant, qtc);
    mdec_set_scale(&s, mdec_default_scale);

    n = (int)(sizeof(hw) / sizeof(hw[0]));
    cmd[0] = 0x30000000u | (2u << 27) | pack_hws(cmd + 1, hw, n); /* 24-bit unsigned */

    /* Dequantised coefficients (raster), by hand:
       Cr: DC 10*qtc[0]=20; k=1: (3*17*2+4)>>3 = 13 at raster 1;
           k=4: floor((-5*17*2+4)/8) = floor(-20.75) = -21 at raster zagzig[4]=9.
       Cb: q=0: every value is level*2, stored at blk[k]: DC 14, blk[2] = 12.
       Y1: DC -50*2 = -100; k=1: (1*16*1+4)>>3 = 2.
       Y2: DC 511*2 = 1022; k=1: 511*16*63 -> saturates to 3FFh at raster 1;
           k=2: -512*16*63 -> -400h at raster zagzig[2]=8.
       Y3: DC -6; k=1: floor((-1*16*4+4)/8) = floor(-7.5) = -8; k=63: (83*4+4)>>3 = 42.
       Y4: all zero. */
    memset(cr, 0, sizeof(cr)); memset(cb, 0, sizeof(cb)); memset(y, 0, sizeof(y));
    cr[0] = 20; cr[1] = 13; cr[9] = -21;
    cb[0] = 14; cb[2] = 12;
    y[0][0] = -100; y[0][1] = 2;
    y[1][0] = 1022; y[1][1] = 1023; y[1][8] = -1024;
    y[2][0] = -6; y[2][1] = -8; y[2][63] = 42;
    expect_mb(&s, cr, cb, y, 0, want_px);

    mdec_begin(&s, cmd);
    CHECK(!mdec_done(&s), "done before reading");
    n = (int)mdec_read(&s, got, 192);
    CHECK(n == 192, "24-bit macroblock gave %d words", n);
    for (i = 0; i < 768; i++) {
        unsigned int gb = (got[i / 4] >> (8 * (i % 4))) & 0xFFu;
        unsigned int wb = (want_px[i / 3] >> (8 * (i % 3))) & 0xFFu;
        CHECK(gb == wb, "24-bit byte %d: %02X want %02X", i, gb, wb);
        if (gb != wb) break;
    }
    CHECK(mdec_read(&s, got, 192) == 0, "data after the only macroblock");
    CHECK(mdec_done(&s) && s.mb_count == 1, "done/mb_count");

    /* Same stream, 15-bit with STP. */
    cmd[0] = (cmd[0] & ~(3u << 27)) | (3u << 27) | (1u << 25);
    mdec_begin(&s, cmd);
    n = (int)mdec_read(&s, got, 192);
    CHECK(n == 128, "15-bit macroblock gave %d words", n);
    for (i = 0; i < 256; i++) {
        unsigned int g = (got[i / 2] >> (16 * (i & 1))) & 0xFFFFu;
        CHECK(g == mdec_rgb24_to_15(want_px[i], 1), "15-bit px %d: %04X want %04X", i, g,
              mdec_rgb24_to_15(want_px[i], 1));
        if (g != mdec_rgb24_to_15(want_px[i], 1)) break;
    }

    /* Signed 24-bit: every byte is the unsigned one xor 80h. */
    {
        unsigned int uns[192];
        cmd[0] = (cmd[0] & ~(3u << 27) & ~(1u << 25)) | (2u << 27);
        mdec_begin(&s, cmd);
        mdec_read(&s, uns, 192);
        cmd[0] |= 1u << 26;
        mdec_begin(&s, cmd);
        mdec_read(&s, got, 192);
        for (i = 0; i < 192; i++)
            CHECK((got[i] ^ 0x80808080u) == uns[i], "signed word %d", i);
    }

    /* Monochrome 8-bit: Y1 of the stream alone is a 1-block macroblock. */
    {
        static const unsigned short mono[] = {0x07CE, 0x0001, 0xFE00, 0x0000 | 0x0064, 0xFE00, 0xFE00};
        int blk[64];
        unsigned int w[1 + 3];
        w[0] = 0x20000000u | (1u << 27) | pack_hws(w + 1, mono, 6); /* 8-bit unsigned */
        mdec_begin(&s, w);
        n = (int)mdec_read(&s, got, 64);
        CHECK(n == 32, "mono gave %d words, want 2 blocks x 16", n);
        memset(blk, 0, sizeof(blk));
        blk[0] = -100; blk[1] = 2;
        mdec_idct(s.scale, blk);
        for (i = 0; i < 64; i++)
            CHECK(((got[i / 4] >> (8 * (i % 4))) & 0xFFu) == mdec_y_to_mono(blk[i], 0), "mono px %d", i);
        /* second block: q=0, DC 100*2 = 200 -> flat dc_flat(200) = 25 -> 25^80h */
        for (i = 0; i < 64; i++)
            CHECK(((got[16 + i / 4] >> (8 * (i % 4))) & 0xFFu) == (unsigned)(dc_flat(200) ^ 0x80), "mono2 px %d", i);
    }
}

/* ------------------------------------------------------------------ */
/* VLC                                                                 */
/* ------------------------------------------------------------------ */

/* psx-spx AC table as strings: '0'/'1' literal, 'x' index bits, 's' sign. */
static const struct { const char *pat; unsigned short v[16]; } ac_tab[] = {
    {"11s", {0x0001}},
    {"011s", {0x0401}},
    {"010xs", {0x0002, 0x0801}},
    {"0011xs", {0x1001, 0x0C01}},
    {"00101s", {0x0003}},
    {"00100xxxs", {0x3401, 0x0006, 0x3001, 0x2C01, 0x0C02, 0x0403, 0x0005, 0x2801}},
    {"0001xxs", {0x1C01, 0x1801, 0x0402, 0x1401}},
    {"00001xxs", {0x0802, 0x2401, 0x0004, 0x2001}},
    {"0000001xxxs", {0x4001, 0x1402, 0x0007, 0x0803, 0x0404, 0x3C01, 0x3801, 0x1002}},
    {"00000001xxxxs", {0x000B, 0x2002, 0x1003, 0x000A, 0x0804, 0x1C02, 0x5401, 0x5001,
                       0x0009, 0x4C01, 0x4801, 0x0405, 0x0C03, 0x0008, 0x1802, 0x4401}},
    {"000000001xxxxs", {0x2802, 0x2402, 0x1403, 0x0C04, 0x0805, 0x0407, 0x0406, 0x000F,
                        0x000E, 0x000D, 0x000C, 0x6801, 0x6401, 0x6001, 0x5C01, 0x5801}},
    {"0000000001xxxxs", {0x001F, 0x001E, 0x001D, 0x001C, 0x001B, 0x001A, 0x0019, 0x0018,
                         0x0017, 0x0016, 0x0015, 0x0014, 0x0013, 0x0012, 0x0011, 0x0010}},
    {"00000000001xxxxs", {0x0028, 0x0027, 0x0026, 0x0025, 0x0024, 0x0023, 0x0022, 0x0021,
                          0x0020, 0x040E, 0x040D, 0x040C, 0x040B, 0x040A, 0x0409, 0x0408}},
    {"000000000001xxxxs", {0x0412, 0x0411, 0x0410, 0x040F, 0x1803, 0x4002, 0x3C02, 0x3802,
                           0x3402, 0x3002, 0x2C02, 0x7C01, 0x7801, 0x7401, 0x7001, 0x6C01}},
};

typedef struct {
    unsigned short hw[4096];
    int nbits;
} BitWriter;

static void bw_put(BitWriter *w, unsigned int v, int n)
{
    while (n-- > 0) {
        int i = w->nbits >> 4;
        if ((w->nbits & 15) == 0)
            w->hw[i] = 0;
        if ((v >> n) & 1u)
            w->hw[i] |= (unsigned short)(0x8000u >> (w->nbits & 15));
        w->nbits++;
    }
}

static int count_x(const char *p)
{
    int n = 0;
    for (; *p; p++) n += *p == 'x';
    return n;
}

/* Encode one MDEC AC value (run<<10 | signed 10-bit level). */
static void enc_ac(BitWriter *w, unsigned int v, int *used_escape)
{
    int run = (int)(v >> 10), lvl = (int)(v & 0x3FF);
    unsigned int mag;
    size_t t;
    int neg;
    if (lvl & 0x200) lvl -= 0x400;
    neg = lvl < 0;
    mag = (unsigned int)(run << 10) | (unsigned int)(neg ? -lvl : lvl);
    if (lvl != 0)
        for (t = 0; t < sizeof(ac_tab) / sizeof(ac_tab[0]); t++) {
            int nx = count_x(ac_tab[t].pat), idx;
            for (idx = 0; idx < (1 << nx); idx++)
                if (ac_tab[t].v[idx] == mag) {
                    const char *p;
                    int xb = nx;
                    for (p = ac_tab[t].pat; *p; p++) {
                        if (*p == '0' || *p == '1') bw_put(w, (unsigned)(*p - '0'), 1);
                        else if (*p == 'x') bw_put(w, (unsigned)(idx >> --xb) & 1u, 1);
                        else bw_put(w, (unsigned)neg, 1);
                    }
                    return;
                }
        }
    bw_put(w, 1, 6); /* 000001 */
    bw_put(w, v, 16);
    if (used_escape) *used_escape = 1;
}

/* psx-spx DC v3 size prefixes, index = size. */
static const char *dc3_chroma[9] = {"00", "01", "10", "110", "1110", "11110", "111110", "1111110", "11111110"};
static const char *dc3_luma[9] = {"100", "00", "01", "101", "110", "1110", "11110", "111110", "1111110"};

static void enc_str(BitWriter *w, const char *p)
{
    for (; *p; p++) bw_put(w, (unsigned)(*p - '0'), 1);
}

static void enc_dc3(BitWriter *w, int diff, int chroma)
{
    int v = diff / 4, mag = v < 0 ? -v : v, size = 0;
    while ((1 << size) <= mag) size++;
    enc_str(w, chroma ? dc3_chroma[size] : dc3_luma[size]);
    if (size)
        bw_put(w, (unsigned)(v > 0 ? v : v + (1 << size) - 1), size);
}

/* A frame description: per block, the DC (10-bit, absolute) and the AC
   values; encoded as BS v2 or v3, and as the expected run-level buffer. */
typedef struct {
    int nblocks;
    int dc[32];
    unsigned short ac[32][160];
    int nac[32];
} Frame;

static unsigned int encode_bs(const Frame *f, int version, int quant, unsigned int *bs, unsigned int *expect,
                              unsigned int *expect_words, int *used_escape)
{
    static BitWriter w;
    unsigned short rl[8192];
    int nrl = 0, b, i, pred[3] = {0, 0, 0};
    unsigned int size_words, nw;

    w.nbits = 0;
    for (b = 0; b < f->nblocks; b++) {
        int kind = b % 6, p = kind < 2 ? kind : 2;
        if (version < 3)
            bw_put(&w, (unsigned)f->dc[b] & 0x3FFu, 10);
        else {
            enc_dc3(&w, f->dc[b] - pred[p], kind < 2);
            pred[p] = f->dc[b];
        }
        rl[nrl++] = (unsigned short)((quant << 10) | (f->dc[b] & 0x3FF));
        for (i = 0; i < f->nac[b]; i++) {
            enc_ac(&w, f->ac[b][i], used_escape);
            rl[nrl++] = f->ac[b][i];
        }
        bw_put(&w, 2, 2); /* 10 = EOB */
        rl[nrl++] = 0xFE00;
    }
    bw_put(&w, version < 3 ? 0x1FFu : 0x3FFu, 10); /* end of frame */
    while (w.nbits & 31) bw_put(&w, 0, 1);         /* to a word boundary */

    size_words = (unsigned)((nrl + 1) / 2);
    size_words = (size_words + 31u) & ~31u; /* rounded to 80h bytes */
    bs[0] = 0x38000000u | size_words;
    bs[1] = (unsigned)quant | ((unsigned)version << 16);
    nw = (unsigned)w.nbits / 32u;
    for (i = 0; i < (int)nw; i++)
        bs[2 + i] = w.hw[2 * i] | ((unsigned int)w.hw[2 * i + 1] << 16);

    expect[0] = bs[0];
    for (i = 0; i < (int)size_words * 2; i++) {
        unsigned int v = i < nrl ? rl[i] : 0xFE00u;
        if (i & 1) expect[1 + i / 2] |= v << 16;
        else expect[1 + i / 2] = v;
    }
    *expect_words = 1 + size_words;
    return 2 + nw;
}

static void check_vlc(const char *what, const Frame *f, int version, int quant)
{
    static unsigned int bs[4096], expect[4096], out[4096];
    unsigned int nbs, nexp, i;
    int rc, esc = 0;

    nbs = encode_bs(f, version, quant, bs, expect, &nexp, &esc);
    memset(out, 0xAA, sizeof(out));
    rc = mdec_vlc_n(bs, nbs, out, 4096);
    CHECK(rc == MDEC_VLC_OK, "%s: mdec_vlc_n rc %d", what, rc);
    for (i = 0; i < nexp; i++) {
        CHECK(out[i] == expect[i], "%s: word %u = %08X want %08X", what, i, out[i], expect[i]);
        if (out[i] != expect[i]) break;
    }
    rc = mdec_vlc(bs, out, 4096);
    CHECK(rc == MDEC_VLC_OK && memcmp(out, expect, nexp * 4) == 0, "%s: unbounded mdec_vlc", what);
    /* Output buffer one word too small. */
    CHECK(mdec_vlc_n(bs, nbs, out, nexp - 1) == MDEC_VLC_ERR_OVERFLOW, "%s: overflow not reported", what);
    /* Truncated bitstream. */
    CHECK(mdec_vlc_n(bs, nbs / 2, out, 4096) == MDEC_VLC_ERR_EOF, "%s: truncation not reported", what);
}

static void test_vlc(void)
{
    static Frame f;
    size_t t;
    int i, b, esc = 0;

    /* Frame 1 (v2): every table code with both signs, spread over 6 blocks,
       plus escapes (values not in the table, and a v1-style level-0 one). */
    memset(&f, 0, sizeof(f));
    f.nblocks = 6;
    b = 0;
    for (t = 0; t < sizeof(ac_tab) / sizeof(ac_tab[0]); t++) {
        int nx = count_x(ac_tab[t].pat), idx;
        for (idx = 0; idx < (1 << nx); idx++) {
            unsigned short v = ac_tab[t].v[idx];
            f.ac[b][f.nac[b]++] = v;
            f.ac[b][f.nac[b]++] = (unsigned short)((v & 0xFC00) | ((0x400 - (v & 0x3FF)) & 0x3FF));
            b = (b + 1) % 6;
        }
    }
    f.ac[0][f.nac[0]++] = 0x0064;                /* run 0, level 100: escape */
    f.ac[1][f.nac[1]++] = (5 << 10) | (0x400 - 41); /* run 5, level -41: escape */
    f.ac[2][f.nac[2]++] = (3 << 10);             /* run 3, level 0: v1 nonsense escape */
    f.ac[3][f.nac[3]++] = 0x01FF;                /* level 511 */
    f.ac[4][f.nac[4]++] = 0x0200;                /* level -512 */
    {
        static const int dcs[6] = {0, -512, 510, 1, -1, 300};
        for (i = 0; i < 6; i++) f.dc[i] = dcs[i];
    }
    check_vlc("v2 all codes", &f, 2, 5);
    check_vlc("v1 all codes", &f, 1, 63);
    /* make sure the escape path was really used */
    {
        static unsigned int bs[4096], ex[4096];
        unsigned int nexp;
        encode_bs(&f, 2, 5, bs, ex, &nexp, &esc);
        CHECK(esc, "escape not exercised");
    }

    /* Frame 2 (v3): two macroblocks, DC differences covering sizes 0..8,
       both signs, luma and chroma tables. All DCs are multiples of 4. */
    memset(&f, 0, sizeof(f));
    f.nblocks = 12;
    {
        /* Cr: 0->100 (+25, size 5) ... Cb: 0->-200 (-50, size 6) ...
           Y: 4 (+1,s1) -8 (-3,s2) 500 (+127,s7) -508 (-252,s8) | -508 (0,s0)
              -500 (+2,s2) 12 (+128,s8) 16 (+1,s1). Cr2 = 96 (-1,s1), Cb2 = -196 (+1). */
        static const int dcs[12] = {100, -200, 4, -8, 500, -508, 96, -196, -508, -500, 12, 16};
        for (i = 0; i < 12; i++) {
            f.dc[i] = dcs[i];
            f.nac[i] = 2;
            f.ac[i][0] = (unsigned short)(i + 1);     /* short codes / escapes */
            f.ac[i][1] = (unsigned short)(0x0401);    /* 011s */
        }
    }
    check_vlc("v3 two macroblocks", &f, 3, 10);
    /* Also every size category, both signs, for both DC tables: 5
       macroblocks. Differences/4 (size): Cr 0(0) 1(1) -3(2) 7(3) -15(4);
       Cb 31(5) -63(6) 127(7) -200(8) 0(0); Y 1 -1 2 -3 4 -7 8 -15 16 -31 32
       -63 64 -127 127 -128 200 0 5 -5 (sizes 1..8 and 0). */
    memset(&f, 0, sizeof(f));
    f.nblocks = 30;
    {
        static const int cr[5] = {0, 4, -8, 20, -40};
        static const int cb[5] = {124, -128, 380, -420, -420};
        static const int yv[20] = {4, 0, 8, -4, 12, -16, 16, -44, 20, -104,
                                   24, -228, 28, -480, 28, -484, 316, 316, 336, 316};
        int m;
        for (m = 0; m < 5; m++) {
            f.dc[m * 6 + 0] = cr[m];
            f.dc[m * 6 + 1] = cb[m];
            for (i = 0; i < 4; i++) f.dc[m * 6 + 2 + i] = yv[m * 4 + i];
        }
    }
    check_vlc("v3 DC sizes", &f, 3, 1);

    /* Bad header / invalid code. */
    {
        unsigned int bs[4] = {0x38000020u, 0x00040001u, 0, 0}, out[64];
        CHECK(mdec_vlc_n(bs, 4, out, 64) == MDEC_VLC_ERR_HEADER, "version 4 accepted");
        bs[1] = 0x00020001u;
        bs[0] = 0x37000020u;
        CHECK(mdec_vlc_n(bs, 4, out, 64) == MDEC_VLC_ERR_HEADER, "id 3700 accepted");
        bs[0] = 0x38000020u;
        bs[2] = 0x00000000u; /* DC 0, then 000000000000: unused code */
        CHECK(mdec_vlc_n(bs, 4, out, 64) == MDEC_VLC_ERR_CODE, "unused code accepted");
    }
}

/* Roundtrip: BS -> mdec_vlc -> MDEC -> pixels, against a float reference. */
static void test_roundtrip(void)
{
    static Frame f;
    static unsigned int bs[4096], expect[4096], rl[4096], out24[192 * 2], out15[128 * 2];
    unsigned int nexp, n;
    int version, i, b, worst = 0, quant = 3;
    MdecState s;

    memset(&f, 0, sizeof(f));
    f.nblocks = 6;
    {
        static const int dcs[6] = {40, -60, 120, -40, 0, 200};
        for (b = 0; b < 6; b++) {
            f.dc[b] = dcs[b];
            f.ac[b][f.nac[b]++] = (unsigned short)(0x0003 + b);                 /* k=1 */
            f.ac[b][f.nac[b]++] = (unsigned short)((1 << 10) | (0x400 - 4));     /* run1 -> k=3, -4 */
            f.ac[b][f.nac[b]++] = (unsigned short)((4 << 10) | 2);               /* k=8, 2 */
            f.ac[b][f.nac[b]++] = (unsigned short)((10 << 10) | (0x400 - 1));    /* k=19, -1 */
        }
    }
    for (version = 2; version <= 3; version++) {
        int rc;
        if (version == 3)
            for (b = 0; b < 6; b++) f.dc[b] &= ~3; /* v3 DCs move in steps of 4 */
        encode_bs(&f, version, quant, bs, expect, &nexp, 0);
        rc = mdec_vlc(bs, rl, 4096);
        CHECK(rc == 0 && memcmp(rl, expect, nexp * 4) == 0, "roundtrip v%d vlc", version);

        mdec_init(&s);
        mdec_load_default_tables(&s);
        /* out[0] = 3800xxxxh: decode, 15-bit, unsigned (as LIBPRESS's buffer). */
        mdec_begin(&s, rl);
        n = mdec_read(&s, out15, 256);
        CHECK(n == 128, "roundtrip v%d 15-bit words %u", version, n);
        rl[0] = (rl[0] & ~(3u << 27)) | (2u << 27);
        mdec_begin(&s, rl);
        n = mdec_read(&s, out24, 384);
        CHECK(n == 192, "roundtrip v%d 24-bit words %u", version, n);

        /* Float reference: dequant per psx-spx, double IDCT, float YUV. */
        {
            double blk[6][64], sp[6][64];
            for (b = 0; b < 6; b++) {
                const unsigned char *qt = mdec_default_quant;
                int k = 0;
                memset(blk[b], 0, sizeof(blk[b]));
                blk[b][0] = (double)(f.dc[b] * qt[0]);
                for (i = 0; i < f.nac[b]; i++) {
                    int lvl = f.ac[b][i] & 0x3FF;
                    if (lvl & 0x200) lvl -= 0x400;
                    k += (f.ac[b][i] >> 10) + 1;
                    blk[b][mdec_zagzig[k]] = floor((lvl * qt[k] * quant + 4) / 8.0);
                }
                ref_idct(blk[b], sp[b]);
            }
            for (i = 0; i < 256; i++) {
                int x = i % 16, y = i / 16, yb = 2 + (x / 8) + 2 * (y / 8);
                double Y = sp[yb][(x % 8) + (y % 8) * 8];
                double Cr = sp[0][x / 2 + (y / 2) * 8], Cb = sp[1][x / 2 + (y / 2) * 8];
                double rgb[3];
                int c;
                rgb[0] = Y + 1.402 * Cr;
                rgb[1] = Y - 0.3437 * Cb - 0.7143 * Cr;
                rgb[2] = Y + 1.772 * Cb;
                for (c = 0; c < 3; c++) {
                    double v = rgb[c] < -128 ? -128 : rgb[c] > 127 ? 127 : rgb[c];
                    int got = (int)((out24[(i * 3 + c) / 4] >> (8 * ((i * 3 + c) % 4))) & 0xFFu) - 128;
                    int d = (int)fabs(got - floor(v + 0.5));
                    if (d > worst) worst = d;
                    CHECK(d <= 2, "roundtrip v%d px %d ch %d: %d ref %.2f", version, i, c, got, v);
                }
                {
                    unsigned int bgr = (out24[(i * 3) / 4] >> (8 * ((i * 3) % 4)) & 0xFFu) |
                                       ((out24[(i * 3 + 1) / 4] >> (8 * ((i * 3 + 1) % 4)) & 0xFFu) << 8) |
                                       ((out24[(i * 3 + 2) / 4] >> (8 * ((i * 3 + 2) % 4)) & 0xFFu) << 16);
                    unsigned int g15 = (out15[i / 2] >> (16 * (i & 1))) & 0xFFFFu;
                    CHECK(g15 == mdec_rgb24_to_15(bgr, 0), "roundtrip v%d 15-bit px %d", version, i);
                }
            }
        }
    }
    printf("roundtrip: worst channel difference against the float reference: %d\n", worst);
}

/* Reading in 7-word pieces gives the same bytes as one big read. */
static void test_odd_reads(void)
{
    static Frame f;
    static unsigned int bs[4096], expect[4096], rl[4096], big[192 * 3 + 8], piece[192 * 3 + 8];
    unsigned int nexp, n, total = 0;
    int b, depth;
    MdecState s;

    memset(&f, 0, sizeof(f));
    f.nblocks = 18; /* 3 macroblocks */
    for (b = 0; b < 18; b++) {
        f.dc[b] = (b * 37) % 400 - 200;
        f.nac[b] = 2;
        f.ac[b][0] = (unsigned short)(0x0001 + (b % 5));
        f.ac[b][1] = (unsigned short)((2 << 10) | (0x400 - (b % 7) - 1));
    }
    encode_bs(&f, 2, 4, bs, expect, &nexp, 0);
    CHECK(mdec_vlc(bs, rl, 4096) == 0, "odd reads: vlc");
    for (depth = 2; depth <= 3; depth++) {
        unsigned int per = depth == 2 ? 192u : 128u;
        mdec_init(&s);
        mdec_load_default_tables(&s);
        rl[0] = (rl[0] & ~(3u << 27)) | ((unsigned)depth << 27);
        mdec_begin(&s, rl);
        n = mdec_read(&s, big, sizeof(big) / 4);
        CHECK(n == 3 * per, "depth %d: big read %u words", depth, n);
        mdec_begin(&s, rl);
        total = 0;
        while ((n = mdec_read(&s, piece + total, 7)) > 0) {
            total += n;
            if (n < 7) break;
        }
        CHECK(total == 3 * per, "depth %d: 7-word reads total %u", depth, total);
        CHECK(memcmp(big, piece, total * 4) == 0, "depth %d: 7-word reads differ", depth);
        CHECK(mdec_done(&s), "depth %d: not done", depth);
    }
}

int main(void)
{
    test_tables();
    test_idct();
    test_yuv();
    test_runlevel();
    test_vlc();
    test_roundtrip();
    test_odd_reads();
    printf("%d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
