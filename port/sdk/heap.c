/*
 * The Psy-Q heaps: InitHeap3/malloc3/free3 (the game's heap, in the region
 * main() gives it in the main-RAM arena) and InitHeap/malloc/free. A first-fit
 * list of blocks with a 16-byte header, blocks 16-byte aligned (they hold
 * 64-bit pointers); adjacent free blocks are merged on free. NULL when full,
 * as on the PS1.
 */
#include <kf/lib/null.h>
#include <MALLOC.H>
#include <port/asan.h>
#include <port/savestate.h>

typedef __typeof__(sizeof(0)) usize; /* size_t, without the host headers */

#if !PORT_ASAN
typedef struct {
    usize size; /* the block's bytes, header included */
    usize used;
} Block;

typedef struct {
    unsigned char *start;
    unsigned char *end;
} Heap;

static Heap heap3;
static Heap heap1;

#define ALIGN 16

static void heap_init(Heap *heap, void *head, usize size) {
    usize start = ((usize)head + ALIGN - 1) & ~(usize)(ALIGN - 1);
    usize end = ((usize)head + size) & ~(usize)(ALIGN - 1);
    Block *b = (Block *)start;

    heap->start = (unsigned char *)start;
    heap->end = (unsigned char *)end;
    if (end <= start + sizeof(Block)) {
        heap->end = heap->start;
        return;
    }
    b->size = end - start;
    b->used = 0;
}

static void *heap_alloc(Heap *heap, usize size) {
    usize need = (size + sizeof(Block) + ALIGN - 1) & ~(usize)(ALIGN - 1);
    unsigned char *p;

    for (p = heap->start; p < heap->end; p += ((Block *)p)->size) {
        Block *b = (Block *)p;

        if (!b->used && b->size >= need) {
            if (b->size - need >= sizeof(Block) + ALIGN) {
                Block *rest = (Block *)(p + need);

                rest->size = b->size - need;
                rest->used = 0;
                b->size = need;
            }
            b->used = 1;
            return p + sizeof(Block);
        }
    }
    return NULL;
}

static void heap_free(Heap *heap, void *block) {
    unsigned char *p;

    if (block == NULL) {
        return;
    }
    ((Block *)((unsigned char *)block - sizeof(Block)))->used = 0;
    for (p = heap->start; p < heap->end; p += ((Block *)p)->size) {
        Block *b = (Block *)p;

        while (!b->used && p + b->size < heap->end && !((Block *)(p + b->size))->used) {
            b->size += ((Block *)(p + b->size))->size;
        }
    }
}

#define CALLERS (void)0

#else /* PORT_ASAN */

/*
 * The ASan build's heaps (docs/SANITIZERS.md, "Allocators"): the same first-fit list, with what ASan
 * needs to see the game's mistakes. The header is a redzone before the data; after the bytes asked
 * for there are at least REDZONE more; both are poisoned, so is every free byte. A freed block is
 * poisoned and held in a quarantine (oldest out first, QUARANTINE_BYTES at most) before it can be
 * reused, so a use after free hits poison; a free of a block in quarantine is a double free, of
 * anything else that is not a live block's data an invalid free (port_asan_report). The header
 * remembers who allocated and freed the block, which an ASan report names.
 */
enum { BLOCK_FREE = 0, BLOCK_USED = 1, BLOCK_QUARANTINE = 2 };
#define BLOCK_MAGIC 0x5348454150334b42ull /* "BK3PAEHS" */
#define REDZONE 32
#define QUARANTINE_BYTES 0x40000
#define PCS 3

typedef struct Block {
    usize size; /* the block's bytes, header included */
    usize used; /* BLOCK_* */
    usize magic;
    usize asked; /* the bytes asked for */
    void *alloc_pc[PCS]; /* the allocation's caller and theirs */
    void *free_pc[PCS];
    struct Block *next; /* the quarantine's next (newer) block */
    usize serial;
} Block;

typedef struct {
    unsigned char *start;
    unsigned char *end;
    Block *quarantine_head; /* the oldest */
    Block *quarantine_tail;
    usize quarantine_bytes;
    usize serial;
    const char *name;
} Heap;

static Heap heap3 = { 0, 0, 0, 0, 0, 0, "the Psy-Q heap (malloc3)" };
static Heap heap1 = { 0, 0, 0, 0, 0, 0, "the Psy-Q heap (malloc)" };

#define ALIGN 16

PORT_ASAN_ALLOCATOR static void heap_poison_block(Block *b) {
    unsigned char *p = (unsigned char *)b;

    port_asan_poison(p, b->size);
    if (b->used == BLOCK_USED) {
        port_asan_unpoison(p + sizeof(Block), b->asked);
    }
}

