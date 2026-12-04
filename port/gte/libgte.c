/*
 * libgte.c - the LIBGTE (Runtime Library 4.2) functions Shadow Tower links,
 * in plain C on top of the GTE model in gte.c.
 *
 * Each function is a literal translation of the retail MIPS routine (see
 * README.md for the source of truth): the same COP2 register moves and
 * commands are issued in an order that leaves an identical GTE state, and
 * the CPU-side integer arithmetic follows the MIPS instructions (wrapping
 * 32-bit adds, arithmetic right shifts, multu low words).
 *
 * The lookup tables are not copied from the executable. stgte_tables_init()
 * rebuilds Sony's table block from formulas (catan's 12-entry table needs
 * three explicit corrections) into an image with the retail layout, so the
 * routines that index outside their own table for out-of-domain input read
 * the same neighbouring values the retail code reads. tests/test_libgte_retail.c
 * compares the image byte for byte with ST.EXE when the executable is
 * available.
 */
#include "libgte.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

/* ---- tables ------------------------------------------------------------- */

/* Halfword offsets inside the table block. In ST.EXE the block starts at
 * 0x80081710; VS.EXE carries the same tables minus catan's and
 * InvSquareRoot's (see stgte_tables_image()). */
enum {
    TAB_SIN    = 0x000,  /* 1025 x int16: sin, 0..1024 (= 0..90 deg)       */
    TAB_CATAN  = 0x408,  /* 12 x int32: CORDIC angles for catan            */
    TAB_SQRT   = 0x428,  /* 192 x int16: SquareRoot0, n = 64..255          */
    TAB_ISQRT  = 0x4F2,  /* 192 x int16: InvSquareRoot / VectorNormal      */
    TAB_SINCOS = 0x5B8,  /* 4096 x int32: sin (low half) | cos (high half) */
    TAB_RATAN  = 0x25B8, /* 1025 x int16: ratan2                           */
    TAB_HALVES = 0x29BA
};

static int16_t tab[TAB_HALVES];
static int tab_ready;

static const double kPi = 3.14159265358979323846;

/* Round half away from zero; no table entry is within 5e-4 of a tie. */
static int32_t round_nearest(double v)
{
    return (int32_t)(v < 0 ? -floor(-v + 0.5) : floor(v + 0.5));
}

/* floor(sqrt(n)) for 32-bit n, exact. */
static uint32_t isqrt_u32(uint32_t n)
{
    uint32_t r = 0, bit = 1u << 30;
    while (bit > n)
        bit >>= 2;
    while (bit) {
        if (n >= r + bit) {
            n -= r + bit;
            r = (r >> 1) + bit;
        } else {
            r >>= 1;
        }
        bit >>= 2;
    }
    return r;
}

static int16_t sin_q(int i) /* i = 0..4095 */
{
    if (i <= 1024)
        return tab[TAB_SIN + i];
    if (i <= 2048)
        return tab[TAB_SIN + 2048 - i];
    if (i <= 3072)
        return (int16_t)-tab[TAB_SIN + i - 2048];
    return (int16_t)-tab[TAB_SIN + 4096 - i];
}

void stgte_tables_init(void)
{
    int i;

    if (tab_ready)
        return;
    memset(tab, 0, sizeof tab);

    /* sin(i * 2pi / 4096) * 4096, rounded. */
    for (i = 0; i <= 1024; i++)
        tab[TAB_SIN + i] = (int16_t)round_nearest(sin(i * (2.0 * kPi / 4096.0)) * 4096.0);

    /* CORDIC angles atan(2^-i) * 2048/pi, rounded; Sony's table differs from
     * that in three places (no formula found that also fits the other
     * nine), so those are listed explicitly. */
    for (i = 0; i < 12; i++) {
        int32_t v = round_nearest(atan(ldexp(1.0, -i)) * (2048.0 / kPi));
        if (i == 0)
            v = 511; /* formula: 512 */
        else if (i == 2)
            v = 159; /* formula: 160 */
        else if (i == 10)
            v = 0;   /* formula: 1   */
        tab[TAB_CATAN + 2 * i] = (int16_t)v; /* little-endian word, high half 0 */
    }

    /* SquareRoot0: floor(4096 * sqrt(n / 64)) = floor(sqrt(n << 18)).
     * InvSquareRoot: floor(4096 / sqrt(n / 64)) = floor(sqrt(2^30 / n)). */
    for (i = 0; i < 192; i++) {
        uint32_t n = (uint32_t)i + 64;
        tab[TAB_SQRT + i] = (int16_t)isqrt_u32(n << 18);
        tab[TAB_ISQRT + i] = (int16_t)isqrt_u32((1u << 30) / n);
    }

    /* Packed sin | cos << 16, one word per 1/4096 turn. */
    for (i = 0; i < 4096; i++) {
        tab[TAB_SINCOS + 2 * i] = sin_q(i);
        tab[TAB_SINCOS + 2 * i + 1] = sin_q((i + 1024) & 4095);
    }

    /* ratan2: atan((i + 3/8) / 1024) * 2048/pi, rounded. */
    for (i = 0; i <= 1024; i++)
        tab[TAB_RATAN + i] = (int16_t)round_nearest(atan((i + 0.375) / 1024.0) * (2048.0 / kPi));

    tab_ready = 1;
}

