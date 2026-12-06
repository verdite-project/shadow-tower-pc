/*
 * The automap's markers on synthetic things (port/automap/automap_markers.c, docs/AUTOMAP.md "Tests"): each kind's
 * marker and label, locks and keys by name, the warps' area names, the creatures only with their cheat and their
 * names only once in the creature book, hidden items only with the items cheat, and the placing on a plan (the floor
 * under a marker, the fog); the cheats (M6): each flag shows only its own, the guide's hints and the ids, the lock
 * groups and the script's map blocks. Run from test_plan.c's main. The names and hints are the test's own, not the
 * game's.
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

/* the test's guide: one hint for area 3's object #4 and one for its creature #9 */
static const char *test_hint(int area, int source, int index) {
    if (area == 3 && source == PORT_AUTOMAP_THING_OBJECT && index == 4) {
        return "TEST HINT: PULL THE LEVER";
    }
    if (area == 3 && source == PORT_AUTOMAP_THING_CREATURE && index == 9) {
        return "TEST HINT: ITS WEAK SIDE";
    }
    return NULL;
}

static const AmapNames names = { area_name, item_name, creature_name, test_hint };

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
    *count = amap_markers_build(&t, 1, 3, &names, (items ? AMAP_CHEAT_ITEMS : 0) | (creatures ? AMAP_CHEAT_CREATURES : 0),
        m, 2);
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
    CHECK(n == 1 && m.kind == PORT_AUTOMAP_MARK_ENEMY &&
              strcmp(m.text, "TEST BEAST\nHP 30 / 40\nNot in your creature book yet") == 0,
        "not in the book: named with the cheat (M6), and not in the book: %s", m.text);
    t.known = 1;
    m = one(t, 0, 1, &n);
    CHECK(strcmp(m.text, "TEST BEAST\nHP 30 / 40") == 0, "in the book: its name: %s", m.text);
    t.state = 0;
    one(t, 0, 0, &n);
    CHECK(n == 0, "a creature waiting to spawn: not without the cheat");
    m = one(t, 0, 1, &n);
    CHECK(n == 1 && (m.flags & PORT_AUTOMAP_MARK_FAINT) && strcmp(m.text, "TEST BEAST\nNot here now: it may appear here") == 0,
        "waiting, with the creatures cheat: faint, where it may appear: %s", m.text);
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

static int has_line(const char *text, const char *line) {
    const char *p = strstr(text, line);
    size_t n = strlen(line);

    return p != NULL && (p == text || p[-1] == '\n') && (p[n] == 0 || p[n] == '\n');
}

