/*
 * The LIBGPU calls only the front-end programs make (STR, TITLE, OPTXT, END). The
 * immediate transfers (LoadImage2, StoreImage2, ClearImage2) do on the PS1 what
 * the queued ones do, without going through LIBGPU's command queue: with no queue
 * here they are the same calls.
 */
#include <LIBGPU.H>

void SetPolyF4(POLY_F4 *p) {
    setPolyF4(p);
}

int LoadImage2(RECT *rect, u_long *p) {
    return LoadImage(rect, p);
}

int StoreImage2(RECT *rect, u_long *p) {
    return StoreImage(rect, p);
}

int ClearImage2(RECT *rect, u_char r, u_char g, u_char b) {
    return ClearImage(rect, r, g, b);
}
