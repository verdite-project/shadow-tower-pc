/*
 * XA ADPCM decoder tests (port/movie/xa_adpcm.c) against values worked by hand
 * from psx-spx's description ("CDROM XA Audio ADPCM Compression").
 */
#include <stdio.h>
#include <string.h>

#include "../xa_adpcm.h"

static int failures;

#define CHECK(cond, ...)                                                                           \
    do {                                                                                           \
        if (!(cond)) {                                                                             \
            printf("FAIL %s:%d: ", __FILE__, __LINE__);                                            \
            printf(__VA_ARGS__);                                                                   \
            printf("\n");                                                                          \
            failures++;                                                                            \
        }                                                                                          \
    } while (0)

static unsigned char sector[2304];
static short out[XA_SECTOR_MAX_SAMPLES];

/* sets 4-bit sample j of unit u in group g */
static void put4(int g, int u, int j, int nibble) {
    unsigned char *b = &sector[g * 128 + 16 + 4 * j + u / 2];

    if (u & 1) {
        *b = (unsigned char)((*b & 0x0f) | (nibble << 4));
    } else {
        *b = (unsigned char)((*b & 0xf0) | (nibble & 0x0f));
    }
}

static void header(int g, int u, int shift, int filter) {
    sector[g * 128 + 4 + u] = (unsigned char)(shift | filter << 4);
}

int main(void) {
    XaDecoder d;
    int frames, rate, ch, j;

    /* mono 4-bit 37.8 kHz, filter 0: sample = nibble << 12 >> shift */
    memset(sector, 0, sizeof(sector));
    header(0, 0, 0, 0);
    put4(0, 0, 0, 7);
    put4(0, 0, 1, 8); /* -8 */
    put4(0, 0, 2, 0xf); /* -1 */
    header(0, 1, 12, 0);
    put4(0, 1, 0, 7); /* 7 << 12 >> 12 = 7 */
    put4(0, 1, 1, 0xf); /* -1 */
    header(0, 2, 13, 0); /* shift 13..15 act as 9 */
    put4(0, 2, 0, 1); /* 4096 >> 9 = 8 */
    xa_reset(&d);
    frames = xa_decode_sector(&d, sector, 0x00, out, &rate, &ch);
    CHECK(frames == 18 * 8 * 28 && rate == 37800 && ch == 1, "format %d %d %d", frames, rate, ch);
    CHECK(out[0] == 28672, "out0 %d", out[0]);
    CHECK(out[1] == -32768, "out1 %d", out[1]);
    CHECK(out[2] == -4096, "out2 %d", out[2]);
    CHECK(out[28] == 7, "unit1 s0 %d", out[28]);
    CHECK(out[29] == -1, "unit1 s1 %d (arithmetic shift)", out[29]);
    CHECK(out[56] == 8, "shift 13 as 9: %d", out[56]);

    /* filter 1 (K0 = 60): one impulse decays by 60/64 per sample, rounded:
     * s1 = (4096 * 60 + 32) >> 6 = 3840, s2 = (3840 * 60 + 32) >> 6 = 3600 */
    memset(sector, 0, sizeof(sector));
    header(0, 0, 0, 1);
    put4(0, 0, 0, 1);
    xa_reset(&d);
    xa_decode_sector(&d, sector, 0x00, out, &rate, &ch);
    CHECK(out[0] == 4096 && out[1] == 3840 && out[2] == 3600, "filter1 %d %d %d", out[0], out[1], out[2]);

    /* filter 2 (115, -52): s0 = 4096; s1 = (4096*115 + 32) >> 6 = 7360;
     * s2 = (7360*115 - 4096*52 + 32) >> 6 = (846400 - 212992 + 32) >> 6 = 9897 */
    memset(sector, 0, sizeof(sector));
    header(0, 0, 0, 2);
    put4(0, 0, 0, 1);
    xa_reset(&d);
    xa_decode_sector(&d, sector, 0x00, out, &rate, &ch);
    CHECK(out[1] == 7360 && out[2] == 9897, "filter2 %d %d", out[1], out[2]);

    /* clamping: filter 3 on a run of 7s at shift 0 saturates at 32767 */
    memset(sector, 0, sizeof(sector));
    header(0, 0, 0, 3);
    for (j = 0; j < 28; j++) {
        put4(0, 0, j, 7);
    }
    xa_reset(&d);
    xa_decode_sector(&d, sector, 0x00, out, &rate, &ch);
    CHECK(out[27] == 32767, "clamp %d", out[27]);

    /* stereo 18.9 kHz: even units left, odd right; history kept per channel */
    memset(sector, 0, sizeof(sector));
    header(0, 0, 0, 0);
    header(0, 1, 0, 1);
    put4(0, 0, 0, 2); /* L: 8192 */
    put4(0, 1, 0, 1); /* R: 4096, then decays with filter 1 */
    xa_reset(&d);
    frames = xa_decode_sector(&d, sector, 0x05, out, &rate, &ch);
    CHECK(frames == 18 * 4 * 28 && rate == 18900 && ch == 2, "stereo format %d %d %d", frames, rate, ch);
    CHECK(out[0] == 8192 && out[1] == 4096 && out[2] == 0 && out[3] == 3840, "stereo %d %d %d %d", out[0],
        out[1], out[2], out[3]);

    /* 8-bit mono: 4 units per group, the byte in bits 8-15 */
    memset(sector, 0, sizeof(sector));
    sector[4 + 1] = 4; /* unit 1: shift 4 */
    sector[16 + 1] = 0x80; /* -128 << 8 >> 4 = -2048 */
    xa_reset(&d);
    frames = xa_decode_sector(&d, sector, 0x10, out, &rate, &ch);
    CHECK(frames == 18 * 4 * 28, "8-bit frames %d", frames);
    CHECK(out[28] == -2048, "8-bit %d", out[28]);

    /* the history carries into the next sector */
    memset(sector, 0, sizeof(sector));
    header(0, 0, 0, 1);
    put4(0, 0, 0, 1);
    xa_reset(&d);
    xa_decode_sector(&d, sector, 0x00, out, &rate, &ch);
    /* the last unit of the sector ends the decay; a zero sector with filter 1 continues it */
    {
        short last = out[18 * 8 * 28 - 1];
        int expect;

        memset(sector, 0, sizeof(sector));
        header(0, 0, 0, 1);
        xa_decode_sector(&d, sector, 0x00, out, &rate, &ch);
        expect = (last * 60 + 32) >> 6;
        CHECK(out[0] == expect, "history %d, expected %d", out[0], expect);
    }

    printf("%s: %d failures\n", failures ? "FAIL" : "ok", failures);
    return failures != 0;
}
