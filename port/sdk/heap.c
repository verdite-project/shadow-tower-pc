/*
 * The Psy-Q heaps: InitHeap3/malloc3/free3 (the game's heap, in the region
 * main() gives it in the main-RAM arena) and InitHeap/malloc/free. A first-fit
 * list of blocks with a 16-byte header, blocks 16-byte aligned (they hold
 * 64-bit pointers); adjacent free blocks are merged on free. NULL when full,
 * as on the PS1.
 */
#include <kf/lib/null.h>
#include <MALLOC.H>
#include <port/savestate.h>

typedef __typeof__(sizeof(0)) usize; /* size_t, without the host headers */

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

void InitHeap3(unsigned long *head, unsigned long size) {
    heap_init(&heap3, head, size);
}

void *malloc3(usize size) {
    return heap_alloc(&heap3, size);
}

void free3(void *block) {
    heap_free(&heap3, block);
}

void InitHeap(unsigned long *head, unsigned long size) {
    heap_init(&heap1, head, size);
}

void *malloc(usize size) {
    return heap_alloc(&heap1, size);
}

void free(void *block) {
    heap_free(&heap1, block);
}

/* save states (port/include/port/savestate.h): the heaps' bounds (their blocks are in main RAM) */
void port_heap_state(PortStateIo *io) {
    PORT_STATE(io, heap3);
    PORT_STATE(io, heap1);
}