PORT_ASAN_ALLOCATOR static void heap_init(Heap *heap, void *head, usize size) {
    usize start = ((usize)head + ALIGN - 1) & ~(usize)(ALIGN - 1);
    usize end = ((usize)head + size) & ~(usize)(ALIGN - 1);
    Block *b = (Block *)start;

    heap->start = (unsigned char *)start;
    heap->end = (unsigned char *)end;
    heap->quarantine_head = heap->quarantine_tail = NULL;
    heap->quarantine_bytes = 0;
    if (end <= start + sizeof(Block)) {
        heap->end = heap->start;
        return;
    }
    port_asan_unpoison(heap->start, end - start);
    b->size = end - start;
    b->used = BLOCK_FREE;
    b->magic = BLOCK_MAGIC;
    port_asan_poison(heap->start, end - start);
}

/* merges each free block with the free blocks after it */
PORT_ASAN_ALLOCATOR static void heap_merge(Heap *heap) {
    unsigned char *p;

    for (p = heap->start; p < heap->end; p += ((Block *)p)->size) {
        Block *b = (Block *)p;

        while (b->used == BLOCK_FREE && p + b->size < heap->end && ((Block *)(p + b->size))->used == BLOCK_FREE) {
            b->size += ((Block *)(p + b->size))->size;
        }
    }
}

static void set_pcs(void **to, void *const *pcs) {
    int i;

    for (i = 0; i < PCS; i++) {
        to[i] = pcs != NULL ? pcs[i] : NULL;
    }
}

/* "pc in f file:line <- pc in ..." */
static void symbolize_pcs(void *const *pcs, char *out, usize size) {
    usize at = 0;
    int i;

    out[0] = 0;
    for (i = 0; i < PCS && pcs[i] != NULL && at + 8 < size; i++) {
        if (i > 0) {
            out[at++] = ' ';
            out[at++] = '<';
            out[at++] = '-';
            out[at++] = ' ';
            out[at] = 0;
        }
        port_asan_symbolize(pcs[i], out + at, size - at);
        while (out[at] != 0) {
            at++;
        }
    }
    if (at == 0) {
        __builtin_snprintf(out, size, "(unknown)");
    }
}

PORT_ASAN_ALLOCATOR static void *heap_alloc(Heap *heap, usize size, void *const *pc) {
    usize need = (sizeof(Block) + size + REDZONE + ALIGN - 1) & ~(usize)(ALIGN - 1);
    unsigned char *p;

    if (heap->start == heap->end) {
        return NULL;
    }
    port_asan_unpoison(heap->start, heap->end - heap->start); /* the headers, while the list is walked */
    for (p = heap->start; p < heap->end; p += ((Block *)p)->size) {
        Block *b = (Block *)p;

        if (b->used == BLOCK_FREE && b->size >= need) {
            if (b->size - need >= sizeof(Block) + REDZONE + ALIGN) {
                Block *rest = (Block *)(p + need);

                rest->size = b->size - need;
                rest->used = BLOCK_FREE;
                rest->magic = BLOCK_MAGIC;
                b->size = need;
            }
            b->used = BLOCK_USED;
            b->magic = BLOCK_MAGIC;
            b->asked = size;
            set_pcs(b->alloc_pc, pc);
            set_pcs(b->free_pc, NULL);
            b->next = NULL;
            b->serial = ++heap->serial;
            break;
        }
    }
    port_heap_asan_resync();
    return p < heap->end ? p + sizeof(Block) : NULL;
}

/* the block whose data starts at `data`, or NULL */
PORT_ASAN_ALLOCATOR static Block *heap_find(Heap *heap, const unsigned char *data) {
    unsigned char *p;

    for (p = heap->start; p < heap->end; p += ((Block *)p)->size) {
        if (p + sizeof(Block) == data) {
            return (Block *)p;
        }
        if (((Block *)p)->magic != BLOCK_MAGIC || ((Block *)p)->size == 0) {
            break; /* the list is broken: an overrun wrote over a header */
        }
    }
    return NULL;
}

PORT_ASAN_ALLOCATOR static void heap_free(Heap *heap, void *block, void *const *pc) {
    Block *b;

    if (block == NULL) {
        return;
    }
    port_asan_unpoison(heap->start, heap->end - heap->start);
    b = heap_find(heap, block);
    if (b == NULL || b->used != BLOCK_USED) {
        char by[400], freed[400] = "";
        int quarantined = b != NULL && b->used == BLOCK_QUARANTINE;

        if (b != NULL) {
            symbolize_pcs(b->free_pc, freed, sizeof(freed));
        }
        symbolize_pcs(pc, by, sizeof(by));
        port_heap_asan_resync();
        port_asan_report(quarantined ? "double-free" : "bad-free", block,
            "%s of %p in %s by %s%s%s", quarantined ? "a second free" : "a free of what no allocation returned",
            block, heap->name, by, quarantined ? "; first freed by " : "", quarantined ? freed : "");
        return;
    }
    b->used = BLOCK_QUARANTINE;
    set_pcs(b->free_pc, pc);
    b->next = NULL;
    if (heap->quarantine_tail != NULL) {
        heap->quarantine_tail->next = b;
    } else {
        heap->quarantine_head = b;
    }
    heap->quarantine_tail = b;
    heap->quarantine_bytes += b->size;
    while (heap->quarantine_bytes > QUARANTINE_BYTES && heap->quarantine_head != NULL) {
        Block *old = heap->quarantine_head;

        heap->quarantine_head = old->next;
        if (heap->quarantine_head == NULL) {
            heap->quarantine_tail = NULL;
        }
        heap->quarantine_bytes -= old->size;
        old->used = BLOCK_FREE;
        old->next = NULL;
    }
    heap_merge(heap);
    port_heap_asan_resync();
}

