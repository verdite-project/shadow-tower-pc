/*
 * The automap's markers on synthetic things (port/automap/automap_markers.c, docs/AUTOMAP.md "Tests"): each kind's
 * marker and label, locks and keys by name, the warps' area names, the creatures only with their cheat and their
 * names only once in the creature book, hidden items only with the items cheat, and the placing on a plan (the floor
 * under a marker, the fog). Run from test_plan.c's main. The names are the test's own, not the game's.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "automap_markers.h"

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

static const char *area_name(int area) {
    return area == 7 ? "THE TEST HALL" : NULL;
}

static const char *item_name(int item) {
    return item == 274 ? "TEST KEY" : item == 100 ? "TEST SWORD" : NULL;
}

static const char *creature_name(int kind) {
    return kind == 5 ? "TEST BEAST" : kind == 6 ? "TEST KEEPER" : NULL;
}

static const AmapNames names = { area_name, item_name, creature_name };

static PortAutomapThing object(int kind, int lock, int state) {
    PortAutomapThing t;

    memset(&t, 0, sizeof t);
    t.source = PORT_AUTOMAP_THING_OBJECT;
    t.kind = (unsigned short)kind;
    t.lock = lock;
    t.state = state;
    t.x = 4096;
    t.z = 8192;
    return t;
}

static PortAutomapThing thing(int source, int kind, int state) {
    PortAutomapThing t;

    memset(&t, 0, sizeof t);
    t.source = (unsigned char)source;
    t.kind = (unsigned short)kind;
    t.state = state;
    return t;
}

static PortAutomapMarker one(PortAutomapThing t, int items, int creatures, int *count) {
    PortAutomapMarker m[2];

    memset(m, 0, sizeof m);
    *count = amap_markers_build(&t, 1, 3, &names, items, creatures, m, 2);
    return m[0];
}

static void test_objects(void) {
    PortAutomapMarker m;
    int n;

    m = one(object(0, 255, 0), 0, 0, &n);
    CHECK(n == 1 && m.kind == PORT_AUTOMAP_MARK_DOOR && strcmp(m.text, "Door") == 0, "a door: %d %s", m.kind, m.text);
    CHECK(m.length > 1000.0f && m.x == 4096.0f && m.z == 8192.0f, "its span and place");
    m = one(object(1, 255, 255), 0, 0, &n);
    CHECK(m.kind == PORT_AUTOMAP_MARK_DOOR && (m.flags & PORT_AUTOMAP_MARK_DONE) && strcmp(m.text, "Door\nOpen") == 0,
        "an open door: %s", m.text);
    m = one(object(0, 2, 0), 0, 0, &n);
    CHECK(m.kind == PORT_AUTOMAP_MARK_LOCKED_DOOR && strcmp(m.text, "Locked door\nKey: TEST KEY") == 0,
        "a door locked with key 274 (lock 2): %s", m.text);
    m = one(object(0, 3, 0), 0, 0, &n);
    CHECK(strcmp(m.text, "Locked door\nKey: Item 275") == 0, "a key without a name: %s", m.text);
    m = one(object(50, 251, 0), 0, 0, &n);
    CHECK(m.kind == PORT_AUTOMAP_MARK_LOCKED_DOOR && strstr(m.text, "Locked gate\nOpens from one side only (its front)"),
        "a gate opening from its front: %s", m.text);
    m = one(object(0, 0xf1, 0), 0, 0, &n);
    CHECK(strcmp(m.text, "Locked door\nOpened from elsewhere") == 0, "a group lock: %s", m.text);
    m = one(object(0, 254, 0), 0, 0, &n);
    CHECK(strcmp(m.text, "Locked door\nNo key opens it") == 0, "no key: %s", m.text);
    m = one(object(237, 7, 0), 0, 0, &n);
    CHECK(m.kind == PORT_AUTOMAP_MARK_EXIT && m.area == 7 && strncmp(m.text, "To THE TEST HALL\n", 17) == 0,
        "a warp names its area: %s", m.text);
    m = one(object(239, 9, 0), 0, 0, &n);
    CHECK(strncmp(m.text, "To Area 9\n", 10) == 0 && strstr(m.text, "walk in"), "an area without a name: %s", m.text);
    m = one(object(224, 7, 0), 0, 0, &n);
    CHECK(m.kind == PORT_AUTOMAP_MARK_EXIT && m.area == 7 && strcmp(m.text, "To THE TEST HALL\nA passage") == 0 &&
              m.x == 6144.0f && m.z == 10240.0f,
        "a passage, in the middle of its cell: %s at %.0f %.0f", m.text, (double)m.x, (double)m.z);
    m = one(object(224, 3, 0), 0, 0, &n);
    CHECK(m.kind == PORT_AUTOMAP_MARK_EXIT && strcmp(m.text, "A passage within this area") == 0,
        "a passage to the area it is in: %s", m.text);
    m = one(object(14, 255, 0), 0, 0, &n);
    CHECK(m.kind == PORT_AUTOMAP_MARK_SAVE && strcmp(m.text, "Save point") == 0, "a save point");
    m = one(object(226, 255, 0), 0, 0, &n);
    CHECK(m.kind == PORT_AUTOMAP_MARK_HEALING && strncmp(m.text, "Healing point", 13) == 0, "a healing point");
    m = one(object(225, 255, 0), 0, 0, &n);
    CHECK(m.kind == PORT_AUTOMAP_MARK_MESSAGE, "a message stone");
    one(object(236, 255, 0), 0, 0, &n);
    CHECK(n == 0, "a sound source is not marked");
}

static void test_items_and_creatures(void) {
    PortAutomapThing t;
    PortAutomapMarker m;
    int n;

    m = one(thing(PORT_AUTOMAP_THING_ITEM, 100, 2), 0, 0, &n);
    CHECK(n == 1 && m.kind == PORT_AUTOMAP_MARK_ITEM && strcmp(m.text, "TEST SWORD") == 0, "an item: %s", m.text);
    m = one(thing(PORT_AUTOMAP_THING_ITEM, 101, 2), 0, 0, &n);
    CHECK(strcmp(m.text, "Item 101") == 0, "an item without a name: %s", m.text);
    one(thing(PORT_AUTOMAP_THING_ITEM, 100, 4), 0, 0, &n);
    CHECK(n == 0, "a hidden item: only with the items cheat");
    m = one(thing(PORT_AUTOMAP_THING_ITEM, 100, 4), 1, 0, &n);
    CHECK(n == 1 && (m.flags & PORT_AUTOMAP_MARK_FAINT) && (m.flags & PORT_AUTOMAP_MARK_CHEAT), "with it: faint");
    one(thing(PORT_AUTOMAP_THING_ITEM, 100, 3), 1, 1, &n);
    CHECK(n == 0, "an item picked up");

    t = thing(PORT_AUTOMAP_THING_CREATURE, 5, 1);
    t.hp = 30;
    t.max_hp = 40;
    one(t, 1, 0, &n);
    CHECK(n == 0, "a creature: only with the creatures cheat");
    m = one(t, 0, 1, &n);
    CHECK(n == 1 && m.kind == PORT_AUTOMAP_MARK_ENEMY && strncmp(m.text, "Creature\nHP 30 / 40", 19) == 0,
        "not in the book: no name: %s", m.text);
    t.known = 1;
    m = one(t, 0, 1, &n);
    CHECK(strcmp(m.text, "TEST BEAST\nHP 30 / 40") == 0, "in the book: its name: %s", m.text);
    t.state = 0;
    one(t, 0, 1, &n);
    CHECK(n == 0, "a creature waiting to spawn");
    t.state = 3;
    one(t, 0, 1, &n);
    CHECK(n == 0, "a creature gone");
    t = thing(PORT_AUTOMAP_THING_CREATURE, 6, 2);
    t.flags = 0x2000000;
    m = one(t, 0, 0, &n);
    CHECK(n == 1 && m.kind == PORT_AUTOMAP_MARK_PERSON && strncmp(m.text, "TEST KEEPER\n", 12) == 0,
        "a person, without cheats: %s", m.text);
}

/* a plan of 8 x 8 cells from (0, 0): a floor at y 1000 everywhere, a second at -3096 over the right half; the left
 * half seen */
