#ifndef ELKS_KMODSERVICES_H
#define ELKS_KMODSERVICES_H

#define KMOD_SERVICE_ABI     1
#define KMOD_SERVICE_OUTPUT  4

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

#endif

#endif
