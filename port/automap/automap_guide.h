/*
 * The automap's guide (port/automap/automap_guide.c, docs/AUTOMAP.md "The guide: hints"): hand-written hover hints
 * for puzzles, locks and secrets, keyed by area and table entry, shown with the hints cheat.
 *
 * Pure code: no game headers, no host library but the C library.
 */
#ifndef PORT_AUTOMAP_GUIDE_H
#define PORT_AUTOMAP_GUIDE_H

#ifdef __cplusplus
extern "C" {
#endif

/* a hint: area (as area_state.area), source (PORT_AUTOMAP_THING_OBJECT, _ITEM or _CREATURE: the table), index (the
 * entry in that table, the "(object #N)" the ids cheat shows on hover), text (one or more lines, '\n' between) */
typedef struct {
    int area, source, index;
    const char *text;
} AmapHint;

/* the hint for an entry: the shipped table's (automap_guide.c), else one read from a hints file; NULL none */
const char *amap_guide_hint(int area, int source, int index);

/* hints from a text file (--automap-hints FILE): one per line, "AREA object|item|creature INDEX text", '#' starts a
 * comment line; "\n" in the text breaks the line. They add to the shipped table (its own win). The number read, or
 * -1 when the file cannot be read (a line it cannot read is logged through warn and left out) */
int amap_guide_load(const char *path, void (*warn)(const char *line));
/* forgets the hints read from files (tests) */
void amap_guide_clear(void);

/* (tests) the shipped table, to look through it */
int amap_guide_table(const AmapHint **list);

#ifdef __cplusplus
}
#endif

#endif
