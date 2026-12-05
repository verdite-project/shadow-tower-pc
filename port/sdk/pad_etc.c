/*
 * LIBETC's controller reading (PadInit, PadRead, PadStop), which END.EXE uses
 * instead of LIBPAD: on the PS1 it is LIBPAD's interrupt reading into LIBETC's own
 * buffers. Here the buffers go to LIBPAD's direct mode (port/sdk/pad.c), which
 * fills them on each vblank.
 */
#include <LIBETC.H>
#include <LIBPAD.H>
#include <port/savestate.h>

static unsigned char etc_pad[2][34];

void PadInit(int mode) {
    (void)mode;
    etc_pad[0][0] = etc_pad[1][0] = 0xff; /* nothing read yet */
    PadInitDirect(etc_pad[0], etc_pad[1]);
    PadStartCom();
}

/* The buttons held, active high, port 1 in the low halfword and port 2 in the high
 * one: LIBETC's order is the raw data's two bytes swapped (PADstart = 1 << 11). */
static unsigned int pad_word(const unsigned char *buf) {
    if (buf[0] != 0x00) {
        return 0;
    }
    return (unsigned int)(~((buf[2] << 8) | buf[3]) & 0xffff);
}

unsigned int PadRead(int id) {
    (void)id;
    return pad_word(etc_pad[0]) | pad_word(etc_pad[1]) << 16;
}

void PadStop(void) {
    PadStopCom();
}

/* save states: LIBETC's buffers (port/sdk/pad.c, port_pad_state) */
void port_pad_etc_state(PortStateIo *io) {
    PORT_STATE(io, etc_pad);
}
