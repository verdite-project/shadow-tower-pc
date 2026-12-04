/* Counting the SDK calls the port does not carry out yet (port/include/port/stubs.h). */
#include <stdlib.h>
#include <string.h>

#include <port/host.h>
#include <port/stubs.h>

#define MAX_STUBS 256

static struct {
    const char *name;
    unsigned long calls;
    unsigned long first_vblank;
} stubs[MAX_STUBS];
static int stub_count;

void port_stub_hit(const char *name) {
    int i;

    for (i = 0; i < stub_count; i++) {
        if (stubs[i].name == name || strcmp(stubs[i].name, name) == 0) {
            stubs[i].calls++;
            return;
        }
    }
    if (stub_count == MAX_STUBS) {
        return;
    }
    stubs[stub_count].name = name;
    stubs[stub_count].calls = 1;
    stubs[stub_count].first_vblank = port_vblank_count;
    stub_count++;
    if (port_options.verbose) {
        port_log("[stub] first call of %s at vblank %u\n", name, port_vblank_count);
    }
}

static int by_name(const void *a, const void *b) {
    return strcmp(*(const char *const *)a, *(const char *const *)b);
}

void port_stubs_report(void) {
    port_log("[port] stubs hit: %d\n", stub_count);
    qsort(stubs, (size_t)stub_count, sizeof(stubs[0]), by_name);
    for (int i = 0; i < stub_count; i++) {
        port_log("[port]   %-24s %8lu calls, first at vblank %lu\n", stubs[i].name, stubs[i].calls,
            stubs[i].first_vblank);
    }
}
