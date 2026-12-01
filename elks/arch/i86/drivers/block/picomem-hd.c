/* Native protected-mode driver for the 16K-ROM PicoMEM disk ABI. It
 * replaces the port-level ATA transport only in an explicitly selected
 * kernel. HDD0 is read-only. The checked HDD1 scratch partition is the
 * only permissible write target, optionally enabled at build time. */
#include <linuxmt/config.h>
#include <linuxmt/kernel.h>
#include <linuxmt/genhd.h>
#include <linuxmt/ata.h>
#include <arch/io.h>
#include <arch/segment.h>
#include <arch/seg286.h>
#include "picomem-hd.h"
#include "picomem-mailbox.h"
#include <linuxmt/errno.h>
#include <linuxmt/mm.h>
#include <linuxmt/heap.h>
#include <linuxmt/sched.h>
#include <linuxmt/segment.h>
#include <linuxmt/string.h>
#include <pmdmodule.h>

static sel_t board;
static pmd_lba dp_phys, bounce_phys, capacity[2];
static unsigned int heads[2], spt[2];
static unsigned char bounce[512];
static unsigned char board_epoch, offline;
static struct pmd_volume data;
#if defined(CONFIG_PICOM_DISK_SCRATCH_RW) || defined(CONFIG_PICOM_DISK_SELECTED_RW)
#define PMD_WRITES
#endif
#ifdef CONFIG_PICOM_DISK_SELECTED_RW
static unsigned char selected_rw;
#endif

unsigned char pmd_get(unsigned int off) { return peekb(off, board); }
void pmd_put(unsigned int off, unsigned char value) { pokeb(off, board, value); }
unsigned char pmd_status(void) { return inb(0x2a0); }
void pmd_issue(void) { outw(0, 0x2a1); outb(0x88, 0x2a0); }
void pmd_copy(int write, unsigned char *buf)
{
    if (write) fmemcpyw((void *)PMD_WINDOW, board, buf, KERNEL_DS, 256);
    else fmemcpyw(buf, KERNEL_DS, (void *)PMD_WINDOW, board, 256);
}

static int raw(unsigned int slot, pmd_lba lba, int wr, unsigned char *buf)
{
    unsigned int h, c, s;
    pmd_lba track;
    if (offline || slot > 1 || lba >= capacity[slot] || buf != bounce)
        return 0;
    /* No path may send a boot-drive write or touch the scratch identity
     * sectors. pmd_sector() additionally bounds and mirrors FAT writes. */
    if (wr && (slot != 1 || !data.writable || lba < data.first + data.reserved ||
               lba - data.first >= data.count))
        return 0;
    if (pmd_get(3) != board_epoch) goto lost;
    if (!(pmd_get(0xb4 + slot) & 0x80)) return 0;
    track = lba / spt[slot];
    s = (unsigned int)(lba % spt[slot]) + 1;
    c = (unsigned int)(track / heads[slot]);
    h = (unsigned int)(track % heads[slot]);
    if (pmd_mailbox(dp_phys, bounce_phys, slot, c, h, s, wr, buf, 250000UL))
        return 1;
lost:
    offline = 1;
    printk("picomem: disk I/O stopped\n");
    return 0;
}

int pmd_detect(void)
{
    sel_t rom;
    pmd_lba addr;
    unsigned i;
    unsigned char sum;
    bounce_phys = desc_base(KERNEL_DS) + (unsigned int)bounce;
    if (bounce_phys < 0x500UL || bounce_phys > 0x9fe00UL) return 0;
    rom = desc_alloc(0xc0000UL, 0x4000, DESC_KDATA);
    if (!rom) return 0;
    for (addr = 0xc0000UL; addr <= 0xeb000UL; addr += 2048) {
        desc_set(rom, addr, 0x4000, DESC_KDATA);
        if (peekw(0,rom) != 0xaa55 || peekb(2,rom) != 32 ||
            peekw(6,rom) != 0x4d50 || peekw(8,rom) != 0x4942 ||
            peekw(10,rom) != 0x534f) continue; /* PMBIOS */
        sum = 0;
        for (i=0; i<0x4000; i++) sum += peekb(i,rom);
        if (sum || dp_phys) goto bad;  /* damaged or ambiguous board */
        dp_phys = addr + 0x4000;
    }
    if (!dp_phys) goto bad;
    board = desc_set(rom, dp_phys, PMD_WINDOW + 512, DESC_KDATA);
    if (pmd_get(0) != 0x12 || pmd_get(9) || pmd_get(26) ||
        pmd_get(PMD_PC) || pmd_get(PMD_PM) || pmd_status()) goto bad;
    board_epoch = pmd_get(3);
    return 1;
bad:
    board = 0;
    dp_phys = 0;
    desc_free(rom);
    return 0;
}

