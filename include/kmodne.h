#ifndef ELKS_KMODNE_H
#define ELKS_KMODNE_H

#define KMODNE_LOAD    0x6d10
#define KMODNE_UNLOAD  0x6d11
#define KMODNE_CALL    0x6d12
#define KMODNE_QUERY   0x6d13
#define KMODNE_LPT_ATTACH  0x6d14
#define KMODNE_LPT_DETACH  0x6d15
#define KMODNE_LOAD_FAR    0x6d16
#define KMODNE_SLOTS   3
#define KMODNE_NAME    16
#define KMODNE_SYMBOL  64
#define KMODNE_MAX_IMAGE 32767

/* The prototype accepts trusted real-mode libraries only. Call invokes a
 * no-argument cdecl far export and returns its AX as a 16-bit word. */
struct kmodne_upload {
    unsigned int bytes;
    const void *data;
};
/* Stage at offset zero of an fmemalloc segment owned by the caller. */
struct kmodne_far_upload {
    unsigned int bytes, segment;
};
struct kmodne_request {
    char module[KMODNE_NAME];
    char symbol[KMODNE_SYMBOL];
    unsigned int ordinal;
    unsigned int result;
};

#ifdef __KERNEL__
#if defined(CONFIG_KMOD_LPT) && defined(CONFIG_KMOD_STATEFUL)
int kmod_ne_lpt_datarange(unsigned int seg,unsigned int off,unsigned int count);
int kmod_ne_lpt_op(unsigned int op, unsigned int arg);
int kmod_lpt_ne_prepare(void);
int kmod_lpt_ne_detach(void);
#endif
int kmod_ne_ioctl(unsigned int command, unsigned int argument);
#endif
#endif
