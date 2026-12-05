/*
 * port/audio: the sound output and its mixer (port/audio/README.md, docs/AUDIO.md).
 *
 * The SPU (port/spu) is the mixer: it renders the game's voices, its reverb and its CD audio
 * input at 44,100 Hz, one vertical blank's worth per vblank (audio_vblank), in step with the
 * game's simulated time. The output goes to the SDL3 audio device, to a WAV file (--dump-audio,
 * rendered offline and frame-exact, also headless), to both, or nowhere (--no-audio).
 *
 * Streams (audio_stream_*) are PCM sources such as XA audio and movie sound. As on the PS1, where
 * XA and STR audio reach the speakers through the SPU's CD input, every stream is resampled to
 * 44,100 Hz and summed into that input: the game's CD volume (SsSetSerialVol), its CD mix and CD
 * reverb switches (SsSetSerialAttr) and the master volume apply to it.
 *
 * Safe to include from game-side code (no host headers, no `long`).
 */
#ifndef PORT_AUDIO_H
#define PORT_AUDIO_H

#if defined(STGTE_NO_HOST_HEADERS) || defined(long)
typedef __INT16_TYPE__ audio_s16;
#else
#include <stdint.h>
typedef int16_t audio_s16;
#endif

/* ---- the M1 contract (docs/AUDIO.md) ---- */

/* Opens the output at `sample_rate` Hz (0: the SPU's 44,100). Called once by the port at start;
 * later calls return at once. Returns 0, or -1 when no device could be opened (the SPU still runs
 * and --dump-audio still works). With --no-audio no device is opened. */
int audio_init(int sample_rate);
/* A PCM stream of `channels` (1 or 2) interleaved 16-bit samples at `rate` Hz into the SPU's CD
 * input. Returns a handle (>= 0), or -1 when all streams are in use. */
int audio_stream_open(int rate, int channels);
/* Queues `frames` sample frames. The stream is played at the SPU's pace, which follows the game's
 * vblanks; a stream may hold about four seconds, and what does not fit is dropped (logged once). */
void audio_stream_push(int handle, const audio_s16 *pcm, int frames);
/* Frames queued and not yet played (to pace a producer). */
int audio_stream_queued(int handle);
/* Ends the stream; what is still queued is dropped. */
void audio_stream_close(int handle);

/* ---- the port's side ---- */

/* the command line: consumes argv[*i] (and its value) if it is an audio option and returns 1:
 *   --no-audio          no audio device
 *   --dump-audio FILE   write the output to a 16-bit stereo 44,100 Hz WAV file
 *   --spu-trace FILE    write the SPU event trace (key on/off with each voice's registers) */
int audio_parse_option(int argc, char **argv, int *i);
/* before the options are parsed: --headless (port/platform's offscreen mode) or ST_NO_AUDIO=1 in the
 * environment also mean --no-audio, so headless runs and tests stay silent */
void audio_scan_args(int argc, char **argv);
/* the usage lines of those options */
const char *audio_usage(void);
/* no audio device whatever the options say (a headless run, which a comparison run always is);
 * before audio_init. --dump-audio and --spu-trace still work */
void audio_no_device(void);
/* one simulated vertical blank: renders the samples of the vblank that ends now (port_vblank) */
void audio_vblank(void);
/* the SPU event trace (--spu-trace): whether it is on, and one line of it (port/sdk/snd.c) */
int audio_trace_enabled(void);
/* the front-end programs' LIBSND calls stay out of the trace (game/st_programs.c): PCSX-Redux's
 * spu_trace.lua traces ST.EXE's LIBSND by its addresses, which the other programs do not share */
void audio_trace_pause(int paused);
void audio_trace(const char *format, ...) __attribute__((format(printf, 1, 2)));
/* flushes the WAV file and closes the device; port_exit runs it before the platform quits SDL
 * (also run at exit) */
void audio_shutdown(void);

#endif
