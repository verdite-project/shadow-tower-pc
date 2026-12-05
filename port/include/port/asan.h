/*
 * The sanitizer builds (the *-asan presets, docs/SANITIZERS.md): what the port tells AddressSanitizer
 * about the PS1's memory. Every function here exists in an ASan build only (PORT_ASAN); the calls are
 * written under `#if PORT_ASAN`, so a normal build has none of them.
 *
 * ASan sees the host's malloc and the compiler's stack frames and globals. The game's own memory it
 * cannot see: the main-RAM arena (port/platform/memory.c), the Psy-Q heaps over it (port/sdk/heap.c),
 * the game's block heap in the static model_heap (decomp src/game/core/heap.c, game/st_asan_heap.c), the
 * scratchpad. The port poisons what is not allocated there, puts redzones around Psy-Q blocks,
 * quarantines freed ones (use after free) and checks frees (double and invalid frees).
 *
 * Safe to include from game-side code: no host headers, no `long`.
 */
#ifndef PORT_ASAN_H
#define PORT_ASAN_H

#if defined(__has_feature)
#if __has_feature(address_sanitizer)
#define PORT_ASAN 1
#endif
#endif
#if !defined(PORT_ASAN) && defined(__SANITIZE_ADDRESS__)
#define PORT_ASAN 1
#endif
#ifndef PORT_ASAN
#define PORT_ASAN 0
#endif

#if PORT_ASAN

typedef __typeof__(sizeof(0)) port_asan_size;

/* ASan's own interface (sanitizer/asan_interface.h, declared here for game-side code) */
void __asan_poison_memory_region(void const volatile *addr, port_asan_size size);
void __asan_unpoison_memory_region(void const volatile *addr, port_asan_size size);
int __asan_address_is_poisoned(void const volatile *addr);
void __sanitizer_print_stack_trace(void);

/* an allocator's own code, which walks its headers and free space whatever their poison */
#define PORT_ASAN_ALLOCATOR __attribute__((no_sanitize("address")))

#define port_asan_poison(addr, size) __asan_poison_memory_region((addr), (port_asan_size)(size))
#define port_asan_unpoison(addr, size) __asan_unpoison_memory_region((addr), (port_asan_size)(size))

/* Copies and fills that neither check nor change the shadow: the host's bulk moves of the PS1's memory
 * (save states, the images' pristine data, the stack), which cross the globals' redzones, poisoned heap
 * space and the game stack's frames by design. port/platform/asan.c. */
void port_asan_copy(void *dst, const void *src, port_asan_size size);
void port_asan_fill(void *dst, int value, port_asan_size size);

/* A finding of the port's own checks (a double or invalid free): the report and a stack trace on
 * stderr; ends the run unless ASAN_OPTIONS has halt_on_error=0, as ASan's own reports do. */
void port_asan_report(const char *kind, const void *addr, const char *format, ...)
    __attribute__((__format__(__printf__, 3, 4)));
/* names a code address ("in mem_alloc decomp/src/game/core/heap.c:178") into out */
void port_asan_symbolize(void *pc, char *out, port_asan_size size);

/* at start, after the arena and the images (port/platform/main.c) */
void port_asan_init(void);

/* The poisoning of the PS1 side, from scratch: the whole arena poisoned but the overlay area, then each
 * heap from its own bookkeeping (port/sdk/heap.c, game/st_asan_heap.c), the scratchpad's spare tail.
 * At start and after a save state is loaded (the shadow is not in a state). */
void port_asan_resync(void);
void port_asan_arena_reset(void);          /* port/platform/memory.c */
void port_heap_asan_resync(void);          /* port/sdk/heap.c: the Psy-Q heaps */
void port_block_heap_asan_resync(void);    /* game/st_asan_heap.c: model_heap */
void port_scratch_asan_init(void);         /* game/st_asan_heap.c: the scratchpad past its layouts */
/* an image was reset (port/platform/images.c): the game-side heaps in its .bss start over */
void port_block_heap_asan_image_reset(const char *image);

/* ASan's report, with what the port knows about the address: which heap, block, state */
int port_heap_asan_describe(const void *addr, char *out, port_asan_size size);
int port_block_heap_asan_describe(const void *addr, char *out, port_asan_size size);

/* the save state's section of the port's ASan bookkeeping not in game memory */
struct PortStateIo;
void port_block_heap_asan_state(struct PortStateIo *io);

#endif /* PORT_ASAN */

#endif
