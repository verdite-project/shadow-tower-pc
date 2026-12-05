/*
 * LIBPAD: headless, port 1 holds a digital controller with nothing pressed and
 * port 2 is empty. PadInitDirect's buffers are the game's; they are written on
 * each vertical blank, as the PS1's controller interrupt did.
 */
#include <kf/lib/null.h>
#include <LIBPAD.H>
#include <port/host.h>
#include <port/replay.h>
#include <port/stubs.h>
#include "sdk.h"

static unsigned char *pad_buffers[2];
static int pad_running;

void PadInitDirect(unsigned char *pad1, unsigned char *pad2) {
    /* timing replay: OpenBIOS's _bu_init, called just before, takes about 150 vblanks */
    port_timing_main('K', "PadInitDirect", 0);
    pad_buffers[0] = pad1;
    pad_buffers[1] = pad2;
}

void PadStartCom(void) {
    pad_running = 1;
}

void PadStopCom(void) {
    pad_running = 0;
}

void port_pad_vblank(void) {
    if (!pad_running) {
        return;
    }
    if (pad_buffers[0] != NULL) {
        /* buttons, active low: none, or what --input replays */
        unsigned int held = port_input_buttons(port_vblank_count);

        pad_buffers[0][0] = 0x00; /* status: read */
        pad_buffers[0][1] = 0x41; /* a digital pad, one halfword of buttons */
        pad_buffers[0][2] = (unsigned char)~held;
        pad_buffers[0][3] = (unsigned char)(~held >> 8);
    }
    if (pad_buffers[1] != NULL) {
        pad_buffers[1][0] = 0xff; /* status: nothing connected */
    }
}

int PadGetState(int port) {
    return port == 0x00 ? PadStateStable : PadStateDiscon;
}

int PadInfoAct(int port, int actno, int term) {
    (void)port, (void)actno, (void)term;
    PORT_STUB();
    return 0;
}

void PadSetAct(int port, unsigned char *table, int len) {
    (void)port, (void)table, (void)len;
    PORT_STUB();
}

int PadSetActAlign(int port, unsigned char *table) {
    (void)port, (void)table;
    PORT_STUB();
    return 1;
}
