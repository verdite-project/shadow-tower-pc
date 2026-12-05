/*
 * Checks a --dump-audio WAV (16-bit stereo 44,100 Hz) between two times: that it is sound, at a
 * level in a range, without clicks. The disc tests (CMakeLists.txt, frontend_*_audio) run it on the
 * boot movies, the title music and the opening text's XA.
 *
 * usage: st_wav_check FILE FROM_S TO_S MIN_RMS MAX_RMS
 *   every whole second in [FROM_S, TO_S) must have an RMS (left channel) of at least MIN_RMS / 4,
 *   the whole range an RMS in [MIN_RMS, MAX_RMS], and no click: a second difference over 15 times
 *   its average over the 512 samples around it (and over 400), which a gap, a drop or a jump in the
 *   sound is and music is not.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RATE 44100
#define WINDOW 512

int main(int argc, char **argv) {
    FILE *f;
    unsigned char h[44];
    long n, i, from, to;
    short *s;
    double *d2, sum = 0, rms, min_rms, max_rms;
    long last;
    int clicks = 0, bad_seconds = 0;

    if (argc != 6) {
        fprintf(stderr, "usage: st_wav_check FILE FROM_S TO_S MIN_RMS MAX_RMS\n");
        return 2;
    }
    f = fopen(argv[1], "rb");
    if (f == NULL || fread(h, 1, 44, f) != 44 || memcmp(h, "RIFF", 4) != 0) {
        fprintf(stderr, "%s: not a WAV file\n", argv[1]);
        return 2;
    }
    n = (long)(h[40] | h[41] << 8 | h[42] << 16 | (unsigned long)h[43] << 24) / 4;
    from = (long)(atof(argv[2]) * RATE);
    to = (long)(atof(argv[3]) * RATE);
    min_rms = atof(argv[4]);
    max_rms = atof(argv[5]);
    if (to > n || from < 2 || to - from < RATE) {
        fprintf(stderr, "%s: %.1f s of sound, %s..%s s asked\n", argv[1], (double)n / RATE, argv[2], argv[3]);
        return 1;
    }
    s = malloc(sizeof(short) * 2 * (size_t)n);
    d2 = malloc(sizeof(double) * (size_t)n);
    if (s == NULL || d2 == NULL || fread(s, 4, (size_t)n, f) != (size_t)n) {
        fprintf(stderr, "%s: short file\n", argv[1]);
        return 2;
    }
    fclose(f);
    for (i = 2; i < n; i++) {
        d2[i] = fabs((double)s[i * 2] - 2.0 * s[(i - 1) * 2] + s[(i - 2) * 2]);
    }
    d2[0] = d2[1] = 0;
    /* d2 becomes its running sum, for the average around each sample */
    for (i = 1; i < n; i++) {
        d2[i] += d2[i - 1];
    }
    for (i = from; i < to; i++) {
        long lo = i - WINDOW / 2 < 1 ? 1 : i - WINDOW / 2, hi = i + WINDOW / 2 >= n ? n - 1 : i + WINDOW / 2;
        double local = (d2[hi] - d2[lo]) / (double)(hi - lo) + 1;
        double here = d2[i] - d2[i - 1];

        sum += (double)s[i * 2] * s[i * 2];
        if (here > 400 && here > 15 * local) {
            if (clicks < 10) {
                printf("click at %.4f s: second difference %.0f, around it %.0f\n", (double)i / RATE, here, local);
            }
            clicks++;
            last = i;
            while (i + 1 < to && i + 1 - last < 50) { /* one click */
                i++;
                sum += (double)s[i * 2] * s[i * 2];
            }
        }
    }
    for (i = from; i + RATE <= to; i += RATE) {
        double ss = 0;
        long k;

        for (k = i; k < i + RATE; k++) {
            ss += (double)s[k * 2] * s[k * 2];
        }
        if (sqrt(ss / RATE) < min_rms / 4) {
            printf("near silence at %.0f s: rms %.0f\n", (double)i / RATE, sqrt(ss / RATE));
            bad_seconds++;
        }
    }
    rms = sqrt(sum / (double)(to - from));
    printf("%s %s..%s s: rms %.0f (expected %.0f..%.0f), %d clicks, %d near-silent seconds\n", argv[1], argv[2],
           argv[3], rms, min_rms, max_rms, clicks, bad_seconds);
    free(s);
    free(d2);
    return (clicks == 0 && bad_seconds == 0 && rms >= min_rms && rms <= max_rms) ? 0 : 1;
}
