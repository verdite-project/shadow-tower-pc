/*
 * mdec.h - PS1 MDEC (macroblock decoder) and BS bitstream (DecDCTvlc) decoder.
 *
 * Written from psx-spx: "Macroblock Decoder (MDEC)" (commands, decompression
 * pseudocode, data format) and "CDROM File Video BS Compression ..." (BS
 * headers, DC values, AC Huffman codes). See README.md for the ambiguities.
 *
 * This header includes no system header on purpose: it is included by game
 * code compiled without host headers (on Linux with -Dlong=int). The API uses
 * only int / unsigned int / short / unsigned short / unsigned char, and int is
 * 32-bit on every target.
 */
#ifndef ST_MDEC_H
#define ST_MDEC_H

#ifdef __cplusplus
extern "C" {
#endif

/* Output depth, MDEC(1) command bits 27-28. */
#define MDEC_DEPTH_4BIT  0
#define MDEC_DEPTH_8BIT  1
#define MDEC_DEPTH_24BIT 2
#define MDEC_DEPTH_15BIT 3

/* Largest macroblock output: 16x16 pixels x 3 bytes = 768 bytes. */
#define MDEC_MB_MAX_WORDS 192

typedef struct MdecState {
    /* MDEC(2) tables, in the order they are sent to the hardware (zigzag order). */
    unsigned char qt_luma[64];
    unsigned char qt_chroma[64];
    /* MDEC(3) IDCT scale matrix (row = frequency, column = sample). */
    short scale[64];

    /* Current MDEC(1) command. */
    const unsigned int *in;      /* parameter words (the word after the command word) */
    unsigned int in_halfwords;   /* parameter count * 2 */
    unsigned int in_pos;         /* next run-level halfword to read */
    int depth;                   /* MDEC_DEPTH_* */
    int is_signed;               /* command bit 26 */
    int stp;                     /* command bit 25 (15-bit only) */
    int active;                  /* a decode command is running */
    unsigned int mb_count;       /* macroblocks decoded by this command so far */

    /* One decoded macroblock, delivered to mdec_read in any word counts. */
    unsigned int out[MDEC_MB_MAX_WORDS];
    unsigned int out_len;        /* words in out[] */
    unsigned int out_pos;        /* next word of out[] to deliver */
} MdecState;

/* Zero the state (tables all zero, no command). */
void mdec_init(MdecState *s);

/* MDEC(2): 64 unsigned bytes each, zigzag order. chroma64 may be 0 (luma only,
   as MDEC(2) with bit 0 clear). */
void mdec_set_quant(MdecState *s, const unsigned char *luma64, const unsigned char *chroma64);

/* MDEC(3): 64 signed halfwords. */
void mdec_set_scale(MdecState *s, const short *scale64);

/* The tables LIBPRESS uploads at DecDCTReset: default quant table for luma and
   chroma, standard IDCT scale table. */
void mdec_load_default_tables(MdecState *s);

/* Start a command. cmd[0] is the command word, cmd[1..] its parameter words.
   MDEC(1) starts a decode (parameter count = cmd[0] bits 0-15; the words are
   not copied, cmd must stay valid until the output has been read). MDEC(2) and
   MDEC(3) load the tables from cmd[1..] immediately. Others are ignored apart
   from latching the depth/signed/STP bits, as on hardware. */
void mdec_begin(MdecState *s, const unsigned int *cmd);

/* Read up to `words` output words as DMA1 delivers them (colour macroblocks
   already reordered to 16x16 raster). Returns the number of words written;
   fewer than asked means the command's input ran out. */
unsigned int mdec_read(MdecState *s, unsigned int *out, unsigned int words);

/* 1 if the running command can produce no more output. */
int mdec_done(const MdecState *s);

/* DecDCTvlc: decode one BS v1/v2/v3 frame into an MDEC(1) run-level buffer.
   out[0] = first word of the BS header (0x3800xxxx = MDEC(1) command, xxxx =
   parameter word count), then the run-level halfwords, padded with 0xFE00 to
   that count. Returns MDEC_VLC_OK or an MDEC_VLC_ERR_* code.
   mdec_vlc trusts the bitstream to end with an end-of-frame code;
   mdec_vlc_n also stops at the end of a bs buffer of bs_words words. */
#define MDEC_VLC_OK           0
#define MDEC_VLC_ERR_HEADER   1  /* id != 0x3800 or version not 1..3 */
#define MDEC_VLC_ERR_OVERFLOW 2  /* out (max_words) too small */
#define MDEC_VLC_ERR_SIZE     3  /* data larger than the header's word count */
#define MDEC_VLC_ERR_CODE     4  /* invalid Huffman code */
#define MDEC_VLC_ERR_EOF      5  /* end of frame mid-macroblock, or bitstream ran out */
int mdec_vlc(const unsigned int *bs, unsigned int *out, unsigned int max_words);
int mdec_vlc_n(const unsigned int *bs, unsigned int bs_words, unsigned int *out,
               unsigned int max_words);

/* Building blocks, exposed for the tests. */
/* real_idct_core on blk64 (row-major, row = vertical) in place. */
void mdec_idct(const short *scale64, int *blk64);
/* One pixel of yuv_to_rgb: returns 0x00BBGGRR (bytes R,G,B in memory order). */
unsigned int mdec_yuv_to_rgb24(int y, int cb, int cr, int is_signed);
/* 0x00BBGGRR -> BGR555 with bit 15 = stp. */
unsigned short mdec_rgb24_to_15(unsigned int bgr, int stp);
/* y_to_mono for one sample: 8-bit output. */
unsigned char mdec_y_to_mono(int y, int is_signed);

/* The default tables (see mdec.c for their sources). */
extern const unsigned char mdec_default_quant[64];
extern const short mdec_default_scale[64];
extern const unsigned char mdec_zigzag[64]; /* raster position -> zigzag index */
extern const unsigned char mdec_zagzig[64]; /* zigzag index -> raster position */

#ifdef __cplusplus
}
#endif

#endif /* ST_MDEC_H */
