/*
 * The Psy-Q C types. The SDK's `long` words are 32-bit on the PS1 and stay
 * 32-bit here on every host (Windows' and Linux'): u_long is an unsigned int,
 * so a record the game reads from disc or builds for the GPU keeps its size.
 */
#ifndef PORT_SYS_TYPES_H
#define PORT_SYS_TYPES_H

typedef unsigned char u_char;
typedef unsigned short u_short;
typedef unsigned int u_int;
typedef unsigned int u_long;
typedef unsigned short ushort;
typedef unsigned int uint;

#endif
