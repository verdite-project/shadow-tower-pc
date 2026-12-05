/*
 * The draw census (comparison build only; port/include/port/draw_census.h,
 * tools/draw-census/README.md). Set ST_DRAW_CENSUS=FILE to write it at exit.
 *
 * What it counts, for each primitive the M1 reference renderer draws:
 * - a primitive in the packet buffers: the game function that allocated it. The -finstrument-
 *   functions hooks keep a shadow of the game's call stack; at every call and return the packet
 *   cursor is sampled, and the words it moved since the last sample belong to the function on top
 *   of the stack in between (an owner map of the buffers: the last allocation of a word wins, so a
 *   loop that draws one frame's primitives again finds them). Code that is not instrumented
 *   (LIBGTE's RCpoly*, an FDAT overlay) counts for its instrumented caller.
 * - any other primitive linked with addPrim/AddPrim (a global, the main-RAM arena): the function
 *   that linked it (LIBGPU.H's addPrim reports it in this build).
 * - anything else: its address, which tools/draw-census/census.py names from the program's
 *   symbols; for DrawPrim the function that called it.
 * And for each VRAM transfer (LoadImage, StoreImage, MoveImage, ClearImage) the function that
 * called it, with the pixels moved.
 *
 * A "function" is kept as a chain: the function and its CHAIN_LEN - 1 callers, so that one face
 * writer (mesh.c's) is told apart by who asked (a creature, an effect, the hands).
 *
 * Lines written: `walks N` (DrawOTag calls), `prim <how> <chain> <addr> <op> <count> <max>` (how:
 * P packet buffer, L linked with addPrim, S other memory through the OT, D DrawPrim; chain
 * comma-separated function addresses, innermost first, or 0; addr 0 for P; op the first GP0 command byte; max the most in one DrawOTag
 * walk), `vram <kind> <chain> <calls> <pixels>`. Addresses are the program's own (no ASLR:
 * docs/SAVE_STATES.md), so `llvm-nm` names them.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <port/draw_census.h>
#include <port/render_record.h>
#include "../gpu/gpu.h"

#define STACK_MAX 1024
#define CHAIN_LEN 6

typedef struct {
    const void *fn[CHAIN_LEN];
} Chain;

typedef struct {
    char how;
    uint8_t op;
    int fn;
    uintptr_t addr;
    uint64_t count;
    uint32_t walk_count, walk, max;
} PrimKey;

typedef struct {
    int kind;
    int fn;
    uint64_t calls, pixels;
} VramKey;

static int census_state; /* 0 not yet asked, 1 on, -1 off */
static const char *census_path;
static const void *stack[STACK_MAX];
static int depth;
static uintptr_t last_cur;
static int last_buf = -2;
static PrimKey *prims;
static size_t prim_count, prim_cap; /* open addressing, prim_cap a power of two */
static VramKey vram[2048];
static int vram_count;
static uint32_t walks;
/* the drawers that keep the packet cursor in the scratchpad (sp->prim) while they run */
void world_draw(void);
void model_draw(void);
void player_draw_equipment_model(void); /* only their addresses (decomp: world/world.h, model/model.h) */
static int scratch_depth;
static Chain *chains; /* chain 0: no game function */
static int chain_count, chain_cap;
static int *chain_slots; /* open addressing into chains, chain_slot_cap a power of two */
static int chain_slot_cap;

static void census_write(void);
static void census_prim(const void *prim, int from_drawprim);
static void census_walk(void);
static int chain_intern(const Chain *c);
static void owner_init(void);

static int census_on(void) {
    if (census_state == 0) {
        census_path = getenv("ST_DRAW_CENSUS");
        census_state = census_path && *census_path ? 1 : -1;
        if (census_state > 0) {
            Chain none;

            memset(&none, 0, sizeof none);
            (void)chain_intern(&none); /* chain 0 */
            owner_init();
            prim_cap = 1 << 14;
            prims = calloc(prim_cap, sizeof *prims);
            gpu_census_prim_hook = census_prim;
            gpu_census_walk_hook = census_walk;
            atexit(census_write);
        }
    }
    return census_state > 0;
}

static uint64_t chain_hash(const Chain *c) {
    uint64_t h = 0;
    int i;

    for (i = 0; i < CHAIN_LEN; i++) {
        h = (h ^ (uint64_t)(uintptr_t)c->fn[i]) * 0x9e3779b97f4a7c15ull;
    }
    return h ^ (h >> 31);
}

