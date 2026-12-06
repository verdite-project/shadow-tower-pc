/*
 * The automap's fog of war on synthetic plans (port/automap/automap_fog.c, docs/AUTOMAP.md "Tests"): the reveal's
 * reach, a wall that stops it, a floor above that it does not climb to, the walked marks, the file form's round trip
 * (and a plan with other bounds made from it), bad files. Run from test_plan.c's main.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "automap_fog.h"
#include "automap_plan.h"

static int failures;

#define CHECK(cond, ...)                                                                                     \
    do {                                                                                                     \
        if (!(cond)) {                                                                                       \
            printf("FAIL %s:%d: ", __FILE__, __LINE__);                                                      \
            printf(__VA_ARGS__);                                                                             \
            printf("\n");                                                                                    \
            failures++;                                                                                      \
        }                                                                                                    \
    } while (0)

#define BX 8 /* blocks across (x) */
#define BZ 2 /* and down (z) */
#define FLOOR_Y 40960
#define UPPER_BLOCK 100 /* the record of the floor above, over block (5, 0) */

static unsigned char records[AMAP_RECORDS * AMAP_RECORD_BYTES];

/* blocks (bi, bj) at cells (10 + bi, 10, 10 + bj): record bj * BX + bi; one more floor 4096 over block (5, 0) */
static void make_records(void) {
    int bi, bj, r;

    memset(records, 0, sizeof records);
    for (r = 0; r < AMAP_RECORDS; r++) {
        records[r * AMAP_RECORD_BYTES + 8] = 255;
    }
    for (bj = 0; bj < BZ; bj++) {
        for (bi = 0; bi < BX; bi++) {
            unsigned char *rec = records + (bj * BX + bi) * AMAP_RECORD_BYTES;

            rec[0] = 1;
            rec[8] = (unsigned char)(10 + bi);
            rec[9] = 10;
            rec[10] = (unsigned char)(10 + bj);
            rec[11] = 128;
        }
    }
    records[UPPER_BLOCK * AMAP_RECORD_BYTES + 0] = 2;
    records[UPPER_BLOCK * AMAP_RECORD_BYTES + 8] = 15;
    records[UPPER_BLOCK * AMAP_RECORD_BYTES + 9] = 9;
    records[UPPER_BLOCK * AMAP_RECORD_BYTES + 10] = 10;
    records[UPPER_BLOCK * AMAP_RECORD_BYTES + 11] = 128;
}

/* a plan over the blocks with `margin` empty cells around them; a wall across x at block cell wall_i (-1: none) */
static void make_plan(PortAutomapPlan *p, int margin, int wall_i) {
    int w = BX * 16 + 2 * margin, h = BZ * 16 + 2 * margin, i, j, c;

    memset(p, 0, sizeof *p);
    p->area = 5;
    p->x0 = (float)((10 << 12) - 2048 - margin * 256);
    p->z0 = (float)((10 << 12) - 2048 - margin * 256);
    p->width = w;
    p->height = h;
    p->layers = malloc((size_t)w * h * PORT_AUTOMAP_LAYERS * sizeof *p->layers);
    p->solid_top = malloc((size_t)w * h * PORT_AUTOMAP_SOLIDS * sizeof(int));
    p->solid_bottom = malloc((size_t)w * h * PORT_AUTOMAP_SOLIDS * sizeof(int));
    p->seen = calloc((size_t)w * h, 1);
    for (c = 0; c < w * h * PORT_AUTOMAP_LAYERS; c++) {
        p->layers[c].y = PORT_AUTOMAP_NO_Y;
        p->layers[c].kind = PORT_AUTOMAP_NONE;
        p->layers[c].flags = 0;
        p->layers[c].block = 0;
    }
    for (c = 0; c < w * h * PORT_AUTOMAP_SOLIDS; c++) {
        p->solid_top[c] = p->solid_bottom[c] = PORT_AUTOMAP_NO_Y;
    }
    for (j = 0; j < BZ * 16; j++) {
        for (i = 0; i < BX * 16; i++) {
            PortAutomapLayer *l = &p->layers[((size_t)(j + margin) * w + i + margin) * PORT_AUTOMAP_LAYERS];
            int bi = i / 16, n = 0;

            if (bi == 5 && j < 16) {
                l[n].y = FLOOR_Y - 4096; /* the floor above (the highest first) */
                l[n].kind = PORT_AUTOMAP_FLOOR;
                l[n].block = UPPER_BLOCK;
                n++;
            }
            l[n].y = FLOOR_Y;
            l[n].kind = PORT_AUTOMAP_FLOOR;
            l[n].block = (unsigned short)((j / 16) * BX + bi);
            if (i == wall_i) {
                l[n].flags |= PORT_AUTOMAP_WALL;
            }
        }
    }
}