const int16_t *stgte_tables_image(size_t *halfwords)
{
    stgte_tables_init();
    if (halfwords)
        *halfwords = TAB_HALVES;
    return tab;
}

#define TABLES() do { if (!tab_ready) stgte_tables_init(); } while (0)

/* Halfword at a byte-addressed offset from a table base, as `lh` reads it.
 * The routines below only ever index within the block (see the analysis in
 * the comments); out-of-block reads return 0 instead of faulting. */
static int32_t tab_lh(int base, int32_t idx)
{
    int32_t h = base + idx;
    if (h < 0 || h >= TAB_HALVES)
        return 0;
    return tab[h];
}

static uint32_t sincos_word(uint32_t idx) /* idx = 0..4095 */
{
    return (uint16_t)tab[TAB_SINCOS + 2 * idx] | ((uint32_t)(uint16_t)tab[TAB_SINCOS + 2 * idx + 1] << 16);
}

/* ---- small helpers ------------------------------------------------------ */

static inline int32_t sra(int32_t v, unsigned n) { return v >> (n & 31); }
static inline uint32_t mulu(int32_t a, int32_t b) { return (uint32_t)a * (uint32_t)b; } /* multu/mult low word */
static inline int32_t mul12(int32_t a, int32_t b) { return (int32_t)mulu(a, b) >> 12; }
static inline uint32_t pack16(int32_t lo, int32_t hi) { return (uint16_t)lo | ((uint32_t)(uint16_t)hi << 16); }

/* Bytes 18..19 of a MATRIX: the padding after m[2][2], which `sw` to
 * offset 16 overwrites with the high half of the stored word. */
static void matrix_store_word16(MATRIX *m, uint32_t w)
{
    unsigned char *p = (unsigned char *)m;
    m->m[2][2] = (int16_t)w;
    p[offsetof(MATRIX, m) + 18] = (unsigned char)(w >> 16);
    p[offsetof(MATRIX, m) + 19] = (unsigned char)(w >> 24);
}

typedef char matrix_layout_check[(offsetof(MATRIX, t) == 20 && sizeof(MATRIX) == 32) ? 1 : -1];

/* Load a MATRIX's rotation part into RT the way the five `ctc2 $0..$4` of
 * the retail code do (whole words; the GTE keeps the low half of $4). */
static void load_rt(const MATRIX *m)
{
    const unsigned char *p = (const unsigned char *)m;
    stgte_ctc2(0, pack16(m->m[0][0], m->m[0][1]));
    stgte_ctc2(1, pack16(m->m[0][2], m->m[1][0]));
    stgte_ctc2(2, pack16(m->m[1][1], m->m[1][2]));
    stgte_ctc2(3, pack16(m->m[2][0], m->m[2][1]));
    stgte_ctc2(4, (uint16_t)m->m[2][2] | ((uint32_t)p[18] << 16) | ((uint32_t)p[19] << 24));
}

/* ---- trigonometry ------------------------------------------------------- */

static int sin_1(int a) /* a = 0..4095 */
{
    if (a < 2049) {
        if (a < 1025)
            return tab[TAB_SIN + a];
        return tab[TAB_SIN + 2048 - a];
    }
    if (a < 3073)
        return -tab[TAB_SIN + a - 2048];
    return -tab[TAB_SIN + 4096 - a];
}

