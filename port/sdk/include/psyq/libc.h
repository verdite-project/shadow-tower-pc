/*
 * The Psy-Q C library the game calls. The string and memory calls are the
 * host's; printf, exit, itoa, rand and the heaps are the port's
 * (port/sdk/libc.c, heap.c).
 */
#ifndef PORT_PSYQ_LIBC_H
#define PORT_PSYQ_LIBC_H

#include <MEMORY.H>
#include <MALLOC.H>
#include <RAND.H>

#define printf(...) psx_printf(__VA_ARGS__)
#define exit(...) psx_exit(__VA_ARGS__)
#define itoa(...) psx_itoa(__VA_ARGS__)
#define index(...) psx_index(__VA_ARGS__)

int printf(const char *format, ...);
void exit(int status);
char *strcpy(char *destination, const char *source);
char *strcat(char *destination, const char *source);
int strncmp(const char *left, const char *right, __typeof__(sizeof(0)) count);
char *itoa(int value);
char *index(char *s, char c);
int abs(int value);

#endif