/* the bit of block cell (i, j)'s layer at height y in plan p */
static int seen_at(const PortAutomapPlan *p, int margin, int i, int j, int y) {
    size_t cell = (size_t)(j + margin) * p->width + i + margin;
    const PortAutomapLayer *l = &p->layers[cell * PORT_AUTOMAP_LAYERS];
    int n;

    for (n = 0; n < PORT_AUTOMAP_LAYERS && l[n].y != PORT_AUTOMAP_NO_Y; n++) {
        if (l[n].y == y) {
            return (p->seen[cell] >> n) & 1;
        }
    }
    return -1;
}

static int walked_at(const PortAutomapPlan *p, int margin, int i, int j) {
    size_t cell = (size_t)(j + margin) * p->width + i + margin;
    const PortAutomapLayer *l = &p->layers[cell * PORT_AUTOMAP_LAYERS];
    int n;

    for (n = 0; n < PORT_AUTOMAP_LAYERS && l[n].y != PORT_AUTOMAP_NO_Y; n++) {
        if (l[n].y == FLOOR_Y) {
            return (l[n].flags & PORT_AUTOMAP_WALKED) != 0;
        }
    }
    return -1;
}

/* the world point at the centre of block cell (i, j) */
static float wx(int i) {
    return (float)((10 << 12) - 2048) + ((float)i + 0.5f) * 256.0f;
}

static float wz(int j) {
    return (float)((10 << 12) - 2048) + ((float)j + 0.5f) * 256.0f;
}

static void test_reach(void) {
    PortAutomapPlan p;
    AmapFog fog;
    unsigned int v;

    memset(&fog, 0, sizeof fog);
    make_plan(&p, 0, -1);
    amap_fog_apply(&fog, &p, records);
    CHECK(seen_at(&p, 0, 20, 8, FLOOR_Y) == 0, "nothing seen before the reveal");
    v = p.version;
    CHECK(amap_fog_reveal(&fog, &p, records, wx(20), FLOOR_Y, wz(8), 3 * 4096.0f) == 1, "the first reveal sees");
    CHECK(p.version != v, "the plan's version moves on");
    CHECK(seen_at(&p, 0, 20, 8, FLOOR_Y) == 1, "the player's cell");
    CHECK(seen_at(&p, 0, 60, 8, FLOOR_Y) == 1, "40 cells (2.5 blocks) away");
    CHECK(seen_at(&p, 0, 20 + 52, 8, FLOOR_Y) == 0, "52 cells (3.25 blocks) away: fog");
    CHECK(seen_at(&p, 0, 0, 0, FLOOR_Y) == 1, "the corner, 22 cells away");
    CHECK(amap_fog_reveal(&fog, &p, records, wx(20), FLOOR_Y, wz(8), 3 * 4096.0f) == 0, "nothing new the second time");
    CHECK(amap_fog_count(&fog, 5, 0) > 2000 && amap_fog_count(&fog, 6, 0) == 0, "the fog holds it, in area 5 only");
    amap_fog_reveal(&fog, &p, records, wx(74), FLOOR_Y, wz(8), 3 * 4096.0f);
    CHECK(seen_at(&p, 0, 85, 8, FLOOR_Y) == 1, "the floor goes on under the floor above");
    CHECK(seen_at(&p, 0, 85, 8, FLOOR_Y - 4096) == 0, "the floor 4096 above is not climbed to");
    amap_fog_clear(&fog);
    amap_plan_free(&p);
}

static void test_wall(void) {
    PortAutomapPlan p;
    AmapFog fog;

    memset(&fog, 0, sizeof fog);
    make_plan(&p, 0, 40);
    amap_fog_apply(&fog, &p, records);
    amap_fog_reveal(&fog, &p, records, wx(20), FLOOR_Y, wz(8), 6 * 4096.0f);
    CHECK(seen_at(&p, 0, 39, 8, FLOOR_Y) == 1, "the floor before the wall");
    CHECK(seen_at(&p, 0, 40, 8, FLOOR_Y) == 1, "the wall itself");
    CHECK(seen_at(&p, 0, 41, 8, FLOOR_Y) == 0, "behind the wall: fog");
    CHECK(seen_at(&p, 0, 70, 20, FLOOR_Y) == 0, "far behind it: fog");
    amap_fog_clear(&fog);
    amap_plan_free(&p);
}