int rsin(int a)
{
    TABLES();
    if (a < 0)
        return -sin_1((int)((0u - (uint32_t)a) & 0xfff));
    return sin_1(a & 0xfff);
}

int rcos(int a)
{
    TABLES();
    if (a < 0)
        a = (int)(0u - (uint32_t)a);
    a &= 0xfff;
    if (a < 2049) {
        if (a < 1025)
            return tab[TAB_SIN + 1024 - a];
        return -tab[TAB_SIN + a - 1024];
    }
    if (a < 3073)
        return -tab[TAB_SIN + 3072 - a];
    return tab[TAB_SIN + a - 3072];
}

/* catan: 12 CORDIC rotations of (4096, a); returns the accumulated angle. */
int catan(int a)
{
    int32_t x = 4096, y = a, z = 0;
    int i;

    TABLES();
    for (i = 0; i < 12; i++) {
        int32_t t = tab[TAB_CATAN + 2 * i];
        int32_t nx, ny;
        if (y < 0) {
            nx = (int32_t)((uint32_t)x - (uint32_t)(y >> i));
            ny = (int32_t)((uint32_t)y + (uint32_t)(x >> i));
            z = (int32_t)((uint32_t)z - (uint32_t)t);
        } else {
            nx = (int32_t)((uint32_t)x + (uint32_t)(y >> i));
            ny = (int32_t)((uint32_t)y - (uint32_t)(x >> i));
            z = (int32_t)((uint32_t)z + (uint32_t)t);
        }
        x = nx;
        y = ny;
    }
    return z;
}

/* ratan2(y, x). The retail code executes `break 7` (divide by zero) for
 * (y, x) = (0, INT32_MIN) and (INT32_MIN, 0); this returns 0 there. */
stgte_long ratan2(stgte_long y, stgte_long x)
{
    int neg_x = 0, neg_y = 0;
    int32_t q, v;

    TABLES();
    if (x < 0) {
        neg_x = 1;
        x = (int32_t)(0u - (uint32_t)x);
    }
    if (y < 0) {
        neg_y = 1;
        y = (int32_t)(0u - (uint32_t)y);
    }
    if (x == 0 && y == 0)
        return 0;

    if (y < x) {
        if ((uint32_t)y & 0x7fe00000u)
            q = y / (x >> 10);
        else if (x == 0)
            return 0; /* retail: break 7 (y == INT32_MIN) */
        else
            q = (int32_t)((uint32_t)y << 10) / x;
        v = tab_lh(TAB_RATAN, q);
    } else {
        if ((uint32_t)x & 0x7fe00000u) {
            q = x / (y >> 10);
        } else {
            if (y == 0)
                return 0; /* retail: break 7 */
            q = (int32_t)((uint32_t)x << 10) / y;
        }
        v = 1024 - tab_lh(TAB_RATAN, q);
    }
    if (neg_x)
        v = 2048 - v;
    if (neg_y)
        v = -v;
    return v;
}

/* ---- square roots and normalisation -------------------------------------- */

/* The table index both root routines compute: `t4 - 64` where t4 is the
 * input normalised to 8 bits by an even shift taken from LZCR. */
static int32_t root_index(int32_t a, uint32_t lz_even)
{
    int32_t t3 = (int32_t)lz_even - 24;
    int32_t t4;
    if (t3 < 0)
        t4 = sra(a, (unsigned)(24 - (int32_t)lz_even));
    else
        t4 = (int32_t)((uint32_t)a << (t3 & 31));
    return t4 - 64;
}

stgte_long SquareRoot0(stgte_long a)
{
    uint32_t lz, t2;
    int32_t t1, t5;

    TABLES();
    stgte_mtc2(30, (uint32_t)a);
    lz = stgte_mfc2(31);
    if (lz == 32)
        return 0;
    t2 = lz & ~1u;
    t1 = sra((int32_t)(31 - t2), 1);
    t5 = tab_lh(TAB_SQRT, root_index(a, t2));
    return (int32_t)(((uint32_t)t5 << (t1 & 31)) >> 12);
}

