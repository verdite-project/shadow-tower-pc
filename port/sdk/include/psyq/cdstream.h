/*
 * LIBCD's streaming (the STR movies of STR.EXE and END.EXE; port/sdk/cd_stream.c): CdRead2 reads
 * the movie's sectors into a ring, whole frames at a time, and StGetNext hands out each frame's
 * data with the header of its first sector. The records keep the PS1's layout.
 */
#ifndef PORT_PSYQ_CDSTREAM_H
#define PORT_PSYQ_CDSTREAM_H

#include <sys/types.h>
#include <LIBCD.H>

/* the first 32 bytes of each video sector of an STR file */
typedef struct {
    u_short id; /* 0x0160 */
    u_short type; /* 0x8001: MDEC data */
    u_short secCount; /* this sector's number within its frame */
    u_short nSectors; /* the frame's sectors */
    u_long frameCount; /* the frame's number, from 1 */
    u_long frameSize; /* the frame's run-level data in words */
    u_short width;
    u_short height;
    u_long dummy1;
    u_long dummy2;
    CdlLOC loc;
} StHEADER;

/* set when a CD interrupt was held back during an MDEC transfer (24-bit play); never here */
extern int StCdIntrFlag;

void StSetRing(u_long *ring_addr, u_long ring_size);
void StClearRing(void);
void StUnSetRing(void);
void StSetStream(u_long mode, u_long start_frame, u_long end_frame, void (*func1)(void),
    void (*func2)(void));
u_long StGetNext(u_long **addr, u_long **header);
u_long StFreeRing(u_long *base);
void StCdInterrupt(void);

#endif
