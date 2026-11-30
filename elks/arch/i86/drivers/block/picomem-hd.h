#ifndef _PICOMEM_HD_H
#define _PICOMEM_HD_H
int pmd_detect(void);
int pmd_drive(unsigned int drive, struct drive_infot *info);
int pmd_can_write(unsigned minor);
int pmd_xfer(unsigned minor, sector_t sector, int write, char *buf, ramdesc_t seg);
#endif
