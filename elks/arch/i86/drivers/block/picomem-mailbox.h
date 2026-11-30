#ifndef _PICOMEM_MAILBOX_H
#define _PICOMEM_MAILBOX_H
#include "picomem-volume.h"

/* Offsets in 16K-ROM PicoMEM disk ABI, relative to dual-port RAM. */
#define PMD_PC       0x352
#define PMD_COMMAND  0x353
#define PMD_PM       0x354
#define PMD_PARAM    0x376
#define PMD_WINDOW   0x1000

/* Native adapter owns these primitive operations and the sector bounce. */
unsigned char pmd_get(unsigned int off);
void pmd_put(unsigned int off, unsigned char value);
unsigned char pmd_status(void);
void pmd_issue(void);
void pmd_copy(int write, unsigned char *bounce);
int pmd_mailbox(pmd_lba dpram, pmd_lba bounce, unsigned int slot,
                unsigned int cyl, unsigned int head, unsigned int sect,
                int write, unsigned char *buf, pmd_lba polls);
#endif