static int pmd_geometry(unsigned int slot, struct drive_infot *info)
{
    unsigned int off, cyl, nheads, sectors;
    if (!board || offline || slot > 1 || pmd_get(21) <= slot ||
        !(pmd_get(0xb4 + slot) & 0x80)) return 0;
    off = 32 + slot * 16;
    cyl = pmd_get(off) | ((unsigned int)pmd_get(off+1) << 8);
    nheads = pmd_get(off+2);
    sectors = pmd_get(off+14);
    if (!cyl || cyl > 1024 || !nheads || !sectors || sectors > 63) return 0;
    spt[slot] = sectors;
    heads[slot] = nheads;
    capacity[slot] = (pmd_lba)cyl * nheads * sectors;
    info->cylinders = cyl; info->heads = nheads; info->sectors = sectors;
    info->sector_size = 512; info->fdtype = HARDDISK;
    return 1;
}

int pmd_drive(unsigned int slot, struct drive_infot *info)
{
    if (!pmd_geometry(slot, info)) return 0;
#ifndef CONFIG_PICOM_DISK_DATA_MODULE
    int allow = 0;
#if defined(CONFIG_PICOM_DISK_SCRATCH_RW) && !defined(CONFIG_PICOM_DISK_DATA_LATE)
    allow = (heads[slot] == 16 && spt[slot] == 63 && capacity[slot] == 8064);
#endif
    if (slot == 1 && !pmd_open(&data, slot, capacity[slot], allow, raw, bounce)) return 0;
#endif
    show_drive_info(info,"cf",slot,1,slot == 1 && data.writable ? " (PicoMEM scratch rw)\n" : " (PicoMEM ro)\n");
    return 1;
}

#ifdef CONFIG_PICOM_DISK_DATA_LATE
#ifdef CONFIG_PICOM_DISK_DATA_MODULE
typedef pmd_lba __far __attribute__((__cdecl__))
    (*pmd_policy_t)(const unsigned char __far *, pmd_lba, pmd_lba);
static segment_s *policy_text;

static pmd_lba mbr_count(void)
{
    return (pmd_lba)bounce[458] | ((pmd_lba)bounce[459] << 8) |
           ((pmd_lba)bounce[460] << 16) | ((pmd_lba)bounce[461] << 24);
}

#ifdef PMD_WRITES
/* Refuse write access to an interrupted mirror. Never guess which copy
 * is valid after a reset. Only checked two-copy FAT16 reaches this. */
static int PMD_FAR pmd_check_mirrors(void)
{
    unsigned i;
    pmd_lba first = data.first + data.reserved;
    unsigned char *saved = heap_alloc(512, HEAP_TAG_DRVR);
    int err = -ENODEV;

    if (!saved) return -ENOMEM;
    for (i = 0; i < data.fat_sectors; i++) {
        if (!raw(1, first + i, 0, bounce)) goto out;
        memcpy(saved, bounce, 512);
        if (!raw(1, first + i + data.fat_sectors, 0, bounce) ||
            memcmp(saved, bounce, 512))
            goto out;
    }
    err = 0;
out:
    heap_free(saved);
    return err;
}
#endif

/* The root loader supplies trusted code. Header checks enforce the ABI and
 * copy bounds, not the trustworthiness of arbitrary kernel-mode x86 code. */
