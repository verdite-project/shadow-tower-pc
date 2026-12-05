/*
 * port/audio tests: the periodic clicks of the first real-time run (docs/AUDIO.md, "Clocks").
 *
 * 1. XA through the SPU's CD input. A real-time CD read delivers the XA channel's sectors (one in
 *    eight, 2,016 stereo frames at 37,800 Hz each) on vblanks, and the SPU plays them at 737.24
 *    samples a vblank. Fed by the drive's clock (audio_cd_vblank_sectors) the stream never runs dry;
 *    fed at 150 sectors a second of 60000/1001 Hz vblanks (the old drive), it ran dry every 16
 *    vblanks (0.2675 s) and each gap was a click (still every few seconds with the stream's start
 *    delay, which only hides the drift for a while). A continuous sine goes through audio_stream_* and
 *    spu_render, and the output's sample-to-sample discontinuities are counted.
 * 2. The device. The vblanks are paced to the wall clock and the device plays by its own crystal.
 *    A simulated device (48 kHz, taking 10 ms buffers, its clock 0.1% off either way, the pacing
 *    jittering by up to 3 ms) plays the stream at the ratio rate.c sets: after the start, nothing
 *    may be dropped and the device may never run dry. The old fixed 200 ms queue, paced at
 *    59.94 Hz, dropped a whole vblank every 8.2 s, which the test also shows.
 */
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <spu.h>

#include "../audio.h"
#include "../rate.h"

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

/* port/host.h's, for audio.c */
unsigned int port_vblank_count;
void port_log(const char *format, ...) {
    va_list args;

    va_start(args, format);
    vprintf(format, args);
    va_end(args);
}

/* ---- 1. XA into the CD input ---------------------------------------------------------------- */

#define PI 3.14159265358979323846
#define XA_RATE 37800
#define XA_SECTOR_FRAMES 2016 /* a stereo 37,800 Hz sector */
#define XA_INTERLEAVE 8 /* the channel's sectors: one in eight (150 / 8 * 2016 = 37,800 a second) */
#define SINE_HZ 441.0
#define SINE_AMP 8000.0

typedef struct {
    int clicks;
    double first, period; /* the first click (s) and the median spacing */
    double rms;
} ClickReport;

static int cmp_double(const void *a, const void *b) {
    double x = *(const double *)a, y = *(const double *)b;

    return x < y ? -1 : x > y;
}

/* a discontinuity: the second difference far above what the sine can do (A * (2 pi f / fs)^2,
 * about 8 here); a gap to silence or a jump is thousands */
#define CLICK_D2 400

static ClickReport xa_run(int old_drive, int seconds) {
    static audio_s16 out[2 * 800];
    static double times[100000];
    audio_s16 pcm[2 * XA_SECTOR_FRAMES];
    ClickReport rep = { 0, 0, 0, 0 };
    audio_u64 credit = 0;
    unsigned int old_credit = 0;
    unsigned long long frac = 0, t = 0, src = 0;
    unsigned int sector = 0, vblank;
    int prev[2] = { 0, 0 }, have = 0, handle, i;
    double sum = 0;
    unsigned long long counted = 0;

    spu_reset();
    spu_write(SPU_CNT, 0xc001); /* on, unmuted, CD audio on: what CdInit leaves */
    spu_write(SPU_MVOLL, 0x3fff);
    spu_write(SPU_MVOLR, 0x3fff);
    spu_write(SPU_CDVOLL, 0x7fff);
    spu_write(SPU_CDVOLR, 0x7fff);
    handle = audio_stream_open(XA_RATE, 2);
    CHECK(handle >= 0, "no stream");
    for (vblank = 0; vblank < (unsigned int)(seconds * 59.826); vblank++) {
        unsigned int n, sectors;

        /* the drive (port/sdk/cd.c's real-time read) */
        if (old_drive) {
            old_credit += 150 * 1001;
            for (sectors = 0; old_credit >= 60000; sectors++) {
                old_credit -= 60000;
            }
        } else {
            sectors = audio_cd_vblank_sectors(&credit, 1);
        }
        while (sectors-- > 0) {
            if (sector++ % XA_INTERLEAVE == 0) {
                for (i = 0; i < XA_SECTOR_FRAMES; i++, src++) {
                    audio_s16 v = (audio_s16)lround(SINE_AMP * sin(2 * PI * SINE_HZ * (double)src / XA_RATE));

                    pcm[i * 2] = pcm[i * 2 + 1] = v;
                }
                audio_stream_push(handle, pcm, XA_SECTOR_FRAMES);
            }
        }
        /* the SPU's vblank (audio.c's audio_vblank) */
        frac += AUDIO_VBLANK_NUM;
        n = (unsigned int)(frac / AUDIO_VBLANK_DEN);
        frac %= AUDIO_VBLANK_DEN;
        spu_render(out, (int)n);
        for (i = 0; i < (int)n; i++, t++) {
            int s = out[i * 2];

            if (have >= 2 && t > SPU_RATE / 5) {
                int d2 = s - 2 * prev[1] + prev[0];

                if ((d2 < 0 ? -d2 : d2) > CLICK_D2 && rep.clicks < 100000) {
                    times[rep.clicks++] = (double)t / SPU_RATE;
                }
                sum += (double)s * s;
                counted++;
            }
            prev[0] = prev[1];
            prev[1] = s;
            have++;
        }
    }
    audio_stream_close(handle);
    rep.rms = counted ? sqrt(sum / (double)counted) : 0;
    if (rep.clicks > 0) {
        rep.first = times[0];
    }
    if (rep.clicks > 2) {
        static double gaps[100000];
        int k = 0;

        for (i = 1; i < rep.clicks; i++) {
            if (times[i] - times[i - 1] > 0.01) { /* one click is a few samples */
                gaps[k++] = times[i] - times[i - 1];
            }
        }
        if (k > 0) {
            qsort(gaps, (size_t)k, sizeof(double), cmp_double);
            rep.period = gaps[k / 2];
        }
    }
    return rep;
}

