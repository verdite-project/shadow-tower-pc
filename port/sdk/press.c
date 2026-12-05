/*
 * LIBPRESS: the MDEC, over the decoder model in port/mdec.
 *
 * DecDCTvlc turns a movie frame's bitstream into the MDEC's run-level data,
 * DecDCTin starts the MDEC on it and DecDCTout takes `size` words of decoded
 * pixels, the way LIBPRESS's DMA would deliver them. On the PS1 the MDEC works
 * while the game goes on, and the end of each DecDCTout transfer raises the
 * DecDCToutCallback callback, from which the game starts the next one (the
 * movie players' strCallback: one column of macroblocks per transfer, then
 * LoadImage of the column just done). Here the decoding happens in the call.
 * The callback is not called from inside DecDCTout when it is DecDCTout's
 * caller: a transfer started from the callback is decoded at once and its own
 * callback runs after the current one returns, so the two column buffers
 * alternate as they do on the PS1 (calling it nested would decode a column into
 * the buffer whose LoadImage is still to come).
 */
#include <kf/lib/null.h>
#include <LIBPRESS.H>
#include <port/replay.h>
#include <port/savestate.h>
#include "../mdec/mdec.h"

/* the largest run-level buffer the movie players give DecDCTvlc: 320 / 2 * 256 words */
#define VLC_MAX_WORDS (320 / 2 * 256)

#define MDEC_CMD_DEPTH_MASK (3u << 27)
#define MDEC_CMD_STP (1u << 25)

static MdecState mdec;
static void (*out_callback)(void);
static int in_callback; /* the callback is running */
static int callback_owed; /* a transfer started from the callback has finished */

void DecDCTReset(int mode) {
    if (mode == 0) {
        mdec_init(&mdec);
        mdec_load_default_tables(&mdec);
    } else {
        /* abort the current command, keep the tables */
        mdec.active = 0;
        mdec.out_len = mdec.out_pos = 0;
    }
    callback_owed = 0;
}

/* mode bit 0: 24-bit output (else 15-bit), bit 1: the 15-bit pixels' STP bit. LIBPRESS
 * writes both into the run-level data's command word, which DecDCTvlc made 15-bit. */
void DecDCTin(u_long *buf, int mode) {
    unsigned int cmd = buf[0] & ~(MDEC_CMD_DEPTH_MASK | MDEC_CMD_STP);

    cmd |= (unsigned int)((mode & 1) ? MDEC_DEPTH_24BIT : MDEC_DEPTH_15BIT) << 27;
    if (mode & 2) {
        cmd |= MDEC_CMD_STP;
    }
    buf[0] = cmd;
    mdec_begin(&mdec, (const unsigned int *)buf);
}

void DecDCTout(u_long *buf, int size) {
    unsigned int got = mdec_read(&mdec, (unsigned int *)buf, (unsigned int)size);
    unsigned int i;

    /* the DMA would stop short and the callback never come if the data ran out; the
     * movie players' strSync then times out. Fill what is missing with black. */
    for (i = got; i < (unsigned int)size; i++) {
        buf[i] = 0;
    }
    port_movie_slice((const unsigned int *)buf, size); /* the comparison (tools/state-compare) */
    if (out_callback == NULL) {
        return;
    }
    if (in_callback) {
        callback_owed = 1;
        return;
    }
    do {
        callback_owed = 0;
        in_callback = 1;
        out_callback();
        in_callback = 0;
    } while (callback_owed && out_callback != NULL);
}

int DecDCTvlc(u_long *bs, u_long *buf) {
    return mdec_vlc((const unsigned int *)bs, (unsigned int *)buf, VLC_MAX_WORDS) == MDEC_VLC_OK ? 0 : -1;
}

int DecDCToutCallback(void (*func)(void)) {
    out_callback = func;
    return 0;
}

/* save states (port/include/port/savestate.h): LIBPRESS and the MDEC */
void port_press_state(PortStateIo *io) {
    PORT_STATE(io, mdec);
    PORT_STATE(io, out_callback);
    PORT_STATE(io, in_callback);
    PORT_STATE(io, callback_owed);
}