static int chain_intern(const Chain *c) {
    size_t i;

    if ((chain_count + 1) * 2 >= chain_slot_cap) {
        int j;

        chain_slot_cap = chain_slot_cap ? chain_slot_cap * 2 : 1 << 12;
        free(chain_slots);
        chain_slots = malloc((size_t)chain_slot_cap * sizeof *chain_slots);
        memset(chain_slots, 0xff, (size_t)chain_slot_cap * sizeof *chain_slots);
        for (j = 0; j < chain_count; j++) {
            for (i = chain_hash(&chains[j]) & (size_t)(chain_slot_cap - 1); chain_slots[i] >= 0;
                    i = (i + 1) & (size_t)(chain_slot_cap - 1)) {
            }
            chain_slots[i] = j;
        }
    }
    for (i = chain_hash(c) & (size_t)(chain_slot_cap - 1); chain_slots[i] >= 0;
            i = (i + 1) & (size_t)(chain_slot_cap - 1)) {
        if (memcmp(&chains[chain_slots[i]], c, sizeof *c) == 0) {
            return chain_slots[i];
        }
    }
    if (chain_count == chain_cap) {
        chain_cap = chain_cap ? chain_cap * 2 : 1024;
        chains = realloc(chains, (size_t)chain_cap * sizeof *chains);
    }
    chains[chain_count] = *c;
    chain_slots[i] = chain_count;
    return chain_count++;
}

/* the running game function and its callers */
static int top(void) {
    Chain c;
    int i, d = depth < STACK_MAX ? depth : STACK_MAX;

    memset(&c, 0, sizeof c);
    for (i = 0; i < CHAIN_LEN && d - 1 - i >= 0; i++) {
        c.fn[i] = stack[d - 1 - i];
    }
    return chain_intern(&c);
}

/* the packet buffers' owner map: the chain that last allocated each word (0: none) */
static int *owner;
static uintptr_t owner_lo, owner_hi;

/* primitives linked into an OT with addPrim/AddPrim (any memory): the chain that linked them */
typedef struct {
    uintptr_t addr;
    int fn;
} Link;
static Link *links;
static size_t link_count, link_cap; /* open addressing, link_cap a power of two */

static void owner_init(void) {
    void *lo, *hi;

    port_census_packet_region(&lo, &hi);
    owner_lo = (uintptr_t)lo;
    owner_hi = (uintptr_t)hi;
    owner = calloc((owner_hi - owner_lo) / 4 + 1, sizeof *owner);
}

/* the cursor moved: the words between belong to the function that ran since the last sample */
static void sample(void) {
    void *cur, *lo, *hi;
    int buf;
    uintptr_t c, a;
    int fn;

    port_census_cursor(scratch_depth > 0, &cur, &lo, &hi, &buf);
    if (buf < 0) {
        last_buf = -1;
        return;
    }
    c = (uintptr_t)cur;
    if (buf != last_buf || c == (uintptr_t)lo || c < last_cur) {
        /* a new frame (gfx_begin_frame), the other buffer, or words given back */
        last_buf = buf;
        last_cur = c;
        return;
    }
    if (c > last_cur && last_cur >= owner_lo && c <= owner_hi) {
        fn = top();
        for (a = last_cur; a < c; a += 4) {
            owner[(a - owner_lo) / 4] = fn;
        }
    }
    last_cur = c;
}

static size_t link_hash(uintptr_t a) {
    uint64_t h = (uint64_t)a * 0x9e3779b97f4a7c15ull;

    return (size_t)(h ^ (h >> 29));
}

void port_census_link(const void *prim) {
    uintptr_t a = (uintptr_t)prim;
    size_t i;

    if (census_state <= 0) {
        return;
    }
    if (a >= owner_lo && a < owner_hi) {
        return; /* the owner map knows it */
    }
    if (link_count * 2 >= link_cap) {
        Link *old = links;
        size_t old_cap = link_cap, j;

        link_cap = link_cap ? link_cap * 2 : 1 << 12;
        links = calloc(link_cap, sizeof *links);
        for (j = 0; j < old_cap; j++) {
            if (old[j].addr) {
                for (i = link_hash(old[j].addr) & (link_cap - 1); links[i].addr; i = (i + 1) & (link_cap - 1)) {
                }
                links[i] = old[j];
            }
        }
        free(old);
    }
    for (i = link_hash(a) & (link_cap - 1); links[i].addr && links[i].addr != a; i = (i + 1) & (link_cap - 1)) {
    }
    if (!links[i].addr) {
        links[i].addr = a;
        link_count++;
    }
    links[i].fn = top();
}

