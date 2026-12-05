/*
 * vlc.c - DecDCTvlc: BS v1/v2/v3 bitstream -> MDEC(1) run-level buffer.
 *
 * Written from psx-spx "CDROM File Video STR Streaming and BS Picture
 * Compression (Sony)" and the chapters it links: "BS Compression Headers"
 * (v1/v2/v3 header), "BS Compression DC Values" (DC v1/v2, DC v3), "BS
 * Compression AC Values" (Huffman codes for AC values BS v1/v2/v3/iki).
 *
 * Bit order (psx-spx "BS Files"): the bitstream is a sequence of 16-bit
 * little-endian halfwords, first bit in bit 15 of the first halfword.
 */
#include "mdec.h"

typedef struct {
    const unsigned int *bs;
    unsigned int nhw;     /* halfwords available (0xFFFFFFFF = unbounded) */
    unsigned int pos;     /* bit position, counted from the start of bs */
    int overrun;
} BitReader;

static unsigned int bs_hw(BitReader *b, unsigned int i)
{
    if (i >= b->nhw) {
        b->overrun = 1;
        return 0;
    }
    return (b->bs[i >> 1] >> (16 * (i & 1u))) & 0xFFFFu;
}

/* Read n (<= 16) bits MSB first. Reads exactly the halfwords that hold them,
   so a code at the very end of the buffer never touches memory past it. */
static unsigned int get_bits(BitReader *b, int n)
{
    unsigned int v = 0;
    while (n-- > 0) {
        unsigned int h = bs_hw(b, b->pos >> 4);
        v = (v << 1) | ((h >> (15 - (b->pos & 15u))) & 1u);
        b->pos++;
    }
    return v;
}

static unsigned int peek_bits(BitReader *b, int n)
{
    unsigned int save = b->pos;
    int save_ov = b->overrun;
    unsigned int v = get_bits(b, n);
    b->pos = save;
    b->overrun = save_ov; /* a peek past the end is not an error by itself */
    return v;
}

/* AC code tables (psx-spx "Huffman codes for AC values BS v1/v2/v3/iki"),
   indexed by the "x" bits; all of these are followed by the sign bit s. */
static const unsigned short ac_00100[8] = {0x3401, 0x0006, 0x3001, 0x2C01, 0x0C02, 0x0403, 0x0005, 0x2801};
static const unsigned short ac_0001[4] = {0x1C01, 0x1801, 0x0402, 0x1401};
static const unsigned short ac_00001[4] = {0x0802, 0x2401, 0x0004, 0x2001};
static const unsigned short ac_lz6[8] = {0x4001, 0x1402, 0x0007, 0x0803, 0x0404, 0x3C01, 0x3801, 0x1002};
static const unsigned short ac_lz7_11[5][16] = {
    /* 00000001xxxxs */
    {0x000B, 0x2002, 0x1003, 0x000A, 0x0804, 0x1C02, 0x5401, 0x5001,
     0x0009, 0x4C01, 0x4801, 0x0405, 0x0C03, 0x0008, 0x1802, 0x4401},
    /* 000000001xxxxs */
    {0x2802, 0x2402, 0x1403, 0x0C04, 0x0805, 0x0407, 0x0406, 0x000F,
     0x000E, 0x000D, 0x000C, 0x6801, 0x6401, 0x6001, 0x5C01, 0x5801},
    /* 0000000001xxxxs */
    {0x001F, 0x001E, 0x001D, 0x001C, 0x001B, 0x001A, 0x0019, 0x0018,
     0x0017, 0x0016, 0x0015, 0x0014, 0x0013, 0x0012, 0x0011, 0x0010},
    /* 00000000001xxxxs */
    {0x0028, 0x0027, 0x0026, 0x0025, 0x0024, 0x0023, 0x0022, 0x0021,
     0x0020, 0x040E, 0x040D, 0x040C, 0x040B, 0x040A, 0x0409, 0x0408},
    /* 000000000001xxxxs */
    {0x0412, 0x0411, 0x0410, 0x040F, 0x1803, 0x4002, 0x3C02, 0x3802,
     0x3402, 0x3002, 0x2C02, 0x7C01, 0x7801, 0x7401, 0x7001, 0x6C01},
};

#define AC_INVALID 0xFFFFFFFFu

/* Decode one AC code. Returns the 16-bit MDEC value (0xFE00 for EOB) or
   AC_INVALID. The tree is walked by the number of leading zeros. */