/* each cheat flag shows its own and nothing else; the hints; the ids */
static void test_cheats(void) {
    PortAutomapThing list[6];
    PortAutomapMarker m[8];
    const int all = AMAP_CHEAT_ITEMS | AMAP_CHEAT_CREATURES | AMAP_CHEAT_SECRETS | AMAP_CHEAT_HINTS | AMAP_CHEAT_IDS;
    int n, k;

    /* a group gate (#4, group 0xf1), two doors of its group (a door and a gate) and one of another, an item gate hiding
     * table C entry 2, and that item, hidden */
    list[0] = object(52, 255, 0);
    list[0].index = 4;
    list[0].link = 0xf1;
    list[1] = object(0, 0xf1, 0);
    list[1].index = 5;
    list[2] = object(50, 0xf1, 0);
    list[2].index = 6;
    list[3] = object(0, 0xf2, 0);
    list[3].index = 7;
    list[4] = object(51, 255, 0);
    list[4].index = 8;
    list[4].link = 2;
    list[5] = thing(PORT_AUTOMAP_THING_ITEM, 100, 4);
    list[5].index = 2;

    n = amap_markers_build(list, 6, 3, &names, 0, m, 8);
    CHECK(n == 5, "no cheat: the hidden item left out: %d", n);
    for (k = 0; k < n; k++) {
        CHECK(m[k].group == -1 && !(m[k].flags & PORT_AUTOMAP_MARK_CHEAT) && !strstr(m[k].text, "(object #") &&
                  !strstr(m[k].text, "TEST HINT") && !strstr(m[k].text, "Hides"),
            "no cheat: nothing extra: %s", m[k].text);
    }
    CHECK(m[0].flags & PORT_AUTOMAP_MARK_HINT, "a hinted marker is flagged without the cheat (no line)");

    n = amap_markers_build(list, 6, 3, &names, AMAP_CHEAT_SECRETS, m, 8);
    CHECK(n == 5 && m[0].group == 0xf1 && (m[0].flags & PORT_AUTOMAP_MARK_OPENER) &&
              has_line(m[0].text, "Opens 2 doors and gates with it (linked)"),
        "secrets: the group gate opens two: %s", m[0].text);
    CHECK(m[1].group == 0xf1 && has_line(m[1].text, "A group gate opens it (linked)") && m[2].group == 0xf1,
        "secrets: its door and gate linked: %s", m[1].text);
    CHECK(m[3].group == 0xf2, "a door of a group with no gate here: its group");
    CHECK(!strstr(m[4].text, "Hides"), "secrets alone: not what a gate hides");

    n = amap_markers_build(list, 6, 3, &names, AMAP_CHEAT_ITEMS, m, 8);
    CHECK(n == 6 && has_line(m[4].text, "Hides TEST SWORD") && m[0].group == -1,
        "items: the hidden item, and what its gate hides: %s", m[4].text);

    n = amap_markers_build(list, 6, 3, &names, AMAP_CHEAT_HINTS, m, 8);
    CHECK(n == 5 && has_line(m[0].text, "TEST HINT: PULL THE LEVER") && (m[0].flags & PORT_AUTOMAP_MARK_HINT) &&
              !strstr(m[1].text, "TEST HINT"),
        "hints: the hint on object #4 only: %s", m[0].text);
    n = amap_markers_build(list, 6, 5, &names, AMAP_CHEAT_HINTS, m, 8);
    CHECK(!strstr(m[0].text, "TEST HINT") && !(m[0].flags & PORT_AUTOMAP_MARK_HINT), "another area: not its hint");

    n = amap_markers_build(list, 6, 3, &names, AMAP_CHEAT_IDS, m, 8);
    CHECK(has_line(m[0].text, "(object #4 in area 3)") && has_line(m[3].text, "(object #7 in area 3)") &&
              !strstr(m[0].text, "TEST HINT"),
        "ids: each marker's entry: %s", m[0].text);

    n = amap_markers_build(list, 6, 3, &names, all, m, 8);
    CHECK(n == 6 && has_line(m[5].text, "(item #2 in area 3)"), "all: the item's id: %s", m[5].text);

    /* a creature with a hint is shown with the hints cheat alone; its drops with the items cheat */
    list[0] = thing(PORT_AUTOMAP_THING_CREATURE, 5, 1);
    list[0].index = 9;
    list[0].hp = list[0].max_hp = 10;
    list[0].drops[0] = 100;
    list[0].drop_chances[0] = 25;
    list[0].drops[1] = list[0].drops[2] = 0xffff;
    n = amap_markers_build(list, 1, 3, &names, 0, m, 8);
    CHECK(n == 0, "a creature: not without a cheat");
    n = amap_markers_build(list, 1, 3, &names, AMAP_CHEAT_HINTS, m, 8);
    CHECK(n == 1 && has_line(m[0].text, "TEST HINT: ITS WEAK SIDE") && !strstr(m[0].text, "May drop"),
        "a creature with a hint: shown with the hints cheat: %s", m[0].text);
    n = amap_markers_build(list, 1, 3, &names, AMAP_CHEAT_CREATURES | AMAP_CHEAT_ITEMS, m, 8);
    CHECK(n == 1 && has_line(m[0].text, "May drop TEST SWORD (25%)"), "its drop with the items cheat: %s", m[0].text);

    /* an object the area's script has taken out: only with the secrets cheat, faint */
    list[0] = object(237, 7, 0);
    list[0].absent = 1;
    n = amap_markers_build(list, 1, 3, &names, AMAP_CHEAT_ITEMS | AMAP_CHEAT_CREATURES, m, 8);
    CHECK(n == 0, "a way out the script took out: not shown");
    n = amap_markers_build(list, 1, 3, &names, AMAP_CHEAT_SECRETS, m, 8);
    CHECK(n == 1 && (m[0].flags & PORT_AUTOMAP_MARK_FAINT) && strstr(m[0].text, "Not here now"),
        "with secrets: faint: %s", m[0].text);
    /* an object an area's script opens (area 28's #1, from the overlays' survey) */
    list[0] = object(0, 254, 0);
    list[0].index = 1;
    n = amap_markers_build(list, 1, 28, &names, AMAP_CHEAT_SECRETS, m, 8);
    CHECK(n == 1 && has_line(m[0].text, "The area's script opens it (no key)"), "a door a script opens: %s",
        m[0].text);
    n = amap_markers_build(list, 1, 28, &names, 0, m, 8);
    CHECK(!strstr(m[0].text, "script"), "not without the cheat: %s", m[0].text);
}

/* the map blocks an area's script swaps: area 27's block 38, with the secrets cheat */
static void test_secret_blocks(void) {
    static unsigned char records[512 * 12];
    PortAutomapMarker m[4];
    int n;

    memset(records, 0, sizeof records);
    records[38 * 12 + 8] = 50; /* cell (50, 2, 60), y_offset 128 */
    records[38 * 12 + 9] = 2;
    records[38 * 12 + 10] = 60;
    records[38 * 12 + 11] = 128;
    n = amap_markers_secrets(27, records, 0, m, 4);
    CHECK(n == 0, "not without the secrets cheat");
    n = amap_markers_secrets(12, records, AMAP_CHEAT_SECRETS, m, 4);
    CHECK(n == 0, "another area has none");
    n = amap_markers_secrets(27, records, AMAP_CHEAT_SECRETS | AMAP_CHEAT_IDS, m, 4);
    CHECK(n == 1 && m[0].kind == PORT_AUTOMAP_MARK_SECRET && m[0].x == 50 * 4096 + 2048 && m[0].z == 60 * 4096 + 2048 &&
              m[0].y == 2 * 4096 && has_line(m[0].text, "(block #38 in area 27)"),
        "area 27: block 38's middle: %d at %.0f %.0f %.0f: %s", n, (double)m[0].x, (double)m[0].y, (double)m[0].z,
        m[0].text);
    records[38 * 12 + 8] = 255;
    n = amap_markers_secrets(27, records, AMAP_CHEAT_SECRETS, m, 4);
    CHECK(n == 0, "an unused record: none");
}

int test_markers_run(void) {
    test_objects();
    test_items_and_creatures();
    test_place();
    test_cheats();
    test_secret_blocks();
    if (failures == 0) {
        printf("automap markers: all tests passed\n");
    }
    return failures;
}
