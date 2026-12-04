/*
 * The port's version of the decomp's kf/lib/memory_layout.h (this directory is
 * searched before decomp/include, and the guard is the decomp's, so the
 * decomp's copy is never read). The decomp's header says it: "A port maps
 * these to its own buffers here."
 *
 * - Main RAM is a host arena (port/platform/memory.c): main() puts the heap
 *   above the overlay area up to KF_KSEG0_BASE + KF_MAIN_RAM_BYTES, and
 *   mem_alloc_checked tests a block against it. It is larger than the PS1's
 *   2 MB, because a record that holds pointers is larger on a 64-bit host.
 * - The scratchpad is a host buffer, larger than the PS1's 1 KB for the same
 *   reason.
 * - The program mailbox is a host buffer that the program state machine
 *   (port/platform/programs.c) reads after a program returns.
 */
#ifndef KF_MEMORY_LAYOUT_H
#define KF_MEMORY_LAYOUT_H

#include <port/memory.h>

enum {
    KF_MAIN_RAM_MEGABYTES = PORT_MAIN_RAM_BYTES >> 20,
    KF_MAIN_RAM_BYTES = PORT_MAIN_RAM_BYTES
};

#define KF_SCRATCHPAD_ADDR ((__typeof__(sizeof(0)))port_scratchpad)
#define KF_KSEG0_BASE ((__typeof__(sizeof(0)))port_main_ram)

#define NEXT_PROGRAM_BYTE (&port_mailbox[0])
#define MAILBOX_BYTE_1 (&port_mailbox[1])
#define MAILBOX_BYTE_2 (&port_mailbox[2])
#define MAILBOX_BYTE_8 (&port_mailbox[8])

#endif