static unsigned int decode_ac(BitReader *b)
{
    unsigned int v;
    int lz = 0;

    while (lz < 12 && get_bits(b, 1) == 0)
        lz++;
    switch (lz) {
    case 0: /* 1... */
        if (get_bits(b, 1) == 0)
            return 0xFE00u; /* 10: EOB */
        v = 0x0001;         /* 11s */
        break;
    case 1: /* 01... */
        if (get_bits(b, 1))
            v = 0x0401; /* 011s */
        else
            v = get_bits(b, 1) ? 0x0801 : 0x0002; /* 010xs */
        break;
    case 2: /* 001... */
        if (get_bits(b, 1))
            v = get_bits(b, 1) ? 0x0C01 : 0x1001; /* 0011xs */
        else if (get_bits(b, 1))
            v = 0x0003; /* 00101s */
        else
            v = ac_00100[get_bits(b, 3)]; /* 00100xxxs */
        break;
    case 3:
        v = ac_0001[get_bits(b, 2)]; /* 0001xxs */
        break;
    case 4:
        v = ac_00001[get_bits(b, 2)]; /* 00001xxs */
        break;
    case 5:
        /* 000001 + raw 16-bit MDEC value, no sign bit. v1 streams contain
           "nonsense" escapes with level 0; they are passed through as is
           (the MDEC just skips run+1 entries and stores a zero). */
        return get_bits(b, 16);
    case 6:
        v = ac_lz6[get_bits(b, 3)]; /* 0000001xxxs */
        break;
    case 7: case 8: case 9: case 10: case 11:
        v = ac_lz7_11[lz - 7][get_bits(b, 4)];
        break;
    default: /* 000000000000: unused */
        return AC_INVALID;
    }
    if (get_bits(b, 1)) /* s=1: negate the level in the low 10 bits */
        v = (v & 0xFC00u) | ((0x400u - (v & 0x3FFu)) & 0x3FFu);
    return v;
}

/* DC v3 (psx-spx "DC v3"): Huffman-coded size, then size bits giving the
   offset (MPEG-1 style: top bit 0 means negative), times 4.
   Chroma: 00=0 01=1 10=2 110=3 1110=4 11110=5 111110=6 1111110=7 11111110=8
   Luma:   100=0 00=1 01=2 101=3 110=4 1110=5 11110=6 111110=7 1111110=8
   Returns 0 on success. */
static int decode_dc_v3(BitReader *b, int chroma, int *diff)
{
    int size, ones = 0;
    unsigned int two = get_bits(b, 2), v;

    if (chroma) {
        if (two < 3)
            size = (int)two;
        else {
            while (ones < 6 && get_bits(b, 1))
                ones++;
            if (ones >= 6)
                return 1; /* 111111110 etc: unused */
            size = 3 + ones;
        }
    } else {
        if (two == 0)
            size = 1;
        else if (two == 1)
            size = 2;
        else if (two == 2)
            size = get_bits(b, 1) ? 3 : 0;
        else {
            while (ones < 5 && get_bits(b, 1))
                ones++;
            if (ones >= 5)
                return 1; /* 11111110: unused */
            size = 4 + ones;
        }
    }
    if (size == 0) {
        *diff = 0;
        return 0;
    }
    v = get_bits(b, size);
    if (v >> (size - 1))
        *diff = (int)v;
    else
        *diff = (int)v - (1 << size) + 1;
    *diff *= 4;
    return 0;
}

typedef struct {
    unsigned int *out;
    unsigned int limit_hw; /* halfwords the header allows */
    unsigned int max_hw;   /* halfwords that fit in out */
    unsigned int n;        /* halfwords written */
} RlWriter;

static int put_hw(RlWriter *w, unsigned int v)
{
    unsigned int word;
    if (w->n >= w->max_hw)
        return MDEC_VLC_ERR_OVERFLOW;
    if (w->n >= w->limit_hw)
        return MDEC_VLC_ERR_SIZE;
    word = 1 + w->n / 2;
    if (w->n & 1u)
        w->out[word] = (w->out[word] & 0xFFFFu) | (v << 16);
    else
        w->out[word] = v & 0xFFFFu;
    w->n++;
    return MDEC_VLC_OK;
}

static int sext10(int v)
{
    v &= 0x3FF;
    return (v & 0x200) ? v - 0x400 : v;
}