PORT_ASAN_ALLOCATOR static void heap_resync(Heap *heap) {
    unsigned char *p;

    if (heap->start == heap->end) {
        return;
    }
    port_asan_unpoison(heap->start, heap->end - heap->start);
    for (p = heap->start; p < heap->end; p += ((Block *)p)->size) {
        Block *b = (Block *)p;

        if (b->magic != BLOCK_MAGIC || b->size == 0 || p + b->size > heap->end) {
            return; /* broken by an overrun (reported where it happened): left unpoisoned from here */
        }
        heap_poison_block(b);
    }
}

void port_heap_asan_resync(void) {
    heap_resync(&heap3);
    heap_resync(&heap1);
}

PORT_ASAN_ALLOCATOR static int heap_describe(Heap *heap, const unsigned char *addr, char *out, usize size) {
    unsigned char *p;
    static const char *const states[] = { "free", "allocated", "freed (in quarantine)" };

    if (heap->start == heap->end || addr < heap->start || addr >= heap->end) {
        return 0;
    }
    for (p = heap->start; p < heap->end; p += ((Block *)p)->size) {
        Block b;
        char alloc[400], freed[400];
        const unsigned char *data = p + sizeof(Block);

        port_asan_copy(&b, p, sizeof(b));
        if (b.magic != BLOCK_MAGIC || b.size == 0) {
            break;
        }
        if (addr >= p + b.size) {
            continue;
        }
        symbolize_pcs(b.alloc_pc, alloc, sizeof(alloc));
        symbolize_pcs(b.free_pc, freed, sizeof(freed));
        if (b.used == BLOCK_FREE) {
            __builtin_snprintf(out, size, "%p is in %s: a free block (never allocated, or freed and out of quarantine)",
                (const void *)addr, heap->name);
        } else if (addr < data) {
            __builtin_snprintf(out, size, "%p is in %s: %d bytes before a %s block of %zu bytes (#%zu) at %p, "
                "allocated by %s%s%s", (const void *)addr, heap->name, (int)(data - addr), states[b.used],
                b.asked, b.serial, (const void *)data, alloc, b.used == BLOCK_QUARANTINE ? ", freed by " : "",
                b.used == BLOCK_QUARANTINE ? freed : "");
        } else {
            __builtin_snprintf(out, size, "%p is in %s: offset %zu of a %s block of %zu bytes (#%zu) at %p, "
                "allocated by %s%s%s", (const void *)addr, heap->name, (usize)(addr - data), states[b.used],
                b.asked, b.serial, (const void *)data, alloc, b.used == BLOCK_QUARANTINE ? ", freed by " : "",
                b.used == BLOCK_QUARANTINE ? freed : "");
        }
        return 1;
    }
    __builtin_snprintf(out, size, "%p is in %s (its block list is broken before it)", (const void *)addr, heap->name);
    return 1;
}

int port_heap_asan_describe(const void *addr, char *out, port_asan_size size) {
    return heap_describe(&heap3, addr, out, size) || heap_describe(&heap1, addr, out, size);
}

/* the caller, its caller and theirs (every ASan build keeps frame pointers) */
#define CALLERS \
    void *pcs[PCS] = { __builtin_return_address(0), __builtin_return_address(1), __builtin_return_address(2) }
#define heap_alloc(heap, size) heap_alloc((heap), (size), pcs)
#define heap_free(heap, block) heap_free((heap), (block), pcs)
#endif /* PORT_ASAN */

void InitHeap3(unsigned long *head, unsigned long size) {
    heap_init(&heap3, head, size);
}

void *malloc3(usize size) {
    CALLERS;

    return heap_alloc(&heap3, size);
}

void free3(void *block) {
    CALLERS;

    heap_free(&heap3, block);
}

void InitHeap(unsigned long *head, unsigned long size) {
    heap_init(&heap1, head, size);
}

void *malloc(usize size) {
    CALLERS;

    return heap_alloc(&heap1, size);
}

void free(void *block) {
    CALLERS;

    heap_free(&heap1, block);
}

/* save states (port/include/port/savestate.h): the heaps' bounds (their blocks are in main RAM) */
void port_heap_state(PortStateIo *io) {
    PORT_STATE(io, heap3);
    PORT_STATE(io, heap1);
}
