/*
 * LIBSND and LIBSPU: silent in M0 (no audio). The sound banks "transfer" at
 * once and no voice ever sounds.
 */
#include <LIBSND.H>
#include <LIBSPU.H>
#include <MEMORY.H>
#include <port/stubs.h>

static short next_vab;

void SsInit(void) { PORT_STUB(); }
void SsQuit(void) { PORT_STUB(); }
void SsStart2(void) { PORT_STUB(); }
void SsEnd(void) { PORT_STUB(); }
void SsSetTickMode(long mode) { (void)mode; PORT_STUB(); }
void SsSetMVol(short left, short right) { (void)left, (void)right; PORT_STUB(); }
void SsSetSerialAttr(char s_num, char attr, char mode) { (void)s_num, (void)attr, (void)mode; PORT_STUB(); }
void SsSetSerialVol(char s_num, short voll, short volr) { (void)s_num, (void)voll, (void)volr; PORT_STUB(); }

short SsUtKeyOn(short vab, short prog, short tone, short note, short fine, short voll, short volr) {
    (void)vab, (void)prog, (void)tone, (void)note, (void)fine, (void)voll, (void)volr;
    PORT_STUB();
    return -1;
}

short SsUtKeyOff(short voice, short vab, short prog, short tone, short note) {
    (void)voice, (void)vab, (void)prog, (void)tone, (void)note;
    PORT_STUB();
    return 0;
}

short SsUtKeyOffV(short voice) {
    (void)voice;
    PORT_STUB();
    return 0;
}

void SsUtReverbOn(void) { PORT_STUB(); }
void SsUtSetReverbDepth(short ldepth, short rdepth) { (void)ldepth, (void)rdepth; PORT_STUB(); }

short SsUtSetReverbType(short type) {
    (void)type;
    PORT_STUB();
    return type;
}

short SsVabOpenHeadSticky(unsigned char *addr, short vabid, unsigned long sbaddr) {
    (void)addr, (void)sbaddr;
    PORT_STUB();
    if (vabid < 0) {
        vabid = (short)(next_vab++ & 15);
    }
    return vabid;
}

/* the whole body at once: the bank is ready */
short SsVabTransBodyPartly(unsigned char *addr, unsigned long bufsize, short vabid) {
    (void)addr, (void)bufsize;
    PORT_STUB();
    return vabid;
}

short SsVabTransCompleted(short immediate) {
    (void)immediate;
    PORT_STUB();
    return 1;
}

void SsVabClose(short vabid) { (void)vabid; PORT_STUB(); }

void SpuGetAllKeysStatus(char *status) {
    PORT_STUB();
    memset(status, 0, 24);
}
