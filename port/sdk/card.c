/*
 * The memory card (LIBAPI's card calls and the BIOS file calls on "bu00:").
 * M0 has no card: every card access ends in a time-out event, as with an
 * empty slot, and the file calls fail. Saves come in a later milestone.
 */
#include <kf/lib/null.h>
#include <psyq/kernel.h>
#include <port/replay.h>
#include <port/stubs.h>

void port_event_deliver(unsigned long desc, long spec);

static void no_card(void) {
    port_event_deliver(SwCARD, EvSpTIMOUT);
    port_event_deliver(HwCARD, EvSpTIMOUT);
}

void InitCARD(long pad_enable) {
    (void)pad_enable;
    PORT_STUB();
}

long StartCARD(void) {
    PORT_STUB();
    return 1;
}

void _bu_init(void) {
    port_timing_main('K', "_bu_init", 0);
    PORT_STUB();
}

long _card_info(long chan) {
    (void)chan;
    PORT_STUB();
    no_card();
    return 1;
}

long _card_load(long chan) {
    (void)chan;
    PORT_STUB();
    no_card();
    return 1;
}

long _card_clear(long chan) {
    (void)chan;
    PORT_STUB();
    no_card();
    return 1;
}

long psx_open(char *name, unsigned long mode) {
    (void)name, (void)mode;
    PORT_STUB();
    return -1;
}

long psx_close(long fd) {
    (void)fd;
    PORT_STUB();
    return -1;
}

long psx_read(long fd, void *buf, long n) {
    (void)fd, (void)buf, (void)n;
    PORT_STUB();
    return -1;
}

long psx_write(long fd, void *buf, long n) {
    (void)fd, (void)buf, (void)n;
    PORT_STUB();
    return -1;
}

long psx_lseek(long fd, long offset, long whence) {
    (void)fd, (void)offset, (void)whence;
    PORT_STUB();
    return -1;
}

long psx_format(char *fs) {
    (void)fs;
    PORT_STUB();
    return 0;
}

long psx_cd(char *path) {
    (void)path;
    PORT_STUB();
    return 0;
}

struct DIRENTRY *psx_firstfile(char *name, struct DIRENTRY *dir) {
    (void)name, (void)dir;
    PORT_STUB();
    return NULL;
}

struct DIRENTRY *psx_nextfile(struct DIRENTRY *dir) {
    (void)dir;
    PORT_STUB();
    return NULL;
}

long psx_delete(char *name) {
    (void)name;
    PORT_STUB();
    return 0;
}