static int link_find(uintptr_t a) {
    size_t i;

    if (!link_cap) {
        return 0;
    }
    for (i = link_hash(a) & (link_cap - 1); links[i].addr; i = (i + 1) & (link_cap - 1)) {
        if (links[i].addr == a) {
            return links[i].fn;
        }
    }
    return 0;
}

void port_census_enter(const void *fn) {
    if (!census_on()) {
        return;
    }
    sample();
    if (depth < STACK_MAX) {
        stack[depth] = fn;
    }
    depth++;
    if (fn == (const void *)world_draw || fn == (const void *)model_draw ||
            fn == (const void *)player_draw_equipment_model) {
        scratch_depth++;
    }
}

void port_census_exit(const void *fn) {
    if (census_state <= 0) {
        return;
    }
    sample();
    if (scratch_depth > 0 && (fn == (const void *)world_draw || fn == (const void *)model_draw ||
            fn == (const void *)player_draw_equipment_model)) {
        scratch_depth--;
    }
    if (depth > 0) {
        depth--;
    }
}

/* who made a primitive drawn through an OT: its allocator, else whoever linked it (0: unknown) */
static int range_find(uintptr_t a, int *found) {
    int fn = 0;

    if (a >= owner_lo && a < owner_hi) {
        fn = owner[(a - owner_lo) / 4];
        *found = fn != 0 ? 'P' : 0;
        return fn;
    }
    fn = link_find(a);
    *found = fn != 0 ? 'L' : 0;
    return fn;
}

static uint64_t key_hash(char how, uint8_t op, int fn, uintptr_t addr) {
    uint64_t h = (uint64_t)(unsigned)fn * 0x9e3779b97f4a7c15ull;

    h ^= (uint64_t)addr * 0xc2b2ae3d27d4eb4full;
    h ^= ((uint64_t)(uint8_t)how << 8 | op) * 0x165667b19e3779f9ull;
    return h ^ (h >> 29);
}

static void prim_count_add(char how, uint8_t op, int fn, uintptr_t addr) {
    size_t i;
    PrimKey *k;

    if (prim_count * 2 >= prim_cap) {
        PrimKey *old = prims;
        size_t old_cap = prim_cap, j;

        prim_cap *= 2;
        prims = calloc(prim_cap, sizeof *prims);
        for (j = 0; j < old_cap; j++) {
            if (old[j].how) {
                for (i = key_hash(old[j].how, old[j].op, old[j].fn, old[j].addr) & (prim_cap - 1); prims[i].how;
                        i = (i + 1) & (prim_cap - 1)) {
                }
                prims[i] = old[j];
            }
        }
        free(old);
    }
    for (i = key_hash(how, op, fn, addr) & (prim_cap - 1);; i = (i + 1) & (prim_cap - 1)) {
        k = &prims[i];
        if (!k->how) {
            *k = (PrimKey){.how = how, .op = op, .fn = fn, .addr = addr};
            prim_count++;
            break;
        }
        if (k->how == how && k->op == op && k->fn == fn && k->addr == addr) {
            break;
        }
    }
    k->count++;
    if (k->walk != walks) {
        k->walk = walks;
        k->walk_count = 0;
    }
    if (++k->walk_count > k->max) {
        k->max = k->walk_count;
    }
}

/* gpu_census_prim_hook (port/gpu/gp0.c): each primitive packet drawn */
static void census_prim(const void *prim, int from_drawprim) {
    const uint32_t *p = (const uint32_t *)prim;
    uint8_t op = (uint8_t)(p[1] >> 24);
    uintptr_t a = (uintptr_t)prim;
    int found;
    int fn;

    if (from_drawprim) {
        sample();
        prim_count_add('D', op, top(), a);
        return;
    }
    fn = range_find(a, &found);
    if (found) {
        prim_count_add((char)found, op, fn, found == 'P' ? 0 : a);
    } else {
        prim_count_add('S', op, 0, a);
    }
}

static void census_walk(void) {
    /* primitives the caller of DrawOTag allocated since its last call or return (LIBGPU is not
     * instrumented) */
    sample();
    walks++;
}

void port_census_vram(int kind, int x, int y, int w, int h) {
    int fn;
    int i;

    (void)x;
    (void)y;
    if (!census_on()) {
        return;
    }
    fn = top();
    for (i = 0; i < vram_count; i++) {
        if (vram[i].kind == kind && vram[i].fn == fn) {
            break;
        }
    }
    if (i == vram_count) {
        if (vram_count == (int)(sizeof vram / sizeof vram[0])) {
            return;
        }
        vram[vram_count++] = (VramKey){kind, fn, 0, 0};
    }
    vram[i].calls++;
    vram[i].pixels += (uint64_t)(w > 0 ? w : 0) * (uint64_t)(h > 0 ? h : 0);
}

