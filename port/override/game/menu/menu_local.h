/*
 * The port's version of the decomp's game/menu/menu_local.h (this directory is
 * searched before decomp/include, and the guard is the decomp's): the menu
 * screens' CD file buffer.
 *
 * Retail spells the buffer as the bytes after cd_state, where the PS1 link puts
 * cd_file_buffer. The host's linker places them as it likes: cd_state is 0x1008
 * bytes here and cd_file_buffer is aligned past it, so the bytes after
 * cd_state would start in the padding and run 8 bytes past the buffer's end
 * into the next variable (or anywhere, on another linker). The screens use the
 * buffer by its name instead.
 */
#ifndef ST_MENU_LOCAL_H
#define ST_MENU_LOCAL_H

#include <sys/types.h>

extern u_long cd_file_buffer[];
#define CD_BUFFER ((u_long *)cd_file_buffer)

#endif
