/*
 * LIBSND and LIBSPU: silent in M0 (no audio); no voice ever sounds. The sound
 * banks keep LIBSND's bookkeeping, which the game observes: the bank slot
 * SsVabOpenHeadSticky picks and SsVabTransBodyPartly's chunking (the game
 * reads the next part of the body from the disc each time it returns -2).
 */
#include <LIBSND.H>
#include <LIBSPU.H>
#include <MEMORY.H>
#include <port/stubs.h>

#define VAB_SLOTS 16

/* LIBSND's _svm_vab_used: 0 free, 2 header open (body not sent), 1 ready */
static unsigned char vab_used[VAB_SLOTS + 1];
static unsigned int vab_total[VAB_SLOTS + 1]; /* the body's size, from the header */
static unsigned int body_left; /* of the body being sent (0: none) */
static short body_vab = -1;

static unsigned int rd16(const unsigned char *p) {
    return (unsigned int)p[0] | (unsigned int)p[1] << 8;
}

/* the body's size: the VAG sizes (in 8-byte units) of the table after the
 * header (32 bytes), the 128 programs (16 bytes each) and the tones (16 of
 * 32 bytes per program) */
static unsigned int vab_body_size(const unsigned char *head) {
    unsigned int programs = rd16(head + 18);
    unsigned int vags = rd16(head + 22);
    const unsigned char *table = head + 32 + 128 * 16 + programs * 16 * 32;
    unsigned int total = 0;
    unsigned int i;

    for (i = 0; i <= vags && i < 256; i++) {
        total += rd16(table + i * 2) << 3;
    }
    return total;
}

void SsInit(void) { PORT_STUB(); }
void SsQuit(void) { PORT_STUB(); }
void SsStart2(void) { PORT_STUB(); }
void SsEnd(void) { PORT_STUB(); }
void SsSetTickMode(long mode) { (void)mode; PORT_STUB(); }
void SsSetMVol(short left, short right) { (void)left, (void)right; PORT_STUB(); }
void SsSetSerialAttr(char s_num, char attr, char mode) { (void)s_num, (void)attr, (void)mode; PORT_STUB(); }
void SsSetSerialVol(char s_num, short voll, short volr) { (void)s_num, (void)voll, (void)volr; PORT_STUB(); }

/* The silent SPU: every voice is off (SpuGetAllKeysStatus), so a key-on gets voice 0 and it is
 * off again at once. The game found that voice free before calling, and on the PS1 LIBSND then
 * always gives one: -1 would index sound_state.voices[-1] (sound_key_on). */
short SsUtKeyOn(short vab, short prog, short tone, short note, short fine, short voll, short volr) {
    (void)vab, (void)prog, (void)tone, (void)note, (void)fine, (void)voll, (void)volr;
    PORT_STUB();
    return 0;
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
    (void)sbaddr;
    PORT_STUB();
    if (vabid < 0) {
        for (vabid = 0; vabid < VAB_SLOTS && vab_used[vabid] != 0; vabid++) {
        }
        if (vabid == VAB_SLOTS) {
            return -1;
        }
    } else if (vabid >= VAB_SLOTS || vab_used[vabid] != 0) {
        return -1;
    }
    vab_used[vabid] = 2;
    vab_total[vabid] = vab_body_size(addr);
    return vabid;
}

/* LIBSND's rule: bufsize bytes per call, -2 until the whole body is sent,
 * then the bank is ready and the call returns its id */
short SsVabTransBodyPartly(unsigned char *addr, unsigned long bufsize, short vabid) {
    unsigned int n = (unsigned int)bufsize;

    (void)addr;
    PORT_STUB();
    if ((unsigned short)vabid > VAB_SLOTS || vab_used[vabid] != 2) {
        return -1;
    }
    if (body_left == 0) {
        body_vab = vabid;
        body_left = vab_total[vabid];
    }
    if (body_vab != vabid) {
        return -1;
    }
    if (body_left < n) {
        n = body_left;
    }
    body_left -= n;
    if (body_left != 0) {
        return -2;
    }
    body_vab = -1;
    vab_used[vabid] = 1;
    return vabid;
}

short SsVabTransCompleted(short immediate) {
    (void)immediate;
    PORT_STUB();
    return 1;
}

void SsVabClose(short vabid) {
    PORT_STUB();
    if ((unsigned short)vabid < VAB_SLOTS) {
        vab_used[vabid] = 0;
    }
}

void SpuGetAllKeysStatus(char *status) {
    PORT_STUB();
    memset(status, 0, 24);
}
