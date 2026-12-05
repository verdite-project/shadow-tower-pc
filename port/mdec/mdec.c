/*
 * mdec.c - PS1 MDEC hardware model, written from psx-spx "Macroblock Decoder
 * (MDEC)": MDEC Commands, MDEC Decompression (rl_decode_block, real_idct_core,
 * yuv_to_rgb, y_to_mono) and MDEC Data Format.
 *
 * Rounding convention: psx-spx's pseudocode writes "/8" and "/2000h" for what
 * are fixed-point steps on hardware. We implement every such division by a
 * power of two as an arithmetic shift (floor), which is what a shifter does
 * and what "uses only the upper 13bit" (scale table) says outright. Define
 * MDEC_ROUND_TRUNCATE to get C-style truncation toward zero instead (the
 * literal reading of the pseudocode) for comparison against real hardware.
 */
#include "mdec.h"

#include <string.h>

/* psx-spx "zigzag[0..63]": raster position (x+y*8) -> zigzag index. */
const unsigned char mdec_zigzag[64] = {
    0,  1,  5,  6,  14, 15, 27, 28,
    2,  4,  7,  13, 16, 26, 29, 42,
    3,  8,  12, 17, 25, 30, 41, 43,
    9,  11, 18, 24, 31, 40, 44, 53,
    10, 19, 23, 32, 39, 45, 52, 54,
    20, 22, 33, 38, 46, 51, 55, 60,
    21, 34, 37, 47, 50, 56, 59, 61,
    35, 36, 48, 49, 57, 58, 62, 63,
};

/* psx-spx "zagzig[0..63] (reversed zigzag table)": zagzig[zigzag[i]] = i. */
const unsigned char mdec_zagzig[64] = {
    0,  1,  8,  16, 9,  2,  3,  10,
    17, 24, 32, 25, 18, 11, 4,  5,
    12, 19, 26, 33, 40, 48, 41, 34,
    27, 20, 13, 6,  7,  14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36,
    29, 22, 15, 23, 30, 37, 44, 51,
    58, 59, 52, 45, 38, 31, 39, 46,
    53, 60, 61, 54, 47, 55, 62, 63,
};

/* Default quant table, zigzag order, used for both luma and chroma.
   Source: psx-spx "BS fraquant" names LIBPRESS's default_quant_table as
   "02h,10h,10h,13h,..,53h" without listing it in full. Those endpoints match
   the MPEG-1 default intra quantiser matrix (ISO 11172-2) in zigzag order with
   the DC entry 8 replaced by 2; the full table below is that matrix. */
const unsigned char mdec_default_quant[64] = {
    0x02, 0x10, 0x10, 0x13, 0x10, 0x13, 0x16, 0x16,
    0x16, 0x16, 0x16, 0x16, 0x1A, 0x18, 0x1A, 0x1B,
    0x1B, 0x1B, 0x1A, 0x1A, 0x1A, 0x1A, 0x1B, 0x1B,
    0x1B, 0x1D, 0x1D, 0x1D, 0x22, 0x22, 0x22, 0x1D,
    0x1D, 0x1D, 0x1B, 0x1B, 0x1D, 0x1D, 0x20, 0x20,
    0x22, 0x22, 0x25, 0x26, 0x25, 0x23, 0x23, 0x22,
    0x23, 0x26, 0x26, 0x28, 0x28, 0x28, 0x30, 0x30,
    0x2E, 0x2E, 0x38, 0x38, 0x3A, 0x45, 0x45, 0x53,
};

/* Standard IDCT scale matrix. Source: psx-spx "set_scale_table: MDEC(3)
   command", listed verbatim (row z = frequency, column x = sample). */
#define S16(x) ((short)((x) > 0x7FFF ? (x) - 0x10000 : (x)))
const short mdec_default_scale[64] = {
    S16(0x5A82), S16(0x5A82), S16(0x5A82), S16(0x5A82), S16(0x5A82), S16(0x5A82), S16(0x5A82), S16(0x5A82),
    S16(0x7D8A), S16(0x6A6D), S16(0x471C), S16(0x18F8), S16(0xE707), S16(0xB8E3), S16(0x9592), S16(0x8275),
    S16(0x7641), S16(0x30FB), S16(0xCF04), S16(0x89BE), S16(0x89BE), S16(0xCF04), S16(0x30FB), S16(0x7641),
    S16(0x6A6D), S16(0xE707), S16(0x8275), S16(0xB8E3), S16(0x471C), S16(0x7D8A), S16(0x18F8), S16(0x9592),
    S16(0x5A82), S16(0xA57D), S16(0xA57D), S16(0x5A82), S16(0x5A82), S16(0xA57D), S16(0xA57D), S16(0x5A82),
    S16(0x471C), S16(0x8275), S16(0x18F8), S16(0x6A6D), S16(0x9592), S16(0xE707), S16(0x7D8A), S16(0xB8E3),
    S16(0x30FB), S16(0x89BE), S16(0x7641), S16(0xCF04), S16(0xCF04), S16(0x7641), S16(0x89BE), S16(0x30FB),
    S16(0x18F8), S16(0xB8E3), S16(0x6A6D), S16(0x8275), S16(0x7D8A), S16(0x9592), S16(0x471C), S16(0xE707),
};
#undef S16