static void test_place(void) {
    PortAutomapPlan p;
    PortAutomapMarker list[3];
    int c, n;

    memset(&p, 0, sizeof p);
    p.width = p.height = 8;
    p.layers = malloc(64 * PORT_AUTOMAP_LAYERS * sizeof *p.layers);
    p.seen = calloc(64, 1);
    for (c = 0; c < 64 * PORT_AUTOMAP_LAYERS; c++) {
        p.layers[c].y = PORT_AUTOMAP_NO_Y;
    }
    for (c = 0; c < 64; c++) {
        int right = c % 8 >= 4;

        p.layers[c * PORT_AUTOMAP_LAYERS + right].y = 1000;
        if (right) {
            p.layers[c * PORT_AUTOMAP_LAYERS].y = -3096;
        } else {
            p.seen[c] = 1;
        }
    }
    memset(list, 0, sizeof list);
    list[0].x = 300.0f; /* the left half: seen */
    list[0].z = 300.0f;
    list[0].y = 400.0f; /* (over its floor: it gets the floor) */
    list[1].x = 1800.0f; /* the right half: not seen */
    list[1].z = 300.0f;
    list[1].y = 900.0f;
    list[2].x = 1800.0f;
    list[2].z = 1800.0f;
    list[2].y = -3200.0f; /* on the upper floor */
    n = amap_markers_place(list, 3, &p, 0);
    CHECK(n == 1 && list[0].x == 300.0f && list[0].y == 1000.0f, "only the seen one, on its floor: %d, y %.0f", n,
        (double)list[0].y);
    list[1].x = 1800.0f;
    list[1].z = 300.0f;
    list[1].y = 900.0f;
    list[2].x = 1800.0f;
    list[2].z = 1800.0f;
    list[2].y = -3200.0f;
    n = amap_markers_place(list, 3, &p, 1);
    CHECK(n == 3 && list[1].y == 1000.0f && list[2].y == -3096.0f, "the reveal cheat: all, each on its own floor: "
        "%d, %.0f %.0f", n, (double)list[1].y, (double)list[2].y);
    free(p.layers);
    free(p.seen);
}

int test_markers_run(void) {
    test_objects();
    test_items_and_creatures();
    test_place();
    if (failures == 0) {
        printf("automap markers: all tests passed\n");
    }
    return failures;
}
