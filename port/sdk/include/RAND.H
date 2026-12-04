/* The Psy-Q C library's rand, the PS1's sequence (port/sdk/libc.c). */
#ifndef PORT_RAND_H
#define PORT_RAND_H

#define rand(...) psx_rand(__VA_ARGS__)
#define srand(...) psx_srand(__VA_ARGS__)
#define RAND_MAX 0x7fff

int rand(void);
void srand(unsigned int seed);

#endif