/* Divide by 2^n with the module's rounding convention (see top of file).
   Written without relying on >> of negative ints (implementation-defined). */
static int div_pow2(int v, int n)
{
#ifdef MDEC_ROUND_TRUNCATE
    return v >= 0 ? (int)((unsigned int)v >> n) : -(int)((unsigned int)(-v) >> n);
#else
    return v >= 0 ? (int)((unsigned int)v >> n) : -(int)(((unsigned int)(-(v + 1)) >> n) + 1u);
#endif
}

/* Arithmetic shift right (floor), independent of MDEC_ROUND_TRUNCATE: used
   for the scale table, where psx-spx says the hardware keeps the upper 13 bits. */
static int asr(int v, int n)
{
    return v >= 0 ? (int)((unsigned int)v >> n) : -(int)(((unsigned int)(-(v + 1)) >> n) + 1u);
}

static int clamp(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static int signed10(unsigned int n)
{
    int v = (int)(n & 0x3FFu);
    return (v & 0x200) ? v - 0x400 : v;
}

void mdec_init(MdecState *s)
{
    memset(s, 0, sizeof(*s));
}

void mdec_set_quant(MdecState *s, const unsigned char *luma64, const unsigned char *chroma64)
{
    memcpy(s->qt_luma, luma64, 64);
    if (chroma64)
        memcpy(s->qt_chroma, chroma64, 64);
}

void mdec_set_scale(MdecState *s, const short *scale64)
{
    memcpy(s->scale, scale64, sizeof(s->scale));
}

void mdec_load_default_tables(MdecState *s)
{
    mdec_set_quant(s, mdec_default_quant, mdec_default_quant);
    mdec_set_scale(s, mdec_default_scale);
}

/* real_idct_core (psx-spx): two passes of dst[x+y*8] = sum_z src[y+z*8] *
   (scale[x+z*8]/8), each rounded with (sum+0FFFh)/2000h. Each pass works down
   the columns and writes transposed, so two passes give a row-major result.
   psx-spx documents no saturation between passes or after the IDCT; the
   output range is limited later (y_to_mono 9-bit wrap, yuv_to_rgb clamp).
   Range: |src| <= 400h, |scale/8| <= 0FB1h, so a pass-1 sum is < 2^25 and
   the pass-2 input < 1000h, so a pass-2 sum is < 2^27: int is enough. */
void mdec_idct(const short *scale64, int *blk64)
{
    int tmp[64];
    int sc[64];
    int *src = blk64, *dst = tmp;
    int pass, x, y, z, i;

    for (i = 0; i < 64; i++)
        sc[i] = asr(scale64[i], 3); /* "uses only the upper 13bit" */

    for (pass = 0; pass < 2; pass++) {
        for (x = 0; x < 8; x++) {
            for (y = 0; y < 8; y++) {
                int sum = 0;
                for (z = 0; z < 8; z++)
                    sum += src[y + z * 8] * sc[x + z * 8];
                dst[x + y * 8] = div_pow2(sum + 0xFFF, 13);
            }
        }
        src = dst;
        dst = (dst == tmp) ? blk64 : tmp;
    }
    /* After two passes the result is back in blk64 (src == blk64). */
}

/* yuv_to_rgb for one pixel. psx-spx gives the formula in floating point and
   says the exact fixed-point resolution is unknown:
       G = -0.3437*Cb - 0.7143*Cr,  R = 1.402*Cr,  B = 1.772*Cb
       R,G,B = MinMax(-128, 127, Y + term); unsigned: xor 80h
   We use those constants in 16.16 fixed point and round each chroma term to
   the nearest integer (ties up) before adding Y. For |Cb|,|Cr| <= 2000 this is
   round() of the float formula except within 0.015 of a .5 tie. psx-spx's
   "probably also some 9bit limit" is not applied (not documented). */
#define K_RCR 91881  /* 1.402  * 65536 */
#define K_GCB 22525  /* 0.3437 * 65536 */
#define K_GCR 46812  /* 0.7143 * 65536 */
#define K_BCB 116130 /* 1.772  * 65536 */

unsigned int mdec_yuv_to_rgb24(int y, int cb, int cr, int is_signed)
{
    int r = y + asr(K_RCR * cr + 0x8000, 16);
    int g = y + asr(-K_GCB * cb - K_GCR * cr + 0x8000, 16);
    int b = y + asr(K_BCB * cb + 0x8000, 16);
    unsigned int out;

    r = clamp(r, -128, 127);
    g = clamp(g, -128, 127);
    b = clamp(b, -128, 127);
    out = ((unsigned int)r & 0xFFu) | (((unsigned int)g & 0xFFu) << 8) | (((unsigned int)b & 0xFFu) << 16);
    if (!is_signed)
        out ^= 0x808080u;
    return out;
}

/* 15-bit output: psx-spx documents no rounding for it, so each 8-bit
   component (after the signed/unsigned step) keeps its upper 5 bits. */
unsigned short mdec_rgb24_to_15(unsigned int bgr, int stp)
{
    unsigned int r = (bgr >> 3) & 0x1Fu;
    unsigned int g = (bgr >> 11) & 0x1Fu;
    unsigned int b = (bgr >> 19) & 0x1Fu;
    return (unsigned short)(r | (g << 5) | (b << 10) | (stp ? 0x8000u : 0u));
}

/* y_to_mono (psx-spx): Y AND 1FFh (signed 9-bit wrap), clamp to -128..127,
   unsigned: xor 80h. */
unsigned char mdec_y_to_mono(int y, int is_signed)
{
    int v = y & 0x1FF;
    if (v & 0x100)
        v -= 0x200;
    v = clamp(v, -128, 127);
    if (!is_signed)
        v ^= 0x80;
    return (unsigned char)(v & 0xFF);
}

void mdec_begin(MdecState *s, const unsigned int *cmd)
{
    unsigned int w = cmd[0];
    unsigned int op = (w >> 29) & 7u;
    int i;

    /* All commands copy bits 25-28 to the status (psx-spx MDEC Commands). */
    s->depth = (int)((w >> 27) & 3u);
    s->is_signed = (int)((w >> 26) & 1u);
    s->stp = (int)((w >> 25) & 1u);

    switch (op) {
    case 1: /* decode macroblocks */
        s->in = cmd + 1;
        s->in_halfwords = (w & 0xFFFFu) * 2u;
        s->in_pos = 0;
        s->active = 1;
        s->mb_count = 0;
        s->out_len = s->out_pos = 0;
        break;
    case 2: /* set quant table(s): bytes little-endian within the words */
        for (i = 0; i < 64; i++)
            s->qt_luma[i] = (unsigned char)(cmd[1 + i / 4] >> (8 * (i & 3)));
        if (w & 1u)
            for (i = 0; i < 64; i++)
                s->qt_chroma[i] = (unsigned char)(cmd[17 + i / 4] >> (8 * (i & 3)));
        break;
    case 3: /* set scale table: halfwords little-endian within the words */
        for (i = 0; i < 64; i++) {
            unsigned int h = (cmd[1 + i / 2] >> (16 * (i & 1))) & 0xFFFFu;
            s->scale[i] = (short)(h > 0x7FFFu ? (int)h - 0x10000 : (int)h);
        }
        break;
    default: /* MDEC(0), MDEC(4..7): no function */
        break;
    }
}

static unsigned int in_hw(const MdecState *s, unsigned int i)
{
    return (s->in[i >> 1] >> (16 * (i & 1u))) & 0xFFFFu;
}

/* rl_decode_block (psx-spx), followed by real_idct_core.
   Returns 0 if only FE00h padding (or nothing) is left before the block.
   Deviations from the literal pseudocode, both from psx-spx's own text:
   - After the entry for k=63 the block ends without reading another halfword
     ("EOB isn't required if the block was already fully defined"); a
     trailing FE00h is then skipped as padding at the next block start.
   - If the input ends inside a block, the block ends there (hardware would
     wait for more input; LIBPRESS always sends complete blocks). */
static int rl_decode_block(MdecState *s, const unsigned char *qt, int *blk)
{
    unsigned int n;
    int q, k, val;

    memset(blk, 0, 64 * sizeof(int));
    do {
        if (s->in_pos >= s->in_halfwords)
            return 0;
        n = in_hw(s, s->in_pos++);
    } while (n == 0xFE00u);

    q = (int)((n >> 10) & 0x3Fu);
    k = 0;
    val = signed10(n) * qt[0]; /* DC: no q_scale/8 */
    for (;;) {
        if (q == 0)
            val = signed10(n) * 2; /* special mode without qt[k] */
        val = clamp(val, -0x400, 0x3FF); /* signed 11-bit */
        if (q > 0)
            blk[mdec_zagzig[k]] = val;
        else
            blk[k] = val; /* q=0: stored without zigzag */
        if (k == 63 || s->in_pos >= s->in_halfwords)
            break;
        n = in_hw(s, s->in_pos++);
        k += (int)((n >> 10) & 0x3Fu) + 1; /* FE00h: run 63 -> k > 63 */
        if (k > 63)
            break;
        val = div_pow2(signed10(n) * qt[k] * q + 4, 3);
    }
    mdec_idct(s->scale, blk);
    return 1;
}

static void pack_bytes(unsigned int *out, const unsigned char *b, unsigned int nbytes)
{
    unsigned int i;
    for (i = 0; i < nbytes; i += 4)
        out[i / 4] = (unsigned int)b[i] | ((unsigned int)b[i + 1] << 8) |
                     ((unsigned int)b[i + 2] << 16) | ((unsigned int)b[i + 3] << 24);
}

/* Decode the next macroblock into s->out. Returns 0 at the end of input. */
static int decode_macroblock(MdecState *s)
{
    int cr[64], cb[64], yb[64];
    unsigned char bytes[768];
    int blkno, x, y;

    s->out_len = s->out_pos = 0;
    if (!s->active)
        return 0;

    if (s->depth == MDEC_DEPTH_24BIT || s->depth == MDEC_DEPTH_15BIT) {
        unsigned int px[256];
        if (!rl_decode_block(s, s->qt_chroma, cr) || !rl_decode_block(s, s->qt_chroma, cb)) {
            s->active = 0; /* end of input (or a truncated macroblock: dropped) */
            return 0;
        }
        for (blkno = 0; blkno < 4; blkno++) {
            int xx = (blkno & 1) * 8, yy = (blkno >> 1) * 8;
            if (!rl_decode_block(s, s->qt_luma, yb)) {
                s->active = 0;
                return 0;
            }
            /* yuv_to_rgb(xx,yy): chroma is 8x8 for the 16x16 macroblock,
               upsampled by repeating each sample 2x2. */
            for (y = 0; y < 8; y++)
                for (x = 0; x < 8; x++) {
                    int c = (x + xx) / 2 + ((y + yy) / 2) * 8;
                    px[(x + xx) + (y + yy) * 16] =
                        mdec_yuv_to_rgb24(yb[x + y * 8], cb[c], cr[c], s->is_signed);
                }
        }
        if (s->depth == MDEC_DEPTH_24BIT) {
            for (x = 0; x < 256; x++) {
                bytes[x * 3 + 0] = (unsigned char)(px[x] & 0xFFu);
                bytes[x * 3 + 1] = (unsigned char)((px[x] >> 8) & 0xFFu);
                bytes[x * 3 + 2] = (unsigned char)((px[x] >> 16) & 0xFFu);
            }
            pack_bytes(s->out, bytes, 768);
            s->out_len = 192;
        } else {
            for (x = 0; x < 256; x += 2)
                s->out[x / 2] = (unsigned int)mdec_rgb24_to_15(px[x], s->stp) |
                                ((unsigned int)mdec_rgb24_to_15(px[x + 1], s->stp) << 16);
            s->out_len = 128;
        }
    } else {
        /* Monochrome: one 8x8 Y block per macroblock, output as an 8x8 bitmap. */
        if (!rl_decode_block(s, s->qt_luma, yb)) {
            s->active = 0;
            return 0;
        }
        if (s->depth == MDEC_DEPTH_8BIT) {
            for (x = 0; x < 64; x++)
                bytes[x] = mdec_y_to_mono(yb[x], s->is_signed);
            pack_bytes(s->out, bytes, 64);
            s->out_len = 16;
        } else {
            /* 4-bit: upper nibble of the 8-bit value, first pixel in the low
               nibble (PS1 4bpp texture order; psx-spx does not spell it out). */
            for (x = 0; x < 64; x += 2) {
                unsigned int a = mdec_y_to_mono(yb[x], s->is_signed) >> 4;
                unsigned int b = mdec_y_to_mono(yb[x + 1], s->is_signed) >> 4;
                bytes[x / 2] = (unsigned char)(a | (b << 4));
            }
            pack_bytes(s->out, bytes, 32);
            s->out_len = 8;
        }
    }
    s->mb_count++;
    return 1;
}

unsigned int mdec_read(MdecState *s, unsigned int *out, unsigned int words)
{
    unsigned int n = 0;
    while (n < words) {
        unsigned int avail, take;
        if (s->out_pos >= s->out_len && !decode_macroblock(s))
            break;
        avail = s->out_len - s->out_pos;
        take = words - n < avail ? words - n : avail;
        memcpy(out + n, s->out + s->out_pos, take * sizeof(unsigned int));
        s->out_pos += take;
        n += take;
    }
    return n;
}

int mdec_done(const MdecState *s)
{
    unsigned int i;
    if (s->out_pos < s->out_len)
        return 0;
    if (!s->active)
        return 1;
    for (i = s->in_pos; i < s->in_halfwords; i++)
        if (in_hw(s, i) != 0xFE00u)
            return 0;
    return 1;
}
