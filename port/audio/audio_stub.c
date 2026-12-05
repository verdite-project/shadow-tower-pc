/* STUB: owned by B */
/* No-op audio output (audio.h): replaced by the real port/audio. */
#include "audio.h"

int audio_init(int sample_rate) {
    (void)sample_rate;
    return 0;
}

int audio_stream_open(int rate, int channels) {
    (void)rate, (void)channels;
    return 0;
}

void audio_stream_push(int h, const int16_t *frames, int count) {
    (void)h, (void)frames, (void)count;
}

void audio_stream_close(int h) {
    (void)h;
}
