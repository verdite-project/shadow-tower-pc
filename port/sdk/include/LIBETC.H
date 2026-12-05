/* LIBETC: vertical sync and the callback system (port/sdk/etc.c). */
#ifndef PORT_LIBETC_H
#define PORT_LIBETC_H

int VSync(int mode);
int ResetCallback(void);
int StopCallback(void);

/* LIBETC's own controller reading (END.EXE; port/sdk/pad_etc.c): buttons active high */
#define PADLup (1 << 12)
#define PADLdown (1 << 14)
#define PADLleft (1 << 15)
#define PADLright (1 << 13)
#define PADstart (1 << 11)
#define PADselect (1 << 8)
void PadInit(int mode);
unsigned int PadRead(int id);
void PadStop(void);

#endif
