/*
 * LIBCD over the game's disc image (port/include/port/disc.h).
 *
 * The PS1's drive answers commands and delivers sectors through interrupts,
 * which LIBCD turns into the sync, ready and read callbacks. Here the drive is
 * stepped on each simulated vertical blank (port_cd_vblank), and when the game
 * waits for it (CdSync, CdReadSync):
 * - a command that completes (SeekL, Pause, Stop) gives CdlComplete to the sync
 *   callback at the next step;
 * - while reading (ReadN, ReadS), each step reads SECTORS_PER_VBLANK sectors
 *   and gives each to the ready callback (CdlDataReady), which takes it with
 *   CdGetSector. In real-time (CdlModeRT) reads the XA audio sectors go to the
 *   sound hardware, not to the callback: here they are skipped (M0 is silent);
 * - CdRead copies its sectors at once and reports CdlComplete to the read
 *   callback at the next step.
 * A position is minutes/seconds/sectors in BCD, counted from the start of the
 * disc (150 sectors before the data track's first).
 */
#include <kf/lib/null.h>
#include <LIBCD.H>
#include <MEMORY.H>
#include <port/disc.h>
#include <port/host.h>
#include <port/overlays.h>
#include <port/stubs.h>
#include "sdk.h"

/* 8 sectors per vblank: faster than the drive's 2.5 (double speed at 60 Hz); M0
 * does not keep the original timing */
#define SECTORS_PER_VBLANK 8
#define RAW_BYTES 2340 /* a sector after its sync pattern: header, subheader, data, EDC/ECC */

static CdlCB sync_callback;
static CdlCB ready_callback;
static CdlCB read_callback;

static u_char drive_mode;
static unsigned int setloc_lba; /* CdlSetloc's target */
static unsigned int read_lba; /* the next sector to read */
static int reading;
static int sync_pending; /* a CdlComplete owed to the sync callback */
static int read_pending; /* a CdlComplete owed to the read callback */

static u_char sector[RAW_BYTES];

static int from_bcd(u_char b) {
    return (b >> 4) * 10 + (b & 15);
}

static u_char to_bcd(int v) {
    return (u_char)(((v / 10) << 4) | (v % 10));
}

static unsigned int loc_to_lba(const CdlLOC *loc) {
    int sectors = (from_bcd(loc->minute) * 60 + from_bcd(loc->second)) * 75 + from_bcd(loc->sector);

    return sectors >= 150 ? (unsigned int)(sectors - 150) : 0;
}

static void lba_to_loc(unsigned int lba, CdlLOC *loc) {
    unsigned int sectors = lba + 150;

    loc->minute = to_bcd((int)(sectors / (60 * 75)));
    loc->second = to_bcd((int)(sectors / 75 % 60));
    loc->sector = to_bcd((int)(sectors % 75));
    loc->track = 0;
}

int CdInit(void) {
    sync_callback = ready_callback = read_callback = NULL;
    reading = sync_pending = read_pending = 0;
    drive_mode = 0;
    return 1;
}

int CdSetDebug(int level) {
    (void)level;
    return 0;
}

static int command(u_char com, u_char *param, u_char *result) {
    if (port_options.verbose > 1) {
        port_log("[cd] command 0x%02x param %02x %02x %02x mode 0x%02x lba %u\n", com,
            param ? param[0] : 0, param ? param[1] : 0, param ? param[2] : 0, drive_mode, read_lba);
    }
    switch (com) {
    case CdlSetloc:
        if (param != NULL) {
            setloc_lba = loc_to_lba((CdlLOC *)param);
        }
        break;
    case CdlSeekL:
        if (param != NULL) {
            setloc_lba = loc_to_lba((CdlLOC *)param);
        }
        reading = 0;
        read_lba = setloc_lba;
        sync_pending = 1;
        break;
    case CdlReadN:
    case CdlReadS:
        if (param != NULL) {
            setloc_lba = loc_to_lba((CdlLOC *)param);
        }
        read_lba = setloc_lba;
        reading = 1;
        break;
    case CdlPause:
    case CdlStop:
        reading = 0;
        sync_pending = 1;
        break;
    case CdlSetmode:
        if (param != NULL) {
            drive_mode = param[0];
        }
        break;
    case CdlSetfilter:
        break;
    case CdlGetlocL:
        if (result != NULL) {
            memcpy(result, sector, 8); /* the current sector's header and subheader */
        }
        break;
    default:
        port_log("[cd] command 0x%02x not handled\n", com);
        PORT_STUB();
        break;
    }
    return 1;
}

int CdControl(u_char com, u_char *param, u_char *result) {
    return command(com, param, result);
}

int CdControlF(u_char com, u_char *param) {
    return command(com, param, NULL);
}

