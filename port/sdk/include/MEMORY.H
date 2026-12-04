/* memcpy and memset: the host C library's. */
#ifndef PORT_SDK_MEMORY_H
#define PORT_SDK_MEMORY_H

/* A unit that declares memcpy itself with the PS1's types (st.xa) is compiled
 * with PORT_UNIT_DECLARES_MEMCPY and gets the port's int-sized one instead
 * (CMakeLists.txt, ST_UNIT_PORT_DEFINES). */
#ifndef PORT_UNIT_DECLARES_MEMCPY
void *memcpy(void *destination, const void *source, __typeof__(sizeof(0)) size);
#endif
void *memset(void *destination, int value, __typeof__(sizeof(0)) size);

#endif
