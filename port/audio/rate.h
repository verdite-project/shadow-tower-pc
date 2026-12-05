/*
 * port/audio: keeping the audio device fed (rate.c). Host code, no SDL: the unit test drives it with
 * a simulated device (tests/test_audio.c).
 *
 * The SPU renders one simulated vblank's samples per vblank, and port/platform paces the vblanks
 * to the wall clock; the device plays by its own crystal. However close the two clocks are, they
 * are never equal, so a fixed queue slowly fills (and something must be dropped) or empties (and
 * the device plays silence): either is an audible click, at a period set by the clocks' difference.
 * So the device stream is played at a ratio that keeps its queue at a target: a small change of
 * playback speed (at most 0.5%, inaudible), never a drop or a gap while the game keeps time.
 */
#ifndef PORT_AUDIO_RATE_H
#define PORT_AUDIO_RATE_H

#define AUDIO_RATE_TARGET_MS 50 /* the queue the device stream is held at */
#define AUDIO_RATE_MAX_ADJUST 0.005 /* the most the playback speed is changed */
#define AUDIO_RATE_DROP_MS 250 /* past this (fast forward, Tab) the vblank's samples are dropped */

typedef struct {
    int rate; /* the stream's sample rate (Hz) */
    int started; /* 0 until the first samples are queued, and again after the queue ran dry */
    double average; /* the queue (frames) as measured before each vblank's samples, smoothed */
} AudioRate;

void audio_rate_init(AudioRate *r, int rate);

/* Once per vblank, before `frames` frames are queued: `queued` is the frames the device has not
 * played yet. Sets *silence to the frames of silence to queue first (when the queue starts, or has
 * run dry: the gap is there already, and this keeps it to one rather than many), *drop to 1 when
 * the vblank's frames should be dropped (the game is running ahead of real time), and returns the
 * playback ratio to set (1.0 = the nominal rate; above it the device plays faster). */
double audio_rate_update(AudioRate *r, int queued, int frames, int *silence, int *drop);

#endif
