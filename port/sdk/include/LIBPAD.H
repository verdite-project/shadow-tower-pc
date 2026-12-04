/* LIBPAD: the controllers (port/sdk/pad.c; headless: a digital pad, nothing held). */
#ifndef PORT_LIBPAD_H
#define PORT_LIBPAD_H

#define PadStateDiscon 0
#define PadStateFindPad 1
#define PadStateFindCTP1 2
#define PadStateFindCTP2 3
#define PadStateReqInfo 4
#define PadStateExecCmd 5
#define PadStateStable 6

void PadInitDirect(unsigned char *pad1, unsigned char *pad2);
void PadStartCom(void);
void PadStopCom(void);
int PadGetState(int port);
int PadInfoAct(int port, int actno, int term);
void PadSetAct(int port, unsigned char *table, int len);
int PadSetActAlign(int port, unsigned char *table);

#endif
