/*
 * The VRAM store (M2, port/render): the PS1's 1024x512 16-bit VRAM as the game's only texture
 * memory. LIBGPU's transfers (LoadImage, StoreImage, MoveImage, ClearImage) land here, with the
 * PS1's wrapping and mask rules; the M1 reference renderer (port/gpu, TEMPORARY) draws into it too.
 * It outlives the oracle: when port/gpu is deleted, LIBGPU keeps calling these.
 *
 * The native renderer mirrors it into one R16UI texture and samples it through its CLUTs at draw
 * time (docs/M2_RENDERER_PLAN.md 2.6), so every VRAM trick of the game (texanim, CLUT fades, menu
 * icon composition, streamed uploads) is seen as it happens. To upload only what changed, every
 * write marks its rectangle dirty in a 64x32-pixel tile map (vram_store_take_dirty).
 *
 * Safe to include from game-side code: no host headers, no `long`.
 */
#ifndef PORT_VRAM_STORE_H
#define PORT_VRAM_STORE_H

#define VRAM_STORE_W 1024
#define VRAM_STORE_H 512
/* the dirty map's tiles */
#define VRAM_TILE_W 64
#define VRAM_TILE_H 32
#define VRAM_TILES_X (VRAM_STORE_W / VRAM_TILE_W)
#define VRAM_TILES_Y (VRAM_STORE_H / VRAM_TILE_H)

#ifdef __cplusplus
extern "C" {
#endif

/* bit 15 the mask (STP) bit, then 5 bits each of blue, green, red */
extern unsigned short vram_store[VRAM_STORE_W * VRAM_STORE_H];

typedef struct {
    int x, y, w, h;
} VramRect;

/* The transfers. Coordinates wrap around VRAM. The CPU and copy transfers honour the mask
 * settings (set_mask 0x8000 or 0; check_mask: pixels with bit 15 set are kept); the fill ignores
 * them and rounds x and w to 16 pixels, as GP0(02h). `op_map`, when not NULL, gets `op` for
 * every pixel written (the oracle's per-pixel command record, tools/frame-compare). */
void vram_store_load(int x, int y, int w, int h, const unsigned short *src, unsigned int set_mask, int check_mask,
    unsigned char *op_map, unsigned char op);
void vram_store_read(int x, int y, int w, int h, unsigned short *dst);
void vram_store_move(int x, int y, int w, int h, int to_x, int to_y, unsigned int set_mask, int check_mask,
    unsigned char *op_map, unsigned char op);
void vram_store_fill(int x, int y, int w, int h, unsigned int rgb24, unsigned char *op_map, unsigned char op);

/* marks a rectangle changed (wrapping), for writes made directly into vram_store (the oracle's
 * rasteriser, a save state load) */
void vram_store_touch(int x, int y, int w, int h);
void vram_store_touch_all(void);
/* the changed areas since the last call, as up to `max` rectangles (whole tile runs, merged; when
 * there are more, the rest is merged into the last); clears the map. Returns the count. */
int vram_store_take_dirty(VramRect *out, int max);
/* bumped by every change: a cheap "did anything change" test */
extern unsigned int vram_store_generation;

#ifdef __cplusplus
}
#endif

#endif
