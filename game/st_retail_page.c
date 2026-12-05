/*
 * The one retail address a front-end program writes by number: END.EXE's
 * play_staff_roll clears 0x8002fd7c (decomp src/frontend/ending/main.c,
 * STAFF_ROLL_WORD), a word of its own .sbss that nothing reads. The pinned
 * decomp spells it as the number, which the port cannot redirect without
 * editing the decomp; until the decomp spells it through kf/lib/abi.h (a change
 * listed in docs/FRONTEND_AND_MOVIES.md), the host maps the 64 KiB around it
 * before END.EXE runs, so the store lands somewhere harmless. Host code.
 */
#include <stddef.h>
#include <stdint.h>

#include <port/host.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/mman.h>
#endif

#define RETAIL_PAGE 0x80020000u /* 64 KiB aligned: Windows reserves at that granularity */
#define RETAIL_PAGE_SIZE 0x10000u

void port_retail_page_map(void) {
    static int mapped;
    void *want = (void *)(uintptr_t)RETAIL_PAGE;
    void *got;

    if (mapped) {
        return;
    }
#ifdef _WIN32
    got = VirtualAlloc(want, RETAIL_PAGE_SIZE, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
#else
    got = mmap(want, RETAIL_PAGE_SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS
#ifdef MAP_FIXED_NOREPLACE
        | MAP_FIXED_NOREPLACE
#endif
        , -1, 0);
    if (got == MAP_FAILED) {
        got = NULL;
    }
#endif
    if (got != want) {
        port_log("[programs] cannot map the memory at 0x%08x that END.EXE writes to\n", RETAIL_PAGE);
        port_exit(1, "END.EXE's fixed address");
    }
    mapped = 1;
}