static void chain_print(FILE *f, int c) {
    int i;

    if (c <= 0 || chains[c].fn[0] == NULL) {
        fputc('0', f);
        return;
    }
    for (i = 0; i < CHAIN_LEN && chains[c].fn[i]; i++) {
        fprintf(f, "%s%llx", i ? "," : "", (unsigned long long)(uintptr_t)chains[c].fn[i]);
    }
}

static void census_write(void) {
    FILE *f = fopen(census_path, "w");
    size_t i;
    int v;

    if (!f) {
        return;
    }
    fprintf(f, "walks %u\n", walks);
    for (i = 0; i < prim_cap; i++) {
        const PrimKey *k = &prims[i];

        if (k->how) {
            fprintf(f, "prim %c ", k->how);
            chain_print(f, k->fn);
            fprintf(f, " %llx %02x %llu %u\n", (unsigned long long)k->addr, k->op, (unsigned long long)k->count,
                    k->max);
        }
    }
    for (v = 0; v < vram_count; v++) {
        fprintf(f, "vram %d ", vram[v].kind);
        chain_print(f, vram[v].fn);
        fprintf(f, " %llu %llu\n", (unsigned long long)vram[v].calls, (unsigned long long)vram[v].pixels);
    }
    fclose(f);
}

/* ---- the native renderer's comparison harness (port/render, --render-compare --draw-only) ----
 * The draw path (R_PATH_* of port/include/port/render_record.h) of a primitive the oracle is about
 * to draw, from its chain as census.py classifies it: the first drawer context met walking out
 * (the hands, creatures, objects, ground items: model; effects and placements: effect; world_draw:
 * world), else 2D for any other ST.EXE function (the menus, HUD, text, fades), the front end for a
 * DrawPrim with no ST.EXE function on the stack, and "other" for a primitive no one claims (the
 * loading screen's static darken). */
void world_draw_creatures(void);
void world_draw_objects(void);
void world_draw_ground_items(void);
void world_draw_effects_placements(void); /* (addresses only) */

static int chain_path(int c) {
    static const struct {
        const void *fn;
        int path;
    } contexts[] = {
        { (const void *)player_draw_equipment_model, R_PATH_MODEL },
        { (const void *)world_draw_creatures, R_PATH_MODEL },
        { (const void *)world_draw_objects, R_PATH_MODEL },
        { (const void *)world_draw_ground_items, R_PATH_MODEL },
        { (const void *)world_draw_effects_placements, R_PATH_EFFECT },
        { (const void *)world_draw, R_PATH_WORLD },
    };
    size_t k;
    int i;

    for (k = 0; k < sizeof contexts / sizeof contexts[0]; k++) {
        for (i = 0; i < CHAIN_LEN; i++) {
            if (chains[c].fn[i] == contexts[k].fn) {
                return contexts[k].path;
            }
        }
    }
    return chains[c].fn[0] != NULL ? R_PATH_2D : -1;
}

int port_census_prim_path(const void *prim, int from_drawprim) {
    int found = 0, fn, path;

    if (census_state <= 0) {
        return R_PATH_OTHER;
    }
    if (from_drawprim) {
        sample();
        path = chain_path(top());
        return path >= 0 ? path : R_PATH_FRONTEND;
    }
    fn = range_find((uintptr_t)prim, &found);
    path = found ? chain_path(fn) : -1;
    return path >= 0 ? path : R_PATH_OTHER;
}

/* the census's tracking on without its output file (the classifier above needs the owner map) */
void port_census_track(void) {
    if (census_state <= 0 && !(getenv("ST_DRAW_CENSUS") && *getenv("ST_DRAW_CENSUS"))) {
        Chain none;

        census_state = 1;
        census_path = NULL;
        memset(&none, 0, sizeof none);
        (void)chain_intern(&none); /* chain 0 */
        owner_init();
        prim_cap = 1 << 14;
        prims = calloc(prim_cap, sizeof *prims);
        gpu_census_prim_hook = census_prim;
        gpu_census_walk_hook = census_walk;
    } else {
        (void)census_on();
    }
}

/* called once at start-up by the platform layer (comparison build) */
void port_census_init(void) {
    (void)census_on();
}
