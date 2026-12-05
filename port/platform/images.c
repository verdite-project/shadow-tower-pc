/*
 * Starting an image's .data and .bss over, as the PS1 did by loading the
 * program or overlay from disc again (port/include/port/images.h).
 */
#include <stdlib.h>
#include <string.h>

#include <port/asan.h>
#include <port/host.h>
#include <port/images.h>

/* An image's .data and .bss hold ASan's redzones between its globals in an ASan build: the image is
 * copied around them without checking or changing the shadow (port/include/port/asan.h). */
#if PORT_ASAN
#define image_copy port_asan_copy
#define image_fill port_asan_fill
#else
#define image_copy memcpy
#define image_fill memset
#endif

void port_images_init(void) {
    for (int i = 0; i < port_image_count; i++) {
        PortImage *image = &port_images[i];
        size_t size = (size_t)(image->data_end - image->data_begin);

        if (image->data_end < image->data_begin || image->bss_end < image->bss_begin) {
            port_log("[port] image %s: markers out of order\n", image->name);
            port_exit(1, "image markers out of order (CMakeLists.txt, Image markers)");
        }
        image->pristine = malloc(size ? size : 1);
        if (image->pristine == NULL) {
            port_exit(1, "no memory for the images' pristine data");
        }
        image_copy(image->pristine, image->data_begin, size);
        if (port_options.verbose) {
            port_log("[port] image %-9s .data %6zu bytes, .bss %7zu bytes\n", image->name, size,
                (size_t)(image->bss_end - image->bss_begin));
        }
    }
}

void port_image_reset(const char *name) {
    for (int i = 0; i < port_image_count; i++) {
        PortImage *image = &port_images[i];

        if (strcmp(image->name, name) == 0) {
            image_copy(image->data_begin, image->pristine, (size_t)(image->data_end - image->data_begin));
            image_fill(image->bss_begin, 0, (size_t)(image->bss_end - image->bss_begin));
#if PORT_ASAN
            port_block_heap_asan_image_reset(name);
#endif
            return;
        }
    }
    port_log("[port] no image %s\n", name);
    port_exit(1, "unknown image");
}
