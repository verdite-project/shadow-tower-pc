/* LIBSPU: the calls Shadow Tower's programs make directly (port/sdk/snd.c). */
#ifndef PORT_LIBSPU_H
#define PORT_LIBSPU_H

#define SPU_OFF 0
#define SPU_ON 1
#define SPU_OFF_ENV_ON 2
#define SPU_ON_ENV_OFF 3

void SpuGetAllKeysStatus(char *status);
long SpuRGetAllKeysStatus(long min, long max, char *status);

#endif
