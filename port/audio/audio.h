/* STUB: owned by B */
/*
 * The audio output contract (M1): port/audio is the sound agent's. This stub holds
 * only the contract functions, as no-ops (audio_stub.c), so that the movie and XA
 * code (port/movie) links before port/audio exists; the real port/audio replaces
 * both files.
 */
#ifndef PORT_AUDIO_H
#define PORT_AUDIO_H

#include <stdint.h>

/* opens the output device at sample_rate (0: ready) */
int audio_init(int sample_rate);
/* a stream of interleaved 16-bit frames at `rate` Hz, mixed into the device; a handle >= 0, or -1 */
int audio_stream_open(int rate, int channels);
void audio_stream_push(int h, const int16_t *frames, int count);
void audio_stream_close(int h);

#endif
