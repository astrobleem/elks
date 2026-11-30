#ifndef KMOD_NE_H
#define KMOD_NE_H
#include <stdint.h>

#ifdef __ia16__
#define NE_FAR __far
#else
#define NE_FAR
#endif
typedef const unsigned char NE_FAR *ne_bytes;

#define NE_SEG_LIMIT 16
#define NE_FORMAT -1
#define NE_FEATURE -2
#define NE_IMPORT -3
#define NE_MEMORY -4

struct ne_addr { uint16_t seg, off; };
struct ne_segment_map {
    uint32_t pos, size, alloc;
    uint16_t flags, seg;
};
struct ne_dll {
    ne_bytes file;
    uint32_t size, base, entries, entries_end, resident, resident_end;
    uint32_t nonresident, nonresident_end, modref, imports, imports_end;
    unsigned nseg, nmod, ds, initseg, initoff, target, heap, flags;
    struct ne_segment_map segs[NE_SEG_LIMIT];
};
struct ne_ops {
    int (*alloc)(uint32_t, int, uint16_t *);
    void (*release)(uint16_t);
    unsigned char (*read)(uint16_t, uint16_t);
    void (*write)(uint16_t, uint16_t, unsigned char);
    int (*find)(const char *, const char *, unsigned, struct ne_addr *);
};

/* Keep the file buffer alive through lookup; its caller owns the buffer. */
int ne_inspect(struct ne_dll *, ne_bytes, uint32_t);
int ne_get_dependency(const struct ne_dll *, unsigned, char *, unsigned);
int ne_load_dll(struct ne_dll *, ne_bytes, uint32_t, const struct ne_ops *);
int ne_find_export(const struct ne_dll *, const char *, unsigned, struct ne_addr *);
int ne_get_module_name(const struct ne_dll *, char *, unsigned);
void ne_unload_dll(struct ne_dll *, const struct ne_ops *);
#endif
