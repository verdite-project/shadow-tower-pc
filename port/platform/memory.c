/* The host buffers that stand in for the PS1's fixed memory (port/include/port/memory.h). */
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <malloc.h>
#endif

#include <port/host.h>
#include <port/memory.h>

unsigned char *port_main_ram;
_Alignas(64) unsigned char port_scratchpad[PORT_SCRATCHPAD_BYTES];
unsigned char port_mailbox[16];
/* read where retail reads through a NULL pointer (kf/lib/abi.h, KF_NULL_READ) */
const unsigned char port_null_page[64];

void port_memory_init(void) {
    /* aligned to its size: the low bits of an address in it are its offset, as on the PS1 */
#ifdef _WIN32
    port_main_ram = _aligned_malloc(PORT_MAIN_RAM_BYTES, PORT_MAIN_RAM_BYTES);
#else
    if (posix_memalign((void **)&port_main_ram, PORT_MAIN_RAM_BYTES, PORT_MAIN_RAM_BYTES) != 0) {
        port_main_ram = NULL;
    }
#endif
    if (port_main_ram == NULL) {
        port_exit(1, "no memory for the main-RAM arena");
    }
    memset(port_main_ram, 0, PORT_MAIN_RAM_BYTES);
}