void InvSquareRoot(stgte_long a, stgte_long *b, stgte_long *c)
{
    uint32_t lz, t2;
    int32_t t1;

    TABLES();
    stgte_mtc2(30, (uint32_t)a);
    lz = stgte_mfc2(31);
    if (lz == 32 || lz == 0)
        return; /* retail returns -1 here; the prototype is void */
    t2 = lz & ~1u;
    t1 = sra((int32_t)(31 - t2), 1);
    *c = t1;
    *b = tab_lh(TAB_ISQRT, root_index(a, t2));
}

/* The shared normaliser (0x80074854 in ST.EXE): SQR, sum, LZCS, inverse
 * root lookup, GPF, shift. Returns the sum of squares. */
static int32_t vnorm(int32_t *x, int32_t *y, int32_t *z)
{
    uint32_t sum, lz;
    int32_t t6, t5;

    stgte_mtc2(9, (uint32_t)*x);
    stgte_mtc2(10, (uint32_t)*y);
    stgte_mtc2(11, (uint32_t)*z);
    stgte_command(STGTE_SQR0);
    sum = stgte_mfc2(25) + stgte_mfc2(26) + stgte_mfc2(27);
    stgte_mtc2(30, sum);
    lz = stgte_mfc2(31) & ~1u;
    t6 = sra((int32_t)(31 - lz), 1);
    t5 = tab_lh(TAB_ISQRT, root_index((int32_t)sum, lz));
    stgte_mtc2(8, (uint32_t)t5);
    stgte_mtc2(9, (uint32_t)*x);
    stgte_mtc2(10, (uint32_t)*y);
    stgte_mtc2(11, (uint32_t)*z);
    stgte_command(STGTE_GPF0);
    *x = sra((int32_t)stgte_mfc2(25), (unsigned)t6);
    *y = sra((int32_t)stgte_mfc2(26), (unsigned)t6);
    *z = sra((int32_t)stgte_mfc2(27), (unsigned)t6);
    return (int32_t)sum;
}

stgte_long VectorNormalS(VECTOR *v0, SVECTOR *v1)
{
    int32_t x = v0->vx, y = v0->vy, z = v0->vz, r;
    TABLES();
    r = vnorm(&x, &y, &z);
    v1->vx = (int16_t)x;
    v1->vy = (int16_t)y;
    v1->vz = (int16_t)z;
    return r;
}

stgte_long VectorNormalSS(SVECTOR *v0, SVECTOR *v1)
{
    int32_t x = v0->vx, y = v0->vy, z = v0->vz, r;
    TABLES();
    r = vnorm(&x, &y, &z);
    v1->vx = (int16_t)x;
    v1->vy = (int16_t)y;
    v1->vz = (int16_t)z;
    return r;
}

/* Note: the retail VectorNormal (32-bit output) is not linked by the game;
 * VectorNormalS writes 16-bit components despite the VECTOR input. */

void MatrixNormal(MATRIX *m, MATRIX *n)
{
    int32_t t0 = m->m[0][0], t1 = m->m[0][1], t2 = m->m[0][2];
    int32_t t3 = m->m[1][0], t4 = m->m[1][1], t5 = m->m[1][2];
    int32_t t7, t8, t9;
    uint32_t v0, v1, a2;

    TABLES();
    v0 = stgte_cfc2(0);
    v1 = stgte_cfc2(2);
    a2 = stgte_cfc2(4);
    stgte_ctc2(0, (uint32_t)t0);
    stgte_ctc2(2, (uint32_t)t1);
    stgte_ctc2(4, (uint32_t)t2);
    stgte_mtc2(11, (uint32_t)t5);
    stgte_mtc2(9, (uint32_t)t3);
    stgte_mtc2(10, (uint32_t)t4);
    stgte_command(STGTE_OP12);
    t7 = (int32_t)stgte_mfc2(25);
    t8 = (int32_t)stgte_mfc2(26);
    t9 = (int32_t)stgte_mfc2(27);
    stgte_ctc2(0, (uint32_t)t3);
    stgte_ctc2(2, (uint32_t)t4);
    stgte_ctc2(4, (uint32_t)t5);
    stgte_command(STGTE_OP12);
    stgte_mtc2(0, (uint32_t)t3);
    stgte_mtc2(1, (uint32_t)t4);
    stgte_mtc2(2, (uint32_t)t5);
    t0 = (int32_t)stgte_mfc2(25);
    t1 = (int32_t)stgte_mfc2(26);
    t2 = (int32_t)stgte_mfc2(27);
    stgte_ctc2(0, v0);
    stgte_ctc2(2, v1);
    stgte_ctc2(4, a2);

    vnorm(&t0, &t1, &t2);
    n->m[0][0] = (int16_t)t0;
    n->m[0][1] = (int16_t)t1;
    n->m[0][2] = (int16_t)t2;
    t0 = (int32_t)stgte_mfc2(0);
    t1 = (int32_t)stgte_mfc2(1);
    t2 = (int32_t)stgte_mfc2(2);
    vnorm(&t0, &t1, &t2);
    n->m[1][0] = (int16_t)t0;
    n->m[1][1] = (int16_t)t1;
    n->m[1][2] = (int16_t)t2;
    vnorm(&t7, &t8, &t9);
    n->m[2][0] = (int16_t)t7;
    n->m[2][1] = (int16_t)t8;
    n->m[2][2] = (int16_t)t9;
}