int PMD_FAR pmd_data_module(void *user, struct drive_infot *info,
                           sector_t *first, sector_t *count, unsigned cmd)
{
    struct pmdmod_header hdr;
    segment_s *text;
    pmd_policy_t policy;
    pmd_lba start, limit, size;
    const unsigned char __far *sector = _MK_FP(KERNEL_DS, bounce);
    unsigned off = (unsigned)user;
    int err = -ENODEV;
#ifdef CONFIG_PICOM_DISK_SELECTED_RW
    struct pmd_selection selection;
    struct pmd_identity target;
    if (cmd == PMD_DATA_ATTACH_SELECTED) {
        if (!off || off > 0xffffU - sizeof(selection) ||
            verified_memcpy_fromfs(&selection, user, sizeof(selection)))
            return -EFAULT;
        target.first = selection.first;
        target.count = selection.count;
        target.serial = selection.serial;
        off += sizeof(selection);
        user = (void *)off;
    }
#else
    if (cmd == PMD_DATA_ATTACH_SELECTED) return -EROFS;
#endif
#ifndef CONFIG_PICOM_DISK_SCRATCH_RW
    if (cmd == PMD_DATA_ATTACH_RW) return -EROFS;
#endif
    if (!off || off > 0xffffU - sizeof(hdr) ||
        verified_memcpy_fromfs(&hdr, user, sizeof(hdr)))
        return -EFAULT;
    if (hdr.magic != PMDMOD_MAGIC || hdr.version != PMDMOD_VERSION ||
        !hdr.bytes || hdr.bytes > PMDMOD_MAX)
        return -EINVAL;
    if (off > 0xffffU - sizeof(hdr) - hdr.bytes ||
        verify_area(VERIFY_READ, (char *)user + sizeof(hdr), hdr.bytes))
        return -EFAULT;
    if (policy_text) return -EBUSY;
    if (!pmd_geometry(1, info)) return -ENODEV;
    text = seg_alloc((hdr.bytes + 15) >> 4, SEG_FLAG_FDAT);
    if (!text) return -ENOMEM;
    fmemcpyb(0, text->base, (char *)user + sizeof(hdr), current->t_regs.ds,
             hdr.bytes);
    desc_set(text->base, desc_base(text->base), hdr.bytes, DESC_KCODE);
    policy = (pmd_policy_t)_MK_FP(text->base, 0);
    if (!raw(1, 0, 0, bounce)) goto invalid;
    limit = mbr_count();
    start = policy(sector, 0, capacity[1]);
    if (!start || start >= capacity[1] || !limit || limit > capacity[1] - start)
        goto invalid;
    if (!raw(1, start, 0, bounce)) goto invalid;
    size = policy(sector, start, limit);
    if (!size || size > limit) goto invalid;
    /* The module may reject a volume, but cannot authorize writes by
     * itself. Kernel-side checks independently bind HDD1 and its extent. */
#ifdef CONFIG_PICOM_DISK_SELECTED_RW
    if (cmd == PMD_DATA_ATTACH_SELECTED) {
        if (!pmd_select(&data, 1, capacity[1], &target, raw, bounce) ||
            data.first != start || data.count != size) goto invalid;
        err = pmd_check_mirrors();
        if (err) goto invalid;
        selected_rw = 1;
    } else
#endif
#ifdef CONFIG_PICOM_DISK_SCRATCH_RW
    if (cmd == PMD_DATA_ATTACH_RW) {
        if (heads[1] != 16 || spt[1] != 63 || capacity[1] != 8064 ||
            !pmd_open(&data, 1, capacity[1], 1, raw, bounce) ||
            !data.writable || data.first != start || data.count != size) {
            goto invalid;
        }
        err = pmd_check_mirrors();
        if (err) goto invalid;
    } else
#endif
    {
        data.first = start;
        data.count = size;
        data.slot = 1;
        data.writable = 0;
    }
    *first = start;
    *count = size;
    policy_text = text;
    return 0;
invalid:
#ifdef PMD_WRITES
    if (cmd != PMD_DATA_ATTACH) pmd_close(&data);
#endif
    seg_put(text);
    return err;
}
#else
int pmd_data_extent(struct drive_infot *info, sector_t *first, sector_t *count)
{
    if (!pmd_drive(1, info)) return 0;
    *first = data.first;
    *count = data.count;
    return 1;
}

#endif
void pmd_data_close(void)
{
#ifdef CONFIG_PICOM_DISK_DATA_MODULE
    seg_put(policy_text);
    policy_text = NULL;
#ifdef CONFIG_PICOM_DISK_SELECTED_RW
    selected_rw = 0;
#endif
    memset(&data, 0, sizeof(data));
#else
    pmd_close(&data);
#endif
}
#endif

int pmd_can_write(unsigned minor)
{
#if defined(CONFIG_PICOM_DISK_DATA_MODULE) && !defined(PMD_WRITES)
    return 0;
#else
    return !offline && minor == 9 && data.writable;
#endif
}

/* GenHD uses raw reads to identify partitions. Raw writes (even HDD1) and
 * other partitions are never accepted; the media guard checks each LBA. */
int pmd_xfer(unsigned minor, sector_t lba, int wr, char *buf, ramdesc_t seg)
{
    unsigned int slot = minor >> 3;
    /* HDD1 must have passed its separate volume probe before it can
     * accept block requests. Its initial MBR/BPB reads go through raw().
     * HDD0 needs no optional volume policy and keeps its own access. */
    if (slot == 1 && !data.count) return -1;
    if (wr) {
#if defined(CONFIG_PICOM_DISK_DATA_MODULE) && !defined(PMD_WRITES)
        return -1;
#else
        if (!pmd_can_write(minor) || lba < data.first) return -1;
#ifdef CONFIG_PICOM_DISK_SELECTED_RW
        if (selected_rw && !pmd_bound_media(&data, raw, bounce)) {
            pmd_close(&data);
            return -1;
        }
#endif
        xms_fmemcpyw(bounce, KERNEL_DS, buf, seg, 256);
        if (!pmd_sector(&data, lba-data.first, 1, raw, bounce)) return -1;
#endif
    } else {
        if (!raw(slot, lba, 0, bounce)) return -1;
        xms_fmemcpyw(buf, seg, bounce, KERNEL_DS, 256);
    }
    return 0;
}
