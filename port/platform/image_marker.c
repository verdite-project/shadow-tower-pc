/*
 * One edge of an image (ST.EXE or an FDAT overlay): compiled twice per image,
 * with PORT_IMAGE=<image> and PORT_IMAGE_EDGE_begin or PORT_IMAGE_EDGE_end,
 * and linked before and after the image's objects (CMakeLists.txt, "Image
 * markers"). Its two variables bound the image's .data and .bss.
 */
#define PORT_CAT3(a, b, c) a##b##c
#define PORT_NAME(image, what) PORT_CAT3(port_image_, image, what)

#if defined(PORT_IMAGE_EDGE_begin)
unsigned char PORT_NAME(PORT_IMAGE, _data_begin)[8] = { 1 };
unsigned char PORT_NAME(PORT_IMAGE, _bss_begin)[8];
#elif defined(PORT_IMAGE_EDGE_end)
unsigned char PORT_NAME(PORT_IMAGE, _data_end)[8] = { 1 };
unsigned char PORT_NAME(PORT_IMAGE, _bss_end)[8];
#else
#error "PORT_IMAGE_EDGE_begin or PORT_IMAGE_EDGE_end"
#endif