/* ---- setup -------------------------------------------------------------- */

/* The retail InitGeom also calls _patch_gte (a BIOS exception-handler patch)
 * and sets SR.CU2; neither exists on the PC. */
void InitGeom(void)
{
    TABLES();
    stgte_ctc2(29, 341);
    stgte_ctc2(30, 256);
    stgte_ctc2(26, 1000);
    stgte_ctc2(27, (uint32_t)-4194);
    stgte_ctc2(28, 0x1400000);
    stgte_ctc2(24, 0);
    stgte_ctc2(25, 0);
}

void SetTransMatrix(MATRIX *m)
{
    stgte_ctc2(5, (uint32_t)m->t[0]);
    stgte_ctc2(6, (uint32_t)m->t[1]);
    stgte_ctc2(7, (uint32_t)m->t[2]);
}

/* otp[i] += dfp[i] * p >> 12 for i < n (n > 0; the retail loop runs until
 * the pointer reaches dfp + n, so n <= 0 would run away). */
void gteMIMefunc(SVECTOR *otp, SVECTOR *dfp, stgte_long n, stgte_long p)
{
    int32_t i;

    stgte_mtc2(8, (uint32_t)p);
    for (i = 0; i < n; i++) {
        stgte_mtc2(9, (uint16_t)dfp[i].vx);
        stgte_mtc2(10, (uint32_t)(int32_t)dfp[i].vy);
        stgte_mtc2(11, (uint32_t)(int32_t)dfp[i].vz);
        stgte_command(STGTE_GPF12);
        otp[i].vx = (int16_t)((uint32_t)(uint16_t)otp[i].vx + stgte_mfc2(9));
        otp[i].vy = (int16_t)((uint32_t)(int32_t)otp[i].vy + stgte_mfc2(10));
        otp[i].vz = (int16_t)((uint32_t)(int32_t)otp[i].vz + stgte_mfc2(11));
    }
}

/* ---- matrices ----------------------------------------------------------- */

/* m0 := m0 * m1 (as RT * column), shared by MulMatrix/MulMatrix2/CompMatrix.
 * Leaves RT = m0, V0 = last column, IR/MAC = last product. Writes the
 * result to `out` (which may alias m0 or m1; every input is read first). */
static void mul_columns(const MATRIX *m0, const MATRIX *m1, MATRIX *out)
{
    int32_t c[3][3];
    int16_t b[3][3];
    int j;

    memcpy(b, m1->m, sizeof b);
    load_rt(m0);
    for (j = 0; j < 3; j++) {
        stgte_mtc2(0, pack16(b[0][j], b[1][j]));
        stgte_mtc2(1, (uint16_t)b[2][j]);
        stgte_command(STGTE_RTV0);
        c[j][0] = (int32_t)stgte_mfc2(9);
        c[j][1] = (int32_t)stgte_mfc2(10);
        c[j][2] = (int32_t)stgte_mfc2(11);
    }
    out->m[0][0] = (int16_t)c[0][0];
    out->m[0][1] = (int16_t)c[1][0];
    out->m[2][0] = (int16_t)c[0][2];
    out->m[2][1] = (int16_t)c[1][2];
    out->m[0][2] = (int16_t)c[2][0];
    out->m[1][0] = (int16_t)c[0][1];
    out->m[1][1] = (int16_t)c[1][1];
    out->m[1][2] = (int16_t)c[2][1];
    matrix_store_word16(out, (uint32_t)c[2][2]); /* swc2 IR3 */
}

