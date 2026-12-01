/**********************************************************************
 * ELKS ATA-CF driver
 * Supports ATA, XTIDE, XTCF and SOLO/86 controllers.
 *
 * This driver is largely based on Greg Haerr's SSD driver.
 *
 * Ferry Hendrikx, June 2025
 * Greg Haerr, July 2025 Add partition handling
 **********************************************************************/

#include <linuxmt/config.h>
#include <linuxmt/kernel.h>
#include <linuxmt/errno.h>
#include <linuxmt/genhd.h>
#include <linuxmt/ata.h>
#include <linuxmt/devnum.h>
#include <linuxmt/debug.h>
#include <linuxmt/string.h>

#define MAJOR_NR        ATHD_MAJOR
#include "blk.h"
#ifdef CONFIG_PICOM_DISK
#include "picomem-hd.h"
#include <pmdmodule.h>
#endif

/* the following must match with BIOSHD /dev minor numbering scheme*/
#define NUM_MINOR       8       /* max minor devices per drive*/
#define MINOR_SHIFT     3       /* =log2(NUM_MINOR) shift to get drive num*/

#define MAX_DRIVES      2       /* <=256/NUM_MINOR*/
#define NUM_DRIVES      2

static int access_count[NUM_DRIVES];
static struct drive_infot ata_drive_info[NUM_DRIVES];    /* operating drive info */
static struct hd_struct part[NUM_DRIVES << MINOR_SHIFT]; /* partitions start, size*/
static char mbr_modified;

static struct gendisk ata_gendisk = {
    MAJOR_NR,                   /* Major number */
    "cf",                       /* Major name */
    MINOR_SHIFT,                /* Bits to shift to get real from partition */
    1 << MINOR_SHIFT,           /* maximum number of partitions per drive */
    NUM_DRIVES,                 /* maximum number of drives */
    part,                       /* partition table */
    0,                          /* hd drives found */
    ata_drive_info              /* fd/hd drive CHS and type */
};

static int ata_cf_ioctl(struct inode *inode, struct file *file, unsigned int cmd,
    unsigned int arg);
static int ata_cf_open(struct inode *, struct file *);
static void ata_cf_release(struct inode *, struct file *);

static struct file_operations ata_cf_fops = {
    NULL,                       /* lseek */
    block_read,                 /* read */
    block_write,                /* write */
    NULL,                       /* readdir */
    NULL,                       /* select */
    ata_cf_ioctl,               /* ioctl */
    ata_cf_open,                /* open */
    ata_cf_release              /* release */
};

/**********************************************************************
 * ATA-CF functions
 **********************************************************************/

struct gendisk * INITPROC ata_cf_init(void)
{
    int i;

    // register device

    if (dev_disabled(DEV_CFA)) {
        printk("cfa: disabled\n");
        return NULL;
    }
#ifdef CONFIG_PICOM_DISK
    if (!pmd_detect()) {
        printk("picomem: disk board not found or busy\n");
        return NULL;
    }
#endif
    if (register_blkdev(MAJOR_NR, DEVICE_NAME, &ata_cf_fops))
        return NULL;
    blk_dev[MAJOR_NR].request_fn = DEVICE_REQUEST;

#ifndef CONFIG_PICOM_DISK
    ata_reset();
#endif

    // ATA drive detect

    for (i = 0; i < NUM_DRIVES; i++) {
#ifdef CONFIG_PICOM_DISK
#ifdef CONFIG_PICOM_DISK_DATA_LATE
        if (i == 1) break; /* Keep HDD0 and its partition map resident. */
#endif
        if (!pmd_drive(i, &ata_drive_info[i])) break;
        ata_gendisk.nr_hd++;
#else
        if (ata_init(i, &ata_drive_info[i]))
            ata_gendisk.nr_hd++;
#endif
    }

    return &ata_gendisk;
}

static int ata_cf_open(struct inode *inode, struct file *filp)
{
    unsigned short minor = MINOR(inode->i_rdev);
    struct hd_struct *hdp;
    int drive = minor >> MINOR_SHIFT;

    debug_blk("cf%c: open\n", drive+'a');

    if (drive >= NUM_DRIVES)
        return -ENXIO;
    hdp = &part[minor];
    if (hdp->start_sect == NOPART)
        return -ENXIO;

#ifdef CONFIG_PICOM_DISK
    if (filp && (filp->f_mode & FMODE_WRITE) && !pmd_can_write(minor))
        return -EROFS;
#endif

#if NOTYET
    // reidentify device if its not already in use
    if (access_count[drive] == 0) {
        ata_init(drive, &ata_gendisk.drive_info[drive]);
    }
#endif
    if (mbr_modified) {
        init_partitions(&ata_gendisk);
        mbr_modified = 0;
    }

    ++access_count[drive];
    inode->i_size = hdp->nr_sects * ata_drive_info[drive].sector_size;

    return 0;
}

static void ata_cf_release(struct inode *inode, struct file *filp)
{
    kdev_t dev = inode->i_rdev;
    int drive = DEVICE_NR(dev);

    debug_blk("cf%c: release\n", drive+'a');

#ifdef CONFIG_PICOM_DISK_DATA_LATE
    if (drive == 1) {
        if (access_count[drive] == 1) {
            fsync_dev(dev);
            invalidate_inodes(dev);
            invalidate_buffers(dev);
        }
        --access_count[drive];
        return;
    }
#endif
    if (--access_count[drive] == 0) {
        fsync_dev(dev);
        invalidate_inodes(dev);
        invalidate_buffers(dev);
    }
}

