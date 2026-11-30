#ifndef ELKS_KMODSERVICES_H
#define ELKS_KMODSERVICES_H

#define KMOD_SERVICE_ABI     1
#define KMOD_SERVICE_OUTPUT  4

#define KMOD_LPT_SERVICE_ABI 1
#define KMOD_LPT_BATCH      16
#define KMOD_LPT_STATE_SIZE 32
#define KMOD_LPT_RESET      0
#define KMOD_LPT_APPEND     1
#define KMOD_LPT_PUMP       2
#define KMOD_LPT_COUNT      3

#ifndef __ASSEMBLER__
/* KMC6 experiment: state is allocated by the loader. No imports or
 * implicit data-segment assumptions. The table and byte are borrowed
 * for one invocation; the state is valid until the module unloads. */
typedef unsigned int __far __attribute__((__cdecl__))
    (*kmod_sample_t)(const unsigned char __far *);
struct kmod_services {
    unsigned int version, bytes;
    kmod_sample_t sample;
};
typedef int __far __attribute__((__cdecl__))
    (*kmod_stateful_t)(unsigned int __far *,
        const struct kmod_services __far *, const unsigned char __far *);

/* KMC7: IBM-PC Centronics. A batch is owned by one synchronous write.
 * Return KMOD_LPT_* from PUMP; COUNT returns the number already strobed.
 * emit() makes at most one attempt. No kernel pointers are retained. */
typedef unsigned int __far __attribute__((__cdecl__))
    (*kmod_lpt_emit_t)(unsigned int);
struct kmod_lpt_services {
    unsigned int version, bytes;
    kmod_lpt_emit_t emit;
};
typedef int __far __attribute__((__cdecl__))
    (*kmod_lpt_buffered_t)(void __far *,
        const struct kmod_lpt_services __far *, unsigned int, unsigned int);
#endif

#endif