MATRIX *MulMatrix(MATRIX *m0, MATRIX *m1)
{
    mul_columns(m0, m1, m0);
    return m0;
}

MATRIX *MulMatrix2(MATRIX *m0, MATRIX *m1)
{
    mul_columns(m0, m1, m1);
    return m1;
}

/* m2 = m0 * m1, translation m0.R * (int16)m1.t + m0.t (VS.EXE only). */
MATRIX *CompMatrix(MATRIX *m0, MATRIX *m1, MATRIX *m2)
{
    int32_t t0 = m1->t[0], t1 = m1->t[1], t2 = m1->t[2];
    int32_t a0 = m0->t[0], a1 = m0->t[1], a2 = m0->t[2];

    mul_columns(m0, m1, m2);
    stgte_mtc2(0, pack16(t0, t1));
    stgte_mtc2(1, (uint32_t)t2);
    stgte_command(STGTE_RTV0);
    m2->t[0] = (int32_t)(stgte_mfc2(25) + (uint32_t)a0);
    m2->t[1] = (int32_t)(stgte_mfc2(26) + (uint32_t)a1);
    m2->t[2] = (int32_t)(stgte_mfc2(27) + (uint32_t)a2);
    return m2;
}

VECTOR *ApplyMatrix(MATRIX *m, SVECTOR *v0, VECTOR *v1)
{
    load_rt(m);
    stgte_mtc2(0, pack16(v0->vx, v0->vy));
    stgte_mtc2(1, pack16(v0->vz, v0->pad));
    stgte_command(STGTE_RTV0);
    v1->vx = (int32_t)stgte_mfc2(25);
    v1->vy = (int32_t)stgte_mfc2(26);
    v1->vz = (int32_t)stgte_mfc2(27);
    return v1;
}

SVECTOR *ApplyMatrixSV(MATRIX *m, SVECTOR *v0, SVECTOR *v1)
{
    load_rt(m);
    stgte_mtc2(0, pack16(v0->vx, v0->vy));
    stgte_mtc2(1, pack16(v0->vz, v0->pad));
    stgte_command(STGTE_RTV0);
    v1->vx = (int16_t)stgte_mfc2(9);
    v1->vy = (int16_t)stgte_mfc2(10);
    v1->vz = (int16_t)stgte_mfc2(11);
    return v1;
}

MATRIX *TransMatrix(MATRIX *m, VECTOR *v)
{
    int32_t x = v->vx, y = v->vy, z = v->vz;
    m->t[0] = x;
    m->t[1] = y;
    m->t[2] = z;
    return m;
}

/* Column j scaled by v[j] / 4096. */
MATRIX *ScaleMatrix(MATRIX *m, VECTOR *v)
{
    const int32_t s[3] = { v->vx, v->vy, v->vz };
    int i, j;

    for (i = 0; i < 3; i++)
        for (j = 0; j < 3; j++) {
            int32_t r = mul12(m->m[i][j], s[j]);
            if (i == 2 && j == 2)
                matrix_store_word16(m, (uint32_t)r);
            else
                m->m[i][j] = (int16_t)r;
        }
    return m;
}

/* VS.EXE only. In-place safe like the original. */
MATRIX *TransposeMatrix(MATRIX *m0, MATRIX *m1)
{
    int16_t a[3][3];
    int i, j;

    memcpy(a, m0->m, sizeof a);
    for (i = 0; i < 3; i++)
        for (j = 0; j < 3; j++)
            m1->m[i][j] = a[j][i];
    return m1;
}

/* ---- rotation matrices -------------------------------------------------- */

/* The angle lookup every RotMatrix* routine inlines: s = sin(a), c = cos(a)
 * from the packed table, with the sine negated for negative angles. */