static void test_xa(void) {
    ClickReport old_rep = xa_run(1, 120);
    ClickReport rep = xa_run(0, 600);

    printf("XA, old drive pacing (60000/1001 Hz vblanks): %d clicks in 120 s, first at %.3f s, every %.4f s\n",
           old_rep.clicks, old_rep.first, old_rep.period);
    printf("XA, drive on the SPU's clock: %d clicks in 600 s, rms %.0f\n", rep.clicks, rep.rms);
    /* the old drive still runs the stream dry: its sectors come 0.19% slower than the SPU plays
     * them, so the start delay's margin is used up after some seconds and the stream runs dry
     * again and again (without the start delay: every 16 vblanks, 0.2675 s, the click heard) */
    CHECK(old_rep.clicks > 3, "the old pacing should click (%d)", old_rep.clicks);
    CHECK(rep.clicks == 0, "%d clicks, the first at %.3f s", rep.clicks, rep.first);
    CHECK(rep.rms > SINE_AMP * 0.5 * 0.7071 * 0.9, "the sine is not all there: rms %.0f", rep.rms);
}

/* the drive's sector clock is the SPU's: 150 sectors a second of SPU time, exactly */
static void test_cd_clock(void) {
    audio_u64 credit = 0;
    unsigned long long frac = 0, samples = 0, sectors = 0;
    unsigned int v;

    for (v = 0; v < 59826u * 10; v++) { /* 10,000 s */
        sectors += audio_cd_vblank_sectors(&credit, 1);
        frac += AUDIO_VBLANK_NUM;
        samples += frac / AUDIO_VBLANK_DEN;
        frac %= AUDIO_VBLANK_DEN;
    }
    CHECK(samples / 294 - sectors <= 1, "%llu samples, %llu sectors", samples, sectors);
    credit = 0;
    sectors = 0;
    for (v = 0; v < 59826u; v++) {
        sectors += audio_cd_vblank_sectors(&credit, 0);
    }
    CHECK(sectors >= 74990 && sectors <= 75010, "single speed: %llu sectors in 1000 s", sectors);
}

/* ---- 2. the device ---------------------------------------------------------------------------- */

typedef struct {
    int drops, underruns; /* after the first second */
    double first_drop, drop_period;
    double min_queue_ms, max_queue_ms; /* after the first 20 s */
    double ratio_min, ratio_max;
} DeviceReport;

/* simple deterministic jitter */
static unsigned int lcg = 12345;
static unsigned int rnd(unsigned int n) {
    lcg = lcg * 1103515245u + 12345u;
    return (lcg >> 8) % n;
}

/* new_policy: rate.c; else the old fixed queue (drop the vblank's frames past 200 ms, ratio 1).
 * pace_hz: the vblanks a wall-clock second; device_ppm: the device crystal's error; jitter_us: the
 * most a vblank's push is late */
