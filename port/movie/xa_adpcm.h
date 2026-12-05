/*
 * XA ADPCM: the CD-ROM XA audio sectors (TITLE.XA, OPTXT.XA, the movies' sound,
 * ST's music and voices) decoded to 16-bit PCM, as the CD-ROM controller's decoder
 * does before the SPU mixes it in (psx-spx, "CDROM XA Audio ADPCM Compression").
 * Host code with no host headers in the interface.
 */
#ifndef PORT_XA_ADPCM_H
#define PORT_XA_ADPCM_H

/* one sector: 18 sound groups of 8 (4-bit) or 4 (8-bit) sound units of 28 samples */
#define XA_SECTOR_MAX_SAMPLES (18 * 8 * 28)

/* the decoder's history: the two previous output samples of each channel */
typedef struct {
    int old[2];
    int older[2];
} XaDecoder;

void xa_reset(XaDecoder *d);

/*
 * Decodes the 2304 data bytes of a form 2 audio sector (the 18 sound groups) with
 * the subheader's coding byte (bit 0 stereo, bit 2 18,900 Hz instead of 37,800,
 * bit 4 8-bit samples). Writes interleaved frames (L, R for stereo) to `out`, which
 * holds XA_SECTOR_MAX_SAMPLES; returns the frames written. *rate and *channels
 * receive the format.
 */
int xa_decode_sector(XaDecoder *d, const unsigned char *data, unsigned char coding, short *out,
    int *rate, int *channels);

#endif