static void sincos_angle(int32_t a, int32_t *s, int32_t *c)
{
    uint32_t w;
    if (a < 0) {
        w = sincos_word((0u - (uint32_t)a) & 0xfff);
        *s = -(int32_t)(int16_t)w;
    } else {
        w = sincos_word((uint32_t)a & 0xfff);
        *s = (int16_t)w;
    }
    *c = (int32_t)w >> 16;
}

MATRIX *RotMatrix(SVECTOR *r, MATRIX *m)
{
    int32_t sx, cx, sy, cy, sz, cz, t8;

    TABLES();
    sincos_angle(r->vx, &sx, &cx);
    sincos_angle(r->vy, &sy, &cy);
    sincos_angle(r->vz, &sz, &cz);

    m->m[0][2] = (int16_t)sy;
    m->m[1][2] = (int16_t)((int32_t)(0u - mulu(cy, sx)) >> 12);
    m->m[2][2] = (int16_t)mul12(cy, cx);
    m->m[0][0] = (int16_t)mul12(cz, cy);
    m->m[0][1] = (int16_t)((int32_t)(0u - mulu(sz, cy)) >> 12);
    t8 = mul12(cz, -sy);
    m->m[1][0] = (int16_t)(mul12(sz, cx) - mul12(t8, sx));
    m->m[2][0] = (int16_t)(mul12(sz, sx) + mul12(t8, cx));
    t8 = mul12(sz, -sy);
    m->m[1][1] = (int16_t)(mul12(cz, cx) + mul12(t8, sx));
    m->m[2][1] = (int16_t)(mul12(cz, sx) - mul12(t8, cx));
    return m;
}

MATRIX *RotMatrixYXZ(SVECTOR *r, MATRIX *m)
{
    int32_t sx, cx, sy, cy, sz, cz, t8;

    TABLES();
    sincos_angle(r->vx, &sx, &cx);
    sincos_angle(r->vy, &sy, &cy);
    sincos_angle(r->vz, &sz, &cz);

    m->m[1][2] = (int16_t)-sx;
    m->m[0][2] = (int16_t)mul12(sy, cx);
    m->m[2][2] = (int16_t)mul12(cy, cx);
    m->m[1][0] = (int16_t)mul12(sz, cx);
    m->m[1][1] = (int16_t)mul12(cz, cx);
    t8 = mul12(sy, sx);
    m->m[0][0] = (int16_t)(mul12(cy, cz) + mul12(t8, sz));
    m->m[0][1] = (int16_t)(-mul12(cy, sz) + mul12(t8, cz));
    t8 = mul12(cy, sx);
    m->m[2][1] = (int16_t)(mul12(sy, sz) + mul12(t8, cz));
    m->m[2][0] = (int16_t)(-mul12(sy, cz) + mul12(t8, sz));
    return m;
}

MATRIX *RotMatrixZYX(SVECTOR *r, MATRIX *m)
{
    int32_t sx, cx, sy, cy, sz, cz, t8;

    TABLES();
    sincos_angle(r->vx, &sx, &cx);
    sincos_angle(r->vy, &sy, &cy);
    sincos_angle(r->vz, &sz, &cz);

    m->m[2][0] = (int16_t)-sy;
    m->m[2][1] = (int16_t)mul12(sx, cy);
    m->m[2][2] = (int16_t)mul12(cx, cy);
    m->m[0][0] = (int16_t)mul12(cy, cz);
    m->m[1][0] = (int16_t)mul12(sz, cy);
    t8 = mul12(sx, sy);
    m->m[0][1] = (int16_t)(mul12(t8, cz) - mul12(sz, cx));
    m->m[1][1] = (int16_t)(mul12(t8, sz) + mul12(cx, cz));
    t8 = mul12(sy, cx);
    m->m[0][2] = (int16_t)(mul12(t8, cz) + mul12(sx, sz));
    m->m[1][2] = (int16_t)(mul12(t8, sz) - mul12(sx, cz));
    return m;
}

