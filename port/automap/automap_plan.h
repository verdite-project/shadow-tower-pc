/*
 * The automap's floor plan builder (port/automap/automap_plan.c, docs/AUTOMAP.md "The plan").
 *
 * Pure code: it reads an area's 512 map block records (vis_records, or FDAT.T member area * 10 + 1) and its
 * collision model (area_collision_buffer, or member area * 10 + 5) as bytes and builds the plan the views draw.
 * No game headers, no host library but the C library: the unit test (port/automap/tests) feeds it synthetic
 * parts.
 */
#ifndef PORT_AUTOMAP_PLAN_H
#define PORT_AUTOMAP_PLAN_H

#include <port/automap.h>

#ifdef __cplusplus
extern "C" {
#endif

#define AMAP_RECORDS 512     /* MapBlock vis_records[512] */
#define AMAP_RECORD_BYTES 12 /* sizeof(MapBlock) */

/* builds `plan` (freed first) from the records and the collision file; area is only stored. 0, or -1 when
 * nothing could be read (no valid block, or the collision file is not one) */
int amap_plan_build(PortAutomapPlan *plan, int area, const unsigned char *records, const unsigned char *collision,
    unsigned int collision_size);
void amap_plan_free(PortAutomapPlan *plan);

/* the layout hash of the records (their parts and turns: a door's part swap changes it) */
unsigned int amap_layout_hash(int area, const unsigned char *records);

/* a valid block record: not all zero, not the unused records' cell (255, 0, 0) */
int amap_record_valid(const unsigned char *record);

/* the cell of world point (x, z), or -1 outside the plan */
long amap_plan_cell(const PortAutomapPlan *plan, float x, float z);

/* the counts docs/AUTOMAP.md and the dump test check: cells with a floor layer, layers, wall-flagged layers */
void amap_plan_counts(const PortAutomapPlan *plan, int *floor_cells, int *layers, int *wall_layers);

#ifdef __cplusplus
}
#endif

#endif
