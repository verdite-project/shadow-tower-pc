/*
 * The game's disc image (port/platform/disc.c): a raw .bin (2352-byte
 * sectors, mode 2), the .bin a .cue names, or a 2048-byte .iso. Safe to
 * include from game code.
 */
#ifndef PORT_DISC_H
#define PORT_DISC_H

/* opens the image; 0 on success */
int port_disc_open(const char *path);
/* reads sector `lba` (counted from the start of the data track, no 150 lead-in):
 * the 2340 bytes after the sync pattern (header, subheader, data, EDC/ECC), as a
 * mode 2 sector holds them. 0 on success. */
int port_disc_read_raw(unsigned int lba, unsigned char out[2340]);
/* finds a file by its ISO 9660 path ("\ST\COM\FDAT.T;1"): its first sector and size; 0 on success */
int port_disc_find(const char *path, unsigned int *lba, unsigned int *size);

#endif
