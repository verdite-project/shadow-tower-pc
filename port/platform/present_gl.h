/* port/platform/present_gl.c: the display area through OpenGL. Host code. */
#ifndef PORT_PRESENT_GL_H
#define PORT_PRESENT_GL_H

/* loads the functions and builds the program (es: a GLES 3.0 context); 0: ready */
int present_gl_init(int es);
/* draws into an offscreen framebuffer of w x h from now on (headless); 0: ready */
int present_gl_offscreen(int w, int h);
/* draws the display area, 4:3, into the target (the window's size in pixels, or the
 * offscreen framebuffer) */
void present_gl_draw(int target_w, int target_h);

/* the framebuffer pictures go to: the offscreen one (and its size in *w, *h) when headless, else 0
 * (the window; *w and *h untouched) */
unsigned int present_gl_target(int *w, int *h);

#endif
