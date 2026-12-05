/* STUB: owned by B */
/*
 * The LIBSND calls only TITLE.EXE makes, silent until LIBSND (port/sdk/snd.c) carries
 * them: TITLE's menu bank (SsVabOpenHead, SsVabTransBody) and its key-on volume.
 * Delete this file when snd.c defines them.
 */
#include <LIBSND.H>
#include <port/stubs.h>

void SsStart(void) {
    PORT_STUB();
}

short SsVabOpenHead(unsigned char *addr, short vabid) {
    (void)addr, (void)vabid;
    PORT_STUB();
    return 0;
}

short SsVabTransBody(unsigned char *addr, short vabid) {
    (void)addr;
    PORT_STUB();
    return vabid;
}

short SsUtSetVVol(short voice, short voll, short volr) {
    (void)voice, (void)voll, (void)volr;
    PORT_STUB();
    return 0;
}