static DeviceReport device_run(int new_policy, double pace_hz, double device_ppm, int jitter_us, int seconds) {
    DeviceReport rep = { 0, 0, 0, 0, 1e9, 0, 10, 0 };
    AudioRate rate;
    double queue = 0; /* frames queued in the device stream (44,100 Hz input) */
    double ratio = 1.0;
    double device_period = 0.010 / (1.0 + device_ppm * 1e-6); /* a 480-frame buffer at 48 kHz */
    double next_pull = device_period, last_drop = -1;
    double drop_gaps = 0;
    int drop_gap_count = 0;
    unsigned long long frac = 0;
    unsigned int v;

    audio_rate_init(&rate, SPU_RATE);
    lcg = 12345;
    for (v = 0; v < (unsigned int)(seconds * pace_hz); v++) {
        double now = v / pace_hz + (jitter_us ? rnd((unsigned int)jitter_us) * 1e-6 : 0);
        unsigned int n;

        /* the device takes its buffers up to now: 441 input frames each at ratio 1 */
        while (next_pull <= now) {
            double want = 441.0 * ratio;

            if (queue + 1e-9 < want) {
                if (next_pull > 1.0 && new_policy) {
                    rep.underruns++; /* the device plays silence for the rest of its buffer */
                }
                queue = 0;
            } else {
                queue -= want;
            }
            next_pull += device_period;
        }
        if (now > 20.0) {
            double ms = queue * 1000.0 / SPU_RATE;

            if (ms < rep.min_queue_ms) rep.min_queue_ms = ms;
            if (ms > rep.max_queue_ms) rep.max_queue_ms = ms;
        }
        /* the vblank's samples (audio.c's audio_vblank) */
        frac += AUDIO_VBLANK_NUM;
        n = (unsigned int)(frac / AUDIO_VBLANK_DEN);
        frac %= AUDIO_VBLANK_DEN;
        if (new_policy) {
            int silence, drop;

            ratio = audio_rate_update(&rate, (int)queue, (int)n, &silence, &drop);
            if (now > 1.0) {
                if (ratio < rep.ratio_min) rep.ratio_min = ratio;
                if (ratio > rep.ratio_max) rep.ratio_max = ratio;
            }
            queue += silence;
            if (drop) {
                if (now > 1.0) rep.drops++;
            } else {
                queue += n;
            }
        } else {
            if (queue < SPU_RATE * 200 / 1000) {
                queue += n;
            } else if (now > 1.0) {
                if (rep.drops == 0) rep.first_drop = now;
                if (last_drop >= 0) {
                    drop_gaps += now - last_drop;
                    drop_gap_count++;
                }
                last_drop = now;
                rep.drops++;
            }
        }
    }
    rep.drop_period = drop_gap_count ? drop_gaps / drop_gap_count : 0;
    return rep;
}

static void test_device(void) {
    static const double ppm[] = { 0, 1000, -1000, 300 };
    DeviceReport old_rep = device_run(0, 60000.0 / 1001.0, 0, 0, 300);
    unsigned int i;

    printf("device, old queue paced at 59.94 Hz: %d drops in 300 s, the first at %.1f s, every %.2f s\n",
           old_rep.drops, old_rep.first_drop, old_rep.drop_period);
    /* 737.24 * 59.94 = 44,190 frames a second into a 44,100 Hz device: 90 too many; a dropped vblank
     * every 737.24 / 90.2 = 8.17 s once the 200 ms queue is full */
    CHECK(old_rep.drops > 20, "the old queue should drop (%d)", old_rep.drops);
    CHECK(fabs(old_rep.drop_period - 8.17) < 0.2, "old drop period %.2f", old_rep.drop_period);

    for (i = 0; i < sizeof(ppm) / sizeof(ppm[0]); i++) {
        double pace[2] = { 59.826, 60000.0 / 1001.0 };
        int p;

        for (p = 0; p < 2; p++) {
            DeviceReport rep = device_run(1, pace[p], ppm[i], 3000, 1200);

            printf("device, rate control, pacing %.3f Hz, device %+5.0f ppm: %d drops, %d underruns, queue "
                   "%.1f..%.1f ms, ratio %.5f..%.5f\n",
                   pace[p], ppm[i], rep.drops, rep.underruns, rep.min_queue_ms, rep.max_queue_ms, rep.ratio_min,
                   rep.ratio_max);
            CHECK(rep.drops == 0 && rep.underruns == 0, "pacing %.3f, %+.0f ppm: %d drops, %d underruns", pace[p],
                  ppm[i], rep.drops, rep.underruns);
            CHECK(rep.min_queue_ms > 10 && rep.max_queue_ms < 150, "queue %.1f..%.1f ms", rep.min_queue_ms,
                  rep.max_queue_ms);
        }
    }
}

int main(void) {
    test_cd_clock();
    test_xa();
    test_device();
    if (failures) {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("all audio tests passed\n");
    return 0;
}
