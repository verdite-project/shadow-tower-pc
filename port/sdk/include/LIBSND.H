/* LIBSND: the sound library (port/sdk/snd.c: Psy-Q 4.2's voice manager, as retail ST.EXE links it;
 * docs/AUDIO.md). Only what Shadow Tower's programs call; the sequencer (SEQ/SEP) is never used. */
#ifndef PORT_LIBSND_H
#define PORT_LIBSND_H

#define SS_NOTICK 0x1000
#define SS_NOTICK0 0
#define SS_TICK60 1
#define SS_TICK240 2
#define SS_TICK120 3
#define SS_TICK50 4
#define SS_TICKVSYNC 5
#define SS_IMEDIATE 0
#define SS_IMMEDIATE 0
#define SS_WAIT_COMPLETED 1
#define SS_SERIAL_A 0
#define SS_SERIAL_B 1
#define SS_MIX 0
#define SS_REV 1
#define SS_SOFF 0
#define SS_SON 1
#define SS_REV_TYPE_OFF 0
#define SS_REV_TYPE_ROOM 1
#define SS_REV_TYPE_STUDIO_A 2
#define SS_REV_TYPE_STUDIO_B 3
#define SS_REV_TYPE_STUDIO_C 4
#define SS_REV_TYPE_HALL 5
#define SS_REV_TYPE_SPACE 6
#define SS_REV_TYPE_ECHO 7
#define SS_REV_TYPE_DELAY 8
#define SS_REV_TYPE_PIPE 9

void SsInit(void);
void SsQuit(void);
void SsStart(void);
void SsStart2(void);
void SsEnd(void);
void SsSetTickMode(long mode);
void SsSetTableSize(char *table, short s_max, short t_max);
void SsSetMVol(short left, short right);
void SsSetSerialAttr(char s_num, char attr, char mode);
void SsSetSerialVol(char s_num, short voll, short volr);
short SsUtKeyOn(short vab, short prog, short tone, short note, short fine, short voll, short volr);
short SsUtKeyOff(short voice, short vab, short prog, short tone, short note);
short SsUtKeyOffV(short voice);
short SsUtSetVVol(short voice, short voll, short volr);
short SsUtGetVVol(short voice, short *voll, short *volr);
void SsUtReverbOn(void);
void SsUtReverbOff(void);
void SsUtSetReverbDepth(short ldepth, short rdepth);
short SsUtSetReverbType(short type);
unsigned short SsPitchFromNote(short note, short fine, unsigned char center, unsigned char shift);
short SsVabOpenHead(unsigned char *addr, short vabid);
short SsVabOpenHeadSticky(unsigned char *addr, short vabid, unsigned long sbaddr);
short SsVabTransBody(unsigned char *addr, short vabid);
short SsVabTransBodyPartly(unsigned char *addr, unsigned long bufsize, short vabid);
short SsVabTransCompleted(short immediate);
void SsVabClose(short vabid);

/* the port: LIBSND's vblank tick (the VSyncCallback SsStart/SsStart2 install), port/sdk/etc.c */
void port_snd_vblank(void);

#endif
