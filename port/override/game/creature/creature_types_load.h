#ifndef GAME_CREATURE_TYPES_LOAD_H
#define GAME_CREATURE_TYPES_LOAD_H

/*
 * The port's copy of the decomp's include/game/creature/creature_types_load.h.
 * The area file's block holds 16 records of the PS1's 192 bytes (scripts[24]
 * as 32-bit offsets at 0x60) and then 8192 bytes of script data; here
 * CreatureType's scripts are 64-bit pointers, so port_creature_types_load
 * (game/st_creature_types.c) converts the records one by one.
 */
void port_creature_types_load(const void *src);

#define CREATURE_TYPES_LOAD(src) port_creature_types_load(src)

#endif
