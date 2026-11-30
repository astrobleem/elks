#include "picomem-volume.h"

static unsigned int u16(const unsigned char *p)
{
    return p[0] | ((unsigned int)p[1] << 8);
}
static pmd_lba u32(const unsigned char *p)
{
    return (pmd_lba)u16(p) | ((pmd_lba)u16(p + 2) << 16);
}
static int same(const unsigned char *p, const char *s)
{
    while (*s)
        if (*p++ != (unsigned char)*s++) return 0;
    return 1;
}
static int signed_sector(const unsigned char *p)
{
    return p[510] == 0x55 && p[511] == 0xaa;
}

int pmd_open(struct pmd_volume *v, unsigned int slot, pmd_lba sectors,
             int request_write, pmd_io io, unsigned char *w)
{
    pmd_lba first, count, bpb_count, fat, data, clusters;
    unsigned int spc, rsvd, fats, roots, fat16;
    int identity;

    v->first = v->count = 0;
    v->slot = v->writable = 0;
    if (slot > 1 || !sectors || !io(slot, 0, 0, w) || !signed_sector(w))
        return 0;
    if (w[446] != 0 && w[446] != 0x80) return 0;
    if (w[450] != 4 && w[450] != 6 && w[450] != 0x0e) return 0;
    first = u32(w + 454);
    count = u32(w + 458);
    if (!first || first >= sectors || !count || count > sectors - first)
        return 0;

    /* The old CompuADD test's deliberate write target, never the boot disk.
     * Both the disk and the volume must match before enabling writes. */
    identity = slot == 1 && request_write && first == 63 && count == 8000
        && w[446] == 0 && w[450] == 6
        && same(w, "PicoMEM disposable data disk v01") && w[sizeof("PicoMEM disposable data disk v01") - 1] == 0;
    if (!io(slot, first, 0, w) || !signed_sector(w) || u16(w + 11) != 512)
        return 0;
    spc = w[13]; rsvd = u16(w + 14); fats = w[16];
    roots = u16(w + 17); fat16 = u16(w + 22);
    if (!spc || (spc & (spc - 1)) || spc > 128 || !rsvd ||
        (fats != 1 && fats != 2) || !roots || !fat16 || u32(w + 28) != first)
        return 0;
    bpb_count = u16(w + 19);
    if (!bpb_count) bpb_count = u32(w + 32);
    if (!bpb_count || bpb_count > count) return 0;
    fat = (pmd_lba)fat16 * fats;
    data = rsvd + fat + (((pmd_lba)roots + 15) >> 4);
    if (data >= bpb_count) return 0;
    clusters = (bpb_count - data) / spc;
    if (clusters < 4085 || clusters >= 65525UL ||
        clusters + 2 > (pmd_lba)fat16 * 256) return 0;

    v->slot = slot;
    v->first = first;
    v->count = bpb_count;
    v->writable = identity && bpb_count == 8000 && spc == 1 && rsvd == 2 &&
        fats == 2 && roots == 128 && fat16 == 31 && w[38] == 0x29 &&
        u32(w + 39) == 0x7b1da534UL && same(w + 43, "PICOSCRATCHFAT16   ");
    return 1;
}
int pmd_address(const struct pmd_volume *v, pmd_lba relative,
                unsigned int count, int writing, pmd_lba *absolute)
{
    if (!count || relative >= v->count || count > v->count - relative)
        return 0;
    /* The disposable image reserves two sectors before its first FAT. */
    if (writing && (!v->writable || v->slot != 1 || relative < 2))
        return 0;
    *absolute = v->first + relative;
    return 1;
}
int pmd_sector(struct pmd_volume *v, pmd_lba relative, int write,
               pmd_io io, unsigned char *buf)
{
    pmd_lba lba;
    if (!pmd_address(v, relative, 1, write, &lba)) return 0;
    /* The historical scratch image has FAT1 at +2..32 and FAT2 at
     * +33..63. FAT1 is authoritative, including when a stale second-copy
     * sector is flushed later by the filesystem cache. Only writable
     * volumes whose complete identity and geometry matched can get here.
     * A power loss between the two physical writes is not atomic. */
    if (write && relative >= 33 && relative < 64) return 1;
    if (io(v->slot, lba, write, buf)) {
        if (!write || relative < 2 || relative >= 33 ||
            io(v->slot, lba + 31, 1, buf)) return 1;
    }
    /* Never retry a write with unknown completion. Explicit reprobe required. */
    v->count = v->writable = 0;
    return 0;
}
