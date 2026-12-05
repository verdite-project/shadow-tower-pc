/* port/platform/osd.c: the on-screen message line. Host code. */
#ifndef PORT_OSD_H
#define PORT_OSD_H

/* draws the current message (port_state_osd_text) into RGBA8 rows of w x h, if there is one */
void port_osd_draw(unsigned char *rgba, int w, int h);

#endif
