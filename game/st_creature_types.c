/* The area file's creature type records, from the PS1's layout to the port's
 * (port/override/game/creature/creature_types_load.h). */
#include <kf/lib/null.h>
#include <kf/lib/types.h>
#include <sys/types.h>
#include <LIBGTE.H>
#include <LIBGPU.H>
#include <MEMORY.H>
#include <game/world/vis.h>
#include <game/creature/creature_types_load.h>

#define RAW_RECORD_BYTES 192 /* the PS1's sizeof(CreatureType) */
#define RAW_SCRIPTS 0x60 /* the PS1's offsetof(CreatureType, scripts): the same here */
#define RAW_TYPES 16

_Static_assert(__builtin_offsetof(CreatureType, scripts) == RAW_SCRIPTS, "CreatureType's fields before scripts");

void port_creature_types_load(const void *src) {
    const u8 *raw = (const u8 *)src;
    int linking = 1;
    int i;
    int j;

    memset(vis_table_a.types, 0, sizeof(vis_table_a.types));
    memcpy(vis_table_a.script_data, raw + RAW_TYPES * RAW_RECORD_BYTES, sizeof(vis_table_a.script_data));
    for (i = 0; i < RAW_TYPES; i++) {
        const u8 *r = raw + i * RAW_RECORD_BYTES;
        CreatureType *t = &vis_table_a.types[i];

        memcpy(t, r, RAW_SCRIPTS);
        /* retail links the records up to the first whose first byte is 0xff
         * (creature_types_link_scripts); the rest are unused: left with no scripts */
        if (t->unk00 == 0xff) {
            linking = 0;
        }
        for (j = 0; j < 24 && linking; j++) {
            s32 offset;

            memcpy(&offset, r + RAW_SCRIPTS + j * 4, 4);
            t->scripts[j] = offset == -1 ? NULL : (CreatureScript *)(vis_table_a.script_data + offset);
        }
    }
}
