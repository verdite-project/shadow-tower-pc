/*
 * XA ADPCM decoding, from psx-spx ("CDROM XA Audio ADPCM Compression"):
 *
 * A sound group is 128 bytes: 16 header bytes, then 28 words of 4 bytes. In 4-bit
 * mode it holds 8 sound units; unit i's header is byte 4 + i (bytes 0-3 and 12-15
 * repeat headers, psx-spx), and its sample j is the low (even i) or high (odd i)
 * nibble of byte 16 + 4 * j + i / 2. In 8-bit mode there are 4 units, header byte
 * 4 + i, sample j is byte 16 + 4 * j + i. In stereo the even units are the left
 * channel and the odd ones the right.
 *
 * A header holds the shift (bits 0-3; 13-15 act as 9) and the filter (bits 4-5).
 * Each sample is sign-extended into the top of 16 bits, shifted right by the shift,
 * and the filter's prediction from the channel's two previous outputs added:
 *   s = (t << 12 >> shift) + (old * K0[f] + older * K1[f] + 32) / 64
 * clamped to 16 bits, with K0 = 0, 60, 115, 98 and K1 = 0, 0, -52, -55.
 */
#include "xa_adpcm.h"

static const int filter_k0[4] = { 0, 60, 115, 98 };
static const int filter_k1[4] = { 0, 0, -52, -55 };

void xa_reset(XaDecoder *d) {
    d->old[0] = d->old[1] = 0;
    d->older[0] = d->older[1] = 0;
}

static int clamp16(int v) {
    return v < -32768 ? -32768 : v > 32767 ? 32767 : v;
}

/* one sound unit of 28 samples into every `stride`-th entry of out */
static void decode_unit(XaDecoder *d, int ch, const unsigned char *group, int unit, int bits8,
    short *out, int stride) {
    unsigned char header = group[4 + unit];
    int shift = header & 0x0f;
    int filter = (header >> 4) & 3;
    int k0 = filter_k0[filter], k1 = filter_k1[filter];
    int j;

    if (shift > 12) {
        shift = 9;
    }
    for (j = 0; j < 28; j++) {
        int t, s;

        if (bits8) {
            t = (int)(signed char)group[16 + 4 * j + unit] * 256; /* the byte in bits 8-15 */
        } else {
            int nibble = (group[16 + 4 * j + unit / 2] >> ((unit & 1) * 4)) & 0x0f;

            t = (nibble ^ 8) - 8; /* sign-extended */
            t *= 4096; /* the nibble in bits 12-15 */
        }
        /* an arithmetic shift of the 16-bit value (division would round towards zero) */
        s = (t < 0 ? ~(~t >> shift) : t >> shift);
        s += (d->old[ch] * k0 + d->older[ch] * k1 + 32) >> 6;
        s = clamp16(s);
        d->older[ch] = d->old[ch];
        d->old[ch] = s;
        out[j * stride] = (short)s;
    }
}

int xa_decode_sector(XaDecoder *d, const unsigned char *data, unsigned char coding, short *out,
    int *rate, int *channels) {
    int stereo = (coding & 0x03) == 1;
    int bits8 = (coding & 0x30) == 0x10;
    int units = bits8 ? 4 : 8;
    int frames = 0;
    int g, u;

    *rate = (coding & 0x0c) == 0x04 ? 18900 : 37800;
    *channels = stereo ? 2 : 1;
    for (g = 0; g < 18; g++) {
        const unsigned char *group = data + g * 128;

        if (stereo) {
            /* unit pairs: 2u left, 2u + 1 right, 28 frames per pair */
            for (u = 0; u < units; u += 2) {
                decode_unit(d, 0, group, u, bits8, out + frames * 2, 2);
                decode_unit(d, 1, group, u + 1, bits8, out + frames * 2 + 1, 2);
                frames += 28;
            }
        } else {
            for (u = 0; u < units; u++) {
                decode_unit(d, 0, group, u, bits8, out + frames, 1);
                frames += 28;
            }
        }
    }
    return frames;
}
