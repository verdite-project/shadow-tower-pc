/*
 * The automap's markers (port/automap/automap_markers.c, docs/AUTOMAP.md "Markers").
 *
 * Pure code, like the plan builder and the fog: no game headers, no host library but the C library. The game's side
 * copies its tables' entries out (st_automap_read_things); this turns them into markers with hover labels, and
 * places them on the plan (their floor, and whether the player has seen it).
 */
#ifndef PORT_AUTOMAP_MARKERS_H
#define PORT_AUTOMAP_MARKERS_H

#include <port/automap.h>

#ifdef __cplusplus
extern "C" {
#endif

/* the game's names (port/include/port/names.h; the unit test its own): NULL or "" when it has none */
typedef struct {
    const char *(*area)(int area);
    const char *(*item)(int item);
    const char *(*creature)(int kind);
} AmapNames;

#define AMAP_DOOR_WIDTH 1536.0f /* a door's width on the map: a corridor's */

/* the markers of `n` things of area `here` into out (at most max): their count. Creatures only with creatures_cheat
 * (people, who talk, always while they are there); items hidden until their gate opens only with items_cheat */
int amap_markers_build(const PortAutomapThing *things, int n, int here, const AmapNames *names, int items_cheat,
    int creatures_cheat, PortAutomapMarker *out, int max);

/* places the markers on the plan: each gets the floor under it (y), and is kept only when the player has seen
 * a floor near it (or with reveal); the list is compacted, its new count returned */
int amap_markers_place(PortAutomapMarker *list, int n, const PortAutomapPlan *plan, int reveal);

#ifdef __cplusplus
}
#endif

#endif
