/*
 * The port's version of the decomp's kf/lib/abi.h (searched first; the guard
 * is the decomp's): what the PS1's calling convention and 32-bit pointers
 * decided, done the host's way.
 */
#ifndef KF_ABI_H
#define KF_ABI_H

/*
 * The arguments after the last named one: retail reads them as an array of
 * 32-bit argument words over the stack. Here they are read with va_arg as
 * pointer-sized words, KF_VARARGS_MAX of them whatever the caller passed (the
 * words past the last one read the caller's stack and are never used): an int
 * argument is the low half of its word, a pointer the whole word.
 */
#define KF_VARARGS_MAX 8
#define KF_VARARGS(args, last)                                                                  \
    __typeof__(sizeof(0)) args[KF_VARARGS_MAX];                                                \
    do {                                                                                        \
        __builtin_va_list kf_va_;                                                               \
        int kf_va_i_;                                                                           \
                                                                                                \
        __builtin_va_start(kf_va_, last);                                                       \
        args[0] = (__typeof__(sizeof(0)))(last);                                                \
        for (kf_va_i_ = 1; kf_va_i_ < KF_VARARGS_MAX; kf_va_i_++) {                             \
            args[kf_va_i_] = __builtin_va_arg(kf_va_, __typeof__(sizeof(0)));                   \
        }                                                                                       \
        __builtin_va_end(kf_va_);                                                               \
    } while (0)
#define KF_VARARG(args, n) ((int)(args)[n])
#define KF_VARARG_PTR(type, args, n) ((type)(args)[n])

/* an integer that holds an address: pointer-sized */
#define KF_ADDR __typeof__(sizeof(0))

/* a pointer returned as an int that callers test against zero: whether it is set */
#define KF_PTR_RESULT(p) ((p) != 0)

/* the value retail leaves in v0 by falling off the end: returned */
#define KF_RETURN_LEFT_IN_V0(call) return (call)

/* a pointer retail reads through even when NULL (kernel RAM at address 0 on the PS1, the value
 * unused): a zeroed block instead (port/platform/memory.c) */
extern const unsigned char port_null_page[64];
#define KF_NULL_READ(p) ((p) != 0 ? (p) : (__typeof__(p))(void *)port_null_page)

/* a loop that spins until the controller interrupt sets what it polls: there are no interrupts
 * here, so each pass is one vertical blank (port/sdk/etc.c) */
void port_busy_wait(void);
#define KF_BUSY_WAIT() port_busy_wait()

/* a variable retail reaches by its PS1 address (END.EXE's staff_roll_word): by name. Until the
 * pinned decomp spells it through this macro, game/st_retail_page.c maps the address instead. */
#define KF_FIXED_ADDRESS(type, address, name) (&(name))

/* a row retail reads past a table's end (END.EXE's staff_page_frames[7]: LIBCD's register pointers on
 * the PS1): the port defines it. Until the pinned decomp spells it, CMakeLists.txt patches it in. */
#define KF_PAST_END_ROW(a, b) , { a, b }

#endif