#ifdef CONFIG_PICOM_DISK_DATA_LATE
#define PMD_DATA_MINOR  ((1 << MINOR_SHIFT) + 1)

/* Private bring-up control on HDD0 only. Keep the shared mailbox and
 * boot mapping resident; this is a lifetime test, not a module loader. */
static int pmd_data_control(unsigned int cmd, unsigned int arg)
{
    const kdev_t dev = MKDEV(MAJOR_NR, PMD_DATA_MINOR);
    struct hd_struct *p = &part[PMD_DATA_MINOR];
    sector_t first, count;
    if (!suser()) return -EPERM;
    if (!ata_gendisk.nr_hd) return -ENODEV;
    if (cmd == PMD_DATA_ATTACH || cmd == PMD_DATA_ATTACH_RW ||
        cmd == PMD_DATA_ATTACH_SELECTED) {
        if (p->start_sect != NOPART) return -EBUSY;
#ifdef CONFIG_PICOM_DISK_DATA_MODULE
        int err = pmd_data_module((void *)arg, &ata_drive_info[1], &first, &count,
                                  cmd);
        if (err) return err;
#else
        if (cmd != PMD_DATA_ATTACH) return -EROFS;
        if (!pmd_data_extent(&ata_drive_info[1], &first, &count)) return -ENODEV;
#endif
        p->nr_sects = count;
        p->start_sect = first;
        return 0;
    }
    if (p->start_sect == NOPART) return -ENODEV;
    /* A mounted filesystem pins the block open. A queued request also
     * prevents teardown. The last close flushes and invalidates buffers. */
    if (access_count[1] || get_super(dev) || CURRENT) return -EBUSY;
    p->start_sect = NOPART;
    p->nr_sects = 0;
    pmd_data_close();
    memset(&ata_drive_info[1], 0, sizeof(ata_drive_info[1]));
    return 0;
}
#endif

static int ata_cf_ioctl(struct inode *inode, struct file *file, unsigned int cmd,
    unsigned int arg)
{
    int drive;

    /* get sector size called with NULL inode and arg = superblock s_dev */
    if (cmd == IOCTL_BLK_GET_SECTOR_SIZE)
        return ATA_SECTOR_SIZE;

    if (!inode)
        return -EINVAL;

    drive = DEVICE_NR(inode->i_rdev);
    if (drive >= NUM_DRIVES)
        return -ENODEV;
#ifdef CONFIG_PICOM_DISK_DATA_LATE
    if (cmd == PMD_DATA_ATTACH || cmd == PMD_DATA_ATTACH_RW ||
        cmd == PMD_DATA_ATTACH_SELECTED || cmd == PMD_DATA_DETACH) {
        if (MINOR(inode->i_rdev) != 0) return -EINVAL;
        return pmd_data_control(cmd, arg);
    }
#endif

#ifdef CONFIG_PICOM_DISK
    /* Historical scratch-file verifier asks whether a previous write failed. */
    if (cmd == 0x5059 && MINOR(inode->i_rdev) == 9)
        return pmd_can_write(9) ? 0 : -EIO;
#endif
    switch (cmd) {
    case HDIO_GETGEO:   /* need this one for the fdisk/sys/makeboot commands */
       return ioctl_hdio_geometry(&ata_gendisk, inode->i_rdev, (struct hd_geometry *)arg);
    }
    return -EINVAL;
}

/* called by add_request to start I/O after first request added */
static void do_ata_cf_request(void)
{
    struct request *req;
    int ret;

#ifdef CHECK_BLOCKIO
    req = CURRENT;
    if (!req) {
        debug_blk("do_ata_cf_request: NULL request\n");
        return;
    }
#endif

    for (;;) {
        int drive;
        unsigned short minor;
        char *buf;
        int count;
        sector_t start;

        req = CURRENT;
        if (!req)
            return;
        CHECK_REQUEST(req);

        minor = MINOR(req->rq_dev);
        drive = minor >> MINOR_SHIFT;
        buf = req->rq_buffer;
        start = req->rq_sector;
        count = req->rq_nr_sectors;

        if (drive >= NUM_DRIVES || count <= 0) {
            end_request(0);
            continue;
        }
        if (part[minor].start_sect == NOPART || start >= part[minor].nr_sects ||
            (unsigned int)count > part[minor].nr_sects - start) {
              printk("cf%c: sector %ld not in partition (%ld,%ld)\n",
                drive+'a', start, part[minor].start_sect, part[minor].nr_sects);
            end_request(0);
            continue;
        }
        start += part[minor].start_sect;

        while (count > 0) {
#ifdef CONFIG_PICOM_DISK
            ret = pmd_xfer(minor, start, req->rq_cmd == WRITE, buf, req->rq_seg);
#else
            if (req->rq_cmd == WRITE) {
                debug_blk("cf%c: writing sector %lu\n", drive+'a', start);
                ret = ata_write(drive, start, buf, req->rq_seg);
                if (start == 0)
                    mbr_modified = 1;
            } else {
                debug_blk("cf%c: reading sector %lu\n", drive+'a', start);
                ret = ata_read(drive, start, buf, req->rq_seg);
            }
#endif
            if (ret != 0) {         /* I/O error */
                debug_blk("cf%c: I/O error %d cmd %d\n", drive+'a', ret, req->rq_cmd);
                end_request(0);
                return;
            }
            buf += ATA_SECTOR_SIZE;
            start++;
            count--;
        }
        end_request(1);
        return;                     /* synchronous I/O */
    }
}
