#ifndef PMDISK_HOST
#include <linuxmt/config.h>
#endif
#include "picomem-volume.h"

#if defined(CONFIG_PICOM_DISK_SELECTED_RW) || defined(PMDISK_HOST)
#define PMD_SELECT_IDENTITY 1
#endif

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

void pmd_close(struct pmd_volume *v)
{
    v->first = v->count = v->partition_count = v->serial = 0;
    v->reserved = v->fat_sectors = v->roots = v->spc = 0;
    v->slot = v->writable = 0;
}

static int open_volume(struct pmd_volume *v, unsigned int slot, pmd_lba sectors,
                       int request_write,
#ifdef PMD_SELECT_IDENTITY
                       const struct pmd_identity *target,
#endif
                       pmd_io io, unsigned char *w)
{
    pmd_lba first, count, bpb_count, fat, data, clusters;
    unsigned int spc, rsvd, fats, roots, fat16;
    int identity;

    pmd_close(v);
    if (slot > 1 || !sectors || !io(slot, 0, 0, w) || !signed_sector(w))
        return 0;
    if (w[446] != 0 && w[446] != 0x80) return 0;
    if (w[450] != 4 && w[450] != 6 && w[450] != 0x0e) return 0;
    first = u32(w + 454);
    count = u32(w + 458);
    if (!first || first >= sectors || !count || count > sectors - first)
        return 0;

#ifdef PMD_SELECT_IDENTITY
    if (target) {
        unsigned int i;
        if (slot != 1 || target->first != first || target->count != count ||
            !target->serial || w[446]) return 0;
        /* Never give write access to an ambiguous or overlapping layout.
         * Require a single nonbootable primary FAT16 partition. */
        for (i = 462; i < 510; ++i)
            if (w[i]) return 0;
    }

#endif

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

#ifdef PMD_SELECT_IDENTITY
    if (target && (bpb_count != count || fats != 2 || fat16 > 256 || (roots & 15) ||
                   w[38] != 0x29 || u32(w + 39) != target->serial))
        return 0;
#endif
    v->slot = slot;
    v->partition_count = count;
    v->reserved = rsvd;
    v->fat_sectors = fat16;
    v->roots = roots;
    v->spc = spc;
    v->serial = u32(w + 39);
    v->first = first;
    v->count = bpb_count;
    v->writable =
#ifdef PMD_SELECT_IDENTITY
        target != 0 ||
#endif
        (identity && bpb_count == 8000 && spc == 1 && rsvd == 2 &&
        fats == 2 && roots == 128 && fat16 == 31 && w[38] == 0x29 &&
        u32(w + 39) == 0x7b1da534UL && same(w + 43, "PICOSCRATCHFAT16   "));
    return 1;
}
int pmd_open(struct pmd_volume *v, unsigned int slot, pmd_lba sectors,
             int request_write, pmd_io io, unsigned char *w)
{
    return open_volume(v, slot, sectors, request_write,
#ifdef PMD_SELECT_IDENTITY
                       0,
#endif
                       io, w);
}
#ifdef PMD_SELECT_IDENTITY
int pmd_select(struct pmd_volume *v, unsigned int slot, pmd_lba sectors,
               const struct pmd_identity *id, pmd_io io, unsigned char *w)
{
    if (!id) { pmd_close(v); return 0; }
    return open_volume(v, slot, sectors, 0, id, io, w);
}
int pmd_bound_media(const struct pmd_volume *v, pmd_io io, unsigned char *w)
{
    struct pmd_volume current;
    struct pmd_identity id;
    if (v->slot != 1 || !v->writable) return 0;
    id.first = v->first;
    id.count = v->partition_count;
    id.serial = v->serial;
    if (!pmd_select(&current, 1, id.first + id.count, &id, io, w))
        return 0;
    return current.count == v->count && current.reserved == v->reserved &&
        current.fat_sectors == v->fat_sectors &&
        current.roots == v->roots && current.spc == v->spc;
}
#endif
int pmd_address(const struct pmd_volume *v, pmd_lba relative,
                unsigned int count, int writing, pmd_lba *absolute)
{
    if (!count || relative >= v->count || count > v->count - relative)
        return 0;
    /* MBR and all reserved sectors stay read-only, including the BPB. */
    if (writing && (!v->writable || v->slot != 1 || relative < v->reserved))
        return 0;
    *absolute = v->first + relative;
    return 1;
}
int pmd_sector(struct pmd_volume *v, pmd_lba relative, int write,
               pmd_io io, unsigned char *buf)
{
    pmd_lba lba, fat2, data;
    if (!pmd_address(v, relative, 1, write, &lba)) return 0;
    /* FAT1 is authoritative. Mirror each successful FAT1 write before
     * returning; never let a stale cached FAT2 sector overwrite its mirror. */
    fat2 = (pmd_lba)v->reserved + v->fat_sectors;
    data = fat2 + v->fat_sectors;
    if (write && relative >= fat2 && relative < data) return 1;
    if (io(v->slot, lba, write, buf)) {
        if (!write || relative < v->reserved || relative >= fat2 ||
            io(v->slot, lba + v->fat_sectors, 1, buf)) return 1;
    }
    /* Never retry a write with unknown completion. Explicit reprobe required. */
    pmd_close(v);
    return 0;
}
