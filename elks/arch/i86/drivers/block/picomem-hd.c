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

static sel_t board;
static pmd_lba dp_phys, bounce_phys, capacity[2];
static unsigned int heads[2], spt[2];
static unsigned char bounce[512];
static unsigned char board_epoch, offline;
static struct pmd_volume data;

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
    if (pmd_get(3) != board_epoch || !(pmd_get(0xb4 + slot) & 0x80))
        goto lost;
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

int pmd_drive(unsigned int slot, struct drive_infot *info)
{
    unsigned int off, cyl, nheads, sectors;
    int allow = 0;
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
#ifdef CONFIG_PICOM_DISK_SCRATCH_RW
    allow = (nheads == 16 && sectors == 63 && capacity[slot] == 8064);
#endif
    if (slot == 1 && !pmd_open(&data,slot,capacity[slot],allow,raw,bounce)) return 0;
    info->cylinders = cyl; info->heads = nheads; info->sectors = sectors;
    info->sector_size = 512; info->fdtype = HARDDISK;
    show_drive_info(info,"cf",slot,1,slot == 1 && data.writable ? " (PicoMEM scratch rw)\n" : " (PicoMEM ro)\n");
    return 1;
}

int pmd_can_write(unsigned minor)
{
    return !offline && minor == 9 && data.writable;
}

/* GenHD uses raw reads to identify partitions. Raw writes (even HDD1) and
 * other partitions are never accepted; the media guard checks each LBA. */
int pmd_xfer(unsigned minor, sector_t lba, int wr, char *buf, ramdesc_t seg)
{
    unsigned int slot = minor >> 3;
    if (wr) {
        if (!pmd_can_write(minor) || lba < data.first) return -1;
        xms_fmemcpyw(bounce, KERNEL_DS, buf, seg, 256);
        if (!pmd_sector(&data, lba-data.first, 1, raw, bounce)) return -1;
    } else {
        if (!raw(slot, lba, 0, bounce)) return -1;
        xms_fmemcpyw(buf, seg, bounce, KERNEL_DS, 256);
    }
    return 0;
}
