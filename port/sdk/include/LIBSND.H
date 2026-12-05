/* LIBSND: the sound sequencer (port/sdk/snd.c; silent in M0). */
#ifndef PORT_LIBSND_H
#define PORT_LIBSND_H

void SsInit(void);
void SsQuit(void);
void SsStart2(void);
void SsEnd(void);
void SsSetTickMode(long mode);
void SsSetMVol(short left, short right);
void SsSetSerialAttr(char s_num, char attr, char mode);
void SsSetSerialVol(char s_num, short voll, short volr);
short SsUtKeyOn(short vab, short prog, short tone, short note, short fine, short voll, short volr);
short SsUtKeyOff(short voice, short vab, short prog, short tone, short note);
short SsUtKeyOffV(short voice);
void SsUtReverbOn(void);
void SsUtSetReverbDepth(short ldepth, short rdepth);
short SsUtSetReverbType(short type);
short SsVabOpenHeadSticky(unsigned char *addr, short vabid, unsigned long sbaddr);
short SsVabTransBodyPartly(unsigned char *addr, unsigned long bufsize, short vabid);
short SsVabTransCompleted(short immediate);
void SsVabClose(short vabid);

/* used by the front-end programs (TITLE, OPTXT; port/sdk/snd_frontend.c until LIBSND has them) */
#define SS_SERIAL_A 0
#define SS_SERIAL_B 1
#define SS_MIX 0
#define SS_REV 1
#define SS_SOFF 0
#define SS_SON 1
#define SS_TICK60 1
#define SS_REV_TYPE_STUDIO_C 4
#define SS_IMEDIATE 0
#define SS_WAIT_COMPLETED 1
void SsStart(void);
short SsVabOpenHead(unsigned char *addr, short vabid);
short SsVabTransBody(unsigned char *addr, short vabid);
short SsUtSetVVol(short voice, short voll, short volr);

#endif