static void test_walk_and_file(void) {
    PortAutomapPlan p, q;
    AmapFog fog, back;
    unsigned char *data = NULL, *again = NULL;
    size_t size, size2;
    int i, j, same = 1;

    memset(&fog, 0, sizeof fog);
    memset(&back, 0, sizeof back);
    make_plan(&p, 0, 40);
    amap_fog_apply(&fog, &p, records);
    CHECK(amap_fog_walk(&fog, &p, records, wx(10), FLOOR_Y, wz(5)) == 1, "a walk marks");
    CHECK(amap_fog_walk(&fog, &p, records, wx(10), FLOOR_Y, wz(5)) == 0, "once");
    CHECK(amap_fog_walk(&fog, &p, records, wx(11), FLOOR_Y + 2000, wz(5)) == 0, "not when far over the floor");
    CHECK(walked_at(&p, 0, 10, 5) == 1 && walked_at(&p, 0, 11, 5) == 0, "the walked flag");
    CHECK(amap_fog_count(&fog, 5, 1) == 1, "one walked cell in the fog (%d)", amap_fog_count(&fog, 5, 1));
    /* a secret door's doorway walked through (M7): a walked mark near, where the plan has no floor */
    CHECK(amap_fog_walked_near(&fog, 5, records, NULL, wx(10), FLOOR_Y, wz(5), 512.0f) == 1, "walked near");
    CHECK(amap_fog_walked_near(&fog, 5, records, NULL, wx(14), FLOOR_Y, wz(5), 512.0f) == 0, "not 4 cells off");
    CHECK(amap_fog_walked_near(&fog, 6, records, NULL, wx(10), FLOOR_Y, wz(5), 512.0f) == 0, "not in another area");
    CHECK(amap_fog_walked_near(&fog, 5, records, NULL, wx(10), FLOOR_Y + 9000, wz(5), 512.0f) == 0, "not far below");
    CHECK(amap_fog_walked_near(&fog, 5, records, &p, wx(10), FLOOR_Y, wz(5), 512.0f) == 0,
          "not where the plan has a floor (no gap: an ordinary walk)");
    {
        long c = amap_plan_cell(&p, wx(10), wz(5));
        PortAutomapLayer keep[PORT_AUTOMAP_LAYERS];
        memcpy(keep, &p.layers[c * PORT_AUTOMAP_LAYERS], sizeof keep);
        for (i = 0; i < PORT_AUTOMAP_LAYERS; i++) {
            p.layers[c * PORT_AUTOMAP_LAYERS + i].y = PORT_AUTOMAP_NO_Y;
        }
        CHECK(amap_fog_walked_near(&fog, 5, records, &p, wx(10), FLOOR_Y, wz(5), 512.0f) == 1,
              "where the plan has a gap (the door shut)");
        memcpy(&p.layers[c * PORT_AUTOMAP_LAYERS], keep, sizeof keep);
    }
    amap_fog_reveal(&fog, &p, records, wx(10), FLOOR_Y, wz(5), 2 * 4096.0f);

    size =amap_fog_serialize(&fog, &data);
    CHECK(size > 16 && size < 4000, "the file form is small (%u bytes)", (unsigned)size);
    CHECK(amap_fog_deserialize(&back, data, size) == 0, "it reads back");
    size2 = amap_fog_serialize(&back, &again);
    CHECK(size2 == size && memcmp(data, again, size) == 0, "the same bytes again");

    /* a plan of other bounds (8 more cells around) gets the same cells from it */
    make_plan(&q, 8, 40);
    amap_fog_apply(&back, &q, records);
    for (j = 0; j < BZ * 16; j++) {
        for (i = 0; i < BX * 16; i++) {
            if (seen_at(&p, 0, i, j, FLOOR_Y) != seen_at(&q, 8, i, j, FLOOR_Y) || walked_at(&p, 0, i, j) != walked_at(&q, 8, i, j)) {
                same = 0;
            }
        }
    }
    CHECK(same, "a plan with other bounds shows the same fog");

    /* bad files leave the fog as it is */
    data[8] = 99;
    CHECK(amap_fog_deserialize(&back, data, size) != 0 && amap_fog_count(&back, 5, 1) == 1, "another version");
    data[8] = 1;
    CHECK(amap_fog_deserialize(&back, data, size - 1) != 0 && amap_fog_count(&back, 5, 1) == 1, "a short file");
    CHECK(amap_fog_deserialize(&back, (const unsigned char *)"nonsense nonsense", 17) != 0, "not a fog file");
    amap_fog_clear(&back);
    CHECK(amap_fog_empty(&back), "cleared");
    size2 = 0;
    free(again);
    size2 = amap_fog_serialize(&back, &again);
    CHECK(size2 == 16 && amap_fog_deserialize(&fog, again, size2) == 0 && amap_fog_empty(&fog), "an empty fog");
    CHECK(amap_fog_hash((const unsigned char *)"a", 1) == 0xaf63dc4c8601ec8cull, "FNV-1a 64");
    free(data);
    free(again);
    amap_fog_clear(&fog);
    amap_plan_free(&p);
    amap_plan_free(&q);
}

int test_fog_run(void) {
    make_records();
    test_reach();
    test_wall();
    test_walk_and_file();
    if (failures == 0) {
        printf("automap fog: all tests passed\n");
    }
    return failures;
}