int mdec_vlc_n(const unsigned int *bs, unsigned int bs_words, unsigned int *out,
               unsigned int max_words)
{
    BitReader b;
    RlWriter w;
    unsigned int size_words, quant, version;
    int dc_acc[3] = {0, 0, 0}; /* v3 predictors: Cr, Cb, Y */
    int err, blk;

    if (bs_words < 2 || max_words < 1)
        return bs_words < 2 ? MDEC_VLC_ERR_EOF : MDEC_VLC_ERR_OVERFLOW;

    /* psx-spx "BS v1/v2/v3 header": [0] MDEC size/4 (rounded to 80h/4
       bytes), [2] 3800h, [4] quant (0..3Fh), [6] version. The first word
       doubles as the MDEC(1) command (3800h << 16 = decode, 15-bit depth,
       parameter count = size), and LIBPRESS copies it to out[0]. */
    size_words = bs[0] & 0xFFFFu;
    quant = bs[1] & 0x3Fu;
    version = (bs[1] >> 16) & 0xFFFFu;
    if (((bs[0] >> 16) & 0xFFFFu) != 0x3800u || version < 1 || version > 3)
        return MDEC_VLC_ERR_HEADER;
    if (max_words < 1 + size_words)
        return MDEC_VLC_ERR_OVERFLOW;
    out[0] = bs[0];

    b.bs = bs;
    b.nhw = bs_words > 0x7FFFFFFFu ? 0xFFFFFFFFu : bs_words * 2u;
    b.pos = 4 * 16; /* bitstream starts after the 8-byte header */
    b.overrun = 0;
    w.out = out;
    w.limit_hw = size_words * 2u;
    w.max_hw = (max_words - 1u) * 2u;
    w.n = 0;

    for (;;) {
        for (blk = 0; blk < 6; blk++) {
            unsigned int dc;
            /* End of frame: DC 1FFh (v1/v2) or 1111111111 (v3), in place of
               Cr. psx-spx says it comes in place of Cr; anywhere else it
               would leave a partial macroblock, which we report. */
            if (peek_bits(&b, 10) == 0x3FFu && version == 3) {
                if (blk != 0)
                    return MDEC_VLC_ERR_EOF;
                goto end_of_frame;
            }
            if (version < 3) {
                dc = get_bits(&b, 10);
                if (dc == 0x1FFu) {
                    if (blk != 0)
                        return MDEC_VLC_ERR_EOF;
                    goto end_of_frame;
                }
            } else {
                int diff, p = blk < 2 ? blk : 2;
                int bad = decode_dc_v3(&b, blk < 2, &diff);
                if (b.overrun)
                    return MDEC_VLC_ERR_EOF;
                if (bad)
                    return MDEC_VLC_ERR_CODE;
                /* "newer version": Quant*400h + (DC AND 3FFh). For DCs within
                   the 10-bit range this equals the "older version" formula,
                   so both decoder generations agree on valid streams. */
                dc_acc[p] = sext10(dc_acc[p] + diff);
                dc = (unsigned int)dc_acc[p] & 0x3FFu;
            }
            if (b.overrun)
                return MDEC_VLC_ERR_EOF;
            if ((err = put_hw(&w, (quant << 10) | dc)) != MDEC_VLC_OK)
                return err;
            for (;;) {
                unsigned int v = decode_ac(&b);
                if (b.overrun)
                    return MDEC_VLC_ERR_EOF;
                if (v == AC_INVALID)
                    return MDEC_VLC_ERR_CODE;
                if ((err = put_hw(&w, v)) != MDEC_VLC_OK)
                    return err;
                if (v == 0xFE00u) /* EOB (or an escaped FE00h, same to the MDEC) */
                    break;
            }
        }
    }

end_of_frame:
    /* Pad to the header's word count with FE00h, which the MDEC skips
       between blocks; the count is a multiple of 20h words, the DMA0 block
       size (psx-spx "BS Compression Headers", "MDEC I/O Ports: DMA"). */
    while (w.n < w.limit_hw)
        if ((err = put_hw(&w, 0xFE00u)) != MDEC_VLC_OK)
            return err;
    return MDEC_VLC_OK;
}

int mdec_vlc(const unsigned int *bs, unsigned int *out, unsigned int max_words)
{
    return mdec_vlc_n(bs, 0xFFFFFFFFu, out, max_words);
}
