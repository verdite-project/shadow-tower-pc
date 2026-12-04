/* LIBPRESS (the MDEC): M0 decodes nothing. */
#include <LIBPRESS.H>
#include <port/stubs.h>

void DecDCTReset(int mode) { (void)mode; PORT_STUB(); }
void DecDCTin(u_long *buf, int mode) { (void)buf, (void)mode; PORT_STUB(); }
void DecDCTout(u_long *buf, int size) { (void)buf, (void)size; PORT_STUB(); }
int DecDCTvlc(u_long *bs, u_long *buf) { (void)bs, (void)buf; PORT_STUB(); return 0; }
int DecDCToutCallback(void (*func)(void)) { (void)func; PORT_STUB(); return 0; }