int CdControlB(u_char com, u_char *param, u_char *result) {
    int ok = command(com, param, result);

    /* blocking: the command has completed by the time it returns */
    sync_pending = 0;
    return ok;
}

CdlCB CdSyncCallback(CdlCB func) {
    CdlCB old = sync_callback;

    sync_callback = func;
    return old;
}

CdlCB CdReadyCallback(CdlCB func) {
    CdlCB old = ready_callback;

    ready_callback = func;
    return old;
}

CdlCB CdReadCallback(CdlCB func) {
    CdlCB old = read_callback;

    read_callback = func;
    return old;
}

static void deliver_sync(void) {
    if (sync_pending) {
        sync_pending = 0;
        if (sync_callback != NULL) {
            u_char result[8] = { 0x02 };

            sync_callback(CdlComplete, result);
        }
    }
}

static void deliver_read(void) {
    if (read_pending) {
        read_pending = 0;
        if (read_callback != NULL) {
            u_char result[8] = { 0x02 };

            read_callback(CdlComplete, result);
        }
    }
}

/* reads one sector into the buffer and gives it to the ready callback */
static void deliver_sector(void) {
    u_char result[8] = { 0x22 };

    if (port_disc_read_raw(read_lba, sector) != 0) {
        reading = 0;
        if (ready_callback != NULL) {
            ready_callback(CdlDiskError, result);
        }
        return;
    }
    read_lba++;
    /* real-time reads send audio sectors (submode bit 2) to the sound hardware */
    if ((drive_mode & CdlModeRT) && (sector[6] & 0x04)) {
        return;
    }
    if (ready_callback != NULL) {
        ready_callback(CdlDataReady, result);
    }
}

void port_cd_vblank(void) {
    int i;

    deliver_sync();
    deliver_read();
    for (i = 0; i < SECTORS_PER_VBLANK && reading; i++) {
        deliver_sector();
        /* a callback may have issued a command */
        deliver_sync();
    }
}

int CdSync(int mode, u_char *result) {
    if (mode == 0) {
        deliver_sync();
    }
    if (result != NULL) {
        result[0] = 0x02;
    }
    return sync_pending ? 0 : CdlComplete;
}

/*
 * `size` words of the current sector: with CdlModeSize1 the 2340 bytes after the
 * sync pattern (header and subheader first), otherwise the 2048 data bytes.
 * Each call starts again at the start of the sector: LIBCD's CdGetSector asks
 * the drive for the sector's data anew (the "want data" request), which
 * reloads the drive's data buffer from its start. The game relies on it: its
 * request ring reads the first 3 words of a sector (the file header), then
 * the whole sector again from its start, and checksums what it read.
 */
int CdGetSector(void *madr, int size) {
    unsigned int base = (drive_mode & CdlModeSize1) ? 0 : 12;
    unsigned int bytes = (unsigned int)size * 4;

    if (base + bytes > RAW_BYTES) {
        bytes = RAW_BYTES - base;
    }
    memcpy(madr, sector + base, bytes);
    port_overlay_copied(madr, bytes);
    return 1;
}

int CdRead(int sectors, u_long *buf, int mode) {
    unsigned int size = (mode & CdlModeSize1) ? 2340 : 2048;
    unsigned int skip = (mode & CdlModeSize1) ? 0 : 12;
    u_char *dst = (u_char *)buf;
    int i;

    drive_mode = (u_char)mode;
    read_lba = setloc_lba;
    for (i = 0; i < sectors; i++) {
        if (port_disc_read_raw(read_lba++, sector) != 0) {
            return 0;
        }
        memcpy(dst, sector + skip, size);
        port_overlay_copied(dst, size);
        dst += size;
    }
    setloc_lba = read_lba;
    read_pending = 1;
    return 1;
}

int CdReadSync(int mode, u_char *result) {
    (void)mode;
    if (result != NULL) {
        result[0] = 0x02;
    }
    deliver_read();
    return 0;
}

/* the file's position and size from the disc's ISO 9660 directory */
CdlFILE *CdSearchFile(CdlFILE *fp, char *name) {
    unsigned int lba;
    unsigned int size;
    const char *base = name;
    const char *p;
    int i;

    if (port_disc_find(name, &lba, &size) != 0) {
        port_log("[cd] CdSearchFile: %s not found\n", name);
        return NULL;
    }
    lba_to_loc(lba, &fp->pos);
    fp->size = size;
    for (p = name; *p != '\0'; p++) {
        if (*p == '\\') {
            base = p + 1;
        }
    }
    for (i = 0; i < 15 && base[i] != '\0'; i++) {
        fp->name[i] = base[i];
    }
    fp->name[i] = '\0';
    return fp;
}
