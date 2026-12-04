/*
 * The Psy-Q heaps (port/sdk/heap.c): InitHeap3 hands a region of the game's
 * main-RAM arena to malloc3. Renamed so the host C library keeps its malloc.
 */
#ifndef PORT_MALLOC_H
#define PORT_MALLOC_H

#define malloc(...) psx_malloc(__VA_ARGS__)
#define free(...) psx_free(__VA_ARGS__)

#ifndef InitHeap
#define InitHeap(...) psx_InitHeap(__VA_ARGS__)
#endif
void InitHeap(unsigned long *head, unsigned long size);
void InitHeap3(unsigned long *head, unsigned long size);
void *malloc(__typeof__(sizeof(0)) size);
void free(void *block);
void *malloc3(__typeof__(sizeof(0)) size);
void free3(void *block);

#endif