/* Rotate rows (p, q) of m: row p = (c*p - s*q) >> 12, row q = (s*p + c*q) >> 12. */
static void rot_rows(MATRIX *m, int p, int q, int32_t s, int32_t c)
{
    int j;
    int32_t a[3], b[3];
    for (j = 0; j < 3; j++) {
        a[j] = m->m[p][j];
        b[j] = m->m[q][j];
    }
    for (j = 0; j < 3; j++)
        m->m[p][j] = (int16_t)((int32_t)(mulu(c, a[j]) - mulu(s, b[j])) >> 12);
    for (j = 0; j < 3; j++)
        m->m[q][j] = (int16_t)((int32_t)(mulu(s, a[j]) + mulu(c, b[j])) >> 12);
}

MATRIX *RotMatrixX(stgte_long r, MATRIX *m)
{
    int32_t s, c;
    TABLES();
    sincos_angle(r, &s, &c);
    rot_rows(m, 1, 2, s, c);
    return m;
}

MATRIX *RotMatrixY(stgte_long r, MATRIX *m)
{
    int32_t s, c;
    TABLES();
    sincos_angle(r, &s, &c);
    rot_rows(m, 0, 2, -s, c);
    return m;
}

MATRIX *RotMatrixZ(stgte_long r, MATRIX *m)
{
    int32_t s, c;
    TABLES();
    sincos_angle(r, &s, &c);
    rot_rows(m, 0, 1, s, c);
    return m;
}

/* The same matrix as RotMatrixZYX, computed partly with GPF. */
MATRIX *RotMatrixZYX_gte(SVECTOR *r, MATRIX *m)
{
    int32_t sx, cx, sy, cy, sz, cz;
    int32_t a0, a1, a2, t0, t1, t2, t3, t4, t5, t6, t7;

    TABLES();
    /* |angle| & 0xfff via (a + sign) ^ sign, then the sine's sign put back. */
    sincos_angle(r->vx, &sx, &cx);
    sincos_angle(r->vy, &sy, &cy);
    sincos_angle(r->vz, &sz, &cz);
    sx = (int16_t)sx;
    sy = (int16_t)sy;
    sz = (int16_t)sz;

    stgte_mtc2(8, (uint32_t)cx);
    stgte_mtc2(9, (uint32_t)sy);
    stgte_mtc2(10, (uint32_t)sz);
    stgte_mtc2(11, (uint32_t)cz);
    stgte_command(STGTE_GPF12);
    t0 = (int32_t)stgte_mfc2(9);
    t1 = (int32_t)stgte_mfc2(10);
    t2 = (int32_t)stgte_mfc2(11);

    stgte_mtc2(8, (uint32_t)sx);
    stgte_mtc2(9, (uint32_t)sy);
    stgte_mtc2(10, (uint32_t)sz);
    stgte_mtc2(11, (uint32_t)cz);
    stgte_command(STGTE_GPF12);
    m->m[2][2] = (int16_t)((int32_t)mulu(cy, cx) >> 12);
    t3 = (int32_t)stgte_mfc2(9);
    t4 = (int32_t)stgte_mfc2(10);
    t5 = (int32_t)stgte_mfc2(11);

    stgte_mtc2(8, (uint32_t)cz);
    stgte_mtc2(9, (uint32_t)cy);
    stgte_mtc2(10, (uint32_t)t3);
    stgte_mtc2(11, (uint32_t)t0);
    stgte_command(STGTE_GPF12);
    a0 = (int32_t)stgte_mfc2(9);
    a1 = (int32_t)stgte_mfc2(10);
    a2 = (int32_t)stgte_mfc2(11);
    stgte_mtc2(9, (uint32_t)cy);
    stgte_mtc2(8, (uint32_t)sz);
    stgte_mtc2(10, (uint32_t)t3);
    stgte_mtc2(11, (uint32_t)t0);
    m->m[2][0] = (int16_t)-sy;
    m->m[2][1] = (int16_t)((int32_t)mulu(cy, sx) >> 12);
    stgte_command(STGTE_GPF12);
    m->m[0][0] = (int16_t)a0;
    m->m[0][1] = (int16_t)(a1 - t1);
    m->m[0][2] = (int16_t)(a2 + t4);
    m->m[1][0] = (int16_t)stgte_mfc2(9);
    t6 = (int32_t)stgte_mfc2(10);
    t7 = (int32_t)stgte_mfc2(11);
    m->m[1][1] = (int16_t)(t6 + t2);
    m->m[1][2] = (int16_t)(t7 - t5);
    return m;
}
