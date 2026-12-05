/* port/audio: the playback ratio that keeps the device's queue at its target (rate.h) */
#include "rate.h"

void audio_rate_init(AudioRate *r, int rate) {
    r->rate = rate;
    r->started = 0;
    r->average = 0.0;
}

double audio_rate_update(AudioRate *r, int queued, int frames, int *silence, int *drop) {
    int target = r->rate * AUDIO_RATE_TARGET_MS / 1000;
    double error, ratio;

    *silence = 0;
    *drop = 0;
    if (queued <= 0) {
        /* the start, or the queue ran dry (a hitch longer than the queue): fill it to the target
         * at once, so the device has the whole margin again */
        *silence = target > frames ? target - frames : 0;
        r->started = 1;
        r->average = (double)target;
        return 1.0;
    }
    if (queued > r->rate * AUDIO_RATE_DROP_MS / 1000) {
        *drop = 1; /* far ahead of the device (fast forward): only then is anything dropped */
        r->average = (double)queued;
        return 1.0 + AUDIO_RATE_MAX_ADJUST;
    }
    /* the queue measured at each vblank jitters with the device's own period (it takes its
     * buffer in chunks): average it over about half a second */
    r->average += ((double)queued - r->average) / 32.0;
    error = (r->average - target) / target;
    if (error > 1.0) error = 1.0;
    if (error < -1.0) error = -1.0;
    ratio = 1.0 + AUDIO_RATE_MAX_ADJUST * error;
    return ratio;
}
