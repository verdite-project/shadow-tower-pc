/*
 * FDAT.T members read on the host's behalf (port/include/port/automap.h): the teleport's scan of every area's
 * object records (game/st_teleport.c) and the automap's areas off the disc (port/automap/automap.c).
 *
 * The member table is ST.EXE's own (cd_state.archives, filled by game_load_common_data); the sectors are read
 * raw from the disc image, not through the game's CD layer, so nothing in the game's state changes.
 */
#include <kf/lib/types.h>
#include <kf/lib/null.h>
#include <game/cd/cd.h>
#include <game/cd/archives.h>
#include <port/automap.h>
#include <port/disc.h>
#include <port/host.h>

extern int port_program_current; /* game/st_overlay.c */

int st_fdat_ready(void) {
    return port_program_current == 3 && cd_state.archives[ARCHIVE_FDAT].sectors != NULL;
}

int st_fdat_read_member(int member, unsigned char *buf, int max) {
    static unsigned int fdat_lba, fdat_size;
    StArchive *a = &cd_state.archives[ARCHIVE_FDAT];
    unsigned int first;
    int sectors;
    unsigned char raw[2340];
    int i;

    if (!st_fdat_ready() || member < 0) {
        return -1;
    }
    first = a->sectors[member];
    sectors = a->sectors[member + 1] - a->sectors[member];
    /* cd_archive_open's path (src/game/cd/cd_file.c) */
    if (fdat_lba == 0 && port_disc_find("\\ST\\COM\\FDAT.T", &fdat_lba, &fdat_size) != 0) {
        port_log("[fdat] no ST\\COM\\FDAT.T on the disc\n");
        return -1;
    }
    if (sectors <= 0 || sectors * 2048 > max) {
        return -1;
    }
    for (i = 0; i < sectors; i++) {
        if (port_disc_read_raw(fdat_lba + first + i, raw) != 0) {
            return -1;
        }
        memcpy(buf + i * 2048, raw + 12, 2048);
    }
    return sectors * 2048;
}
