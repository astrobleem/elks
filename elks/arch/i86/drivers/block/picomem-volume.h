/* Bounded PicoMEM HDD1 data-volume access. The caller supplies the sector
 * transport and a single 512-byte work buffer (not on the kernel stack).
 */
#ifndef _PICOMEM_VOLUME_H
#define _PICOMEM_VOLUME_H

#ifdef PMDISK_HOST
#include <stdint.h>
typedef uint32_t pmd_lba;
#else
#include <linuxmt/types.h>
typedef sector_t pmd_lba;
#endif

struct pmd_volume {
    pmd_lba first, count;
    unsigned char slot, writable;
};

typedef int (*pmd_io)(unsigned int slot, pmd_lba sector, int write,
                      unsigned char *sectorbuf);

/* Open the first primary FAT16 partition. Writable is granted only for the
 * explicitly selected, recognized HDD1 scratch volume. */
int pmd_open(struct pmd_volume *v, unsigned int slot, pmd_lba sectors,
             int request_write, pmd_io io, unsigned char *work);
int pmd_address(const struct pmd_volume *v, pmd_lba relative,
                unsigned int count, int writing, pmd_lba *absolute);
int pmd_sector(struct pmd_volume *v, pmd_lba relative, int write,
               pmd_io io, unsigned char *buf);
#endif
