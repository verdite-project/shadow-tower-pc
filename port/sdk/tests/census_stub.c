/* The draw census's entry points for st_libgpu_test in the comparison build (the census itself,
 * port/platform/draw_census.c, needs the game). */
void port_census_link(const void *prim) {
    (void)prim;
}

void port_census_vram(int kind, int x, int y, int w, int h) {
    (void)kind;
    (void)x;
    (void)y;
    (void)w;
    (void)h;
}
