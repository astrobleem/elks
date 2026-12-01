#ifndef _PICOMEM_HD_H
#define _PICOMEM_HD_H
int pmd_detect(void);
int pmd_drive(unsigned int drive, struct drive_infot *info);
int pmd_can_write(unsigned minor);
int pmd_xfer(unsigned minor, sector_t sector, int write, char *buf, ramdesc_t seg);
#ifdef CONFIG_PICOM_DISK_DATA_LATE
#ifdef CONFIG_PICOM_DISK_DATA_MODULE
int __far pmd_data_module(void *user, struct drive_infot *info,
                         sector_t *first, sector_t *count, unsigned cmd);
#else
int pmd_data_extent(struct drive_infot *info, sector_t *first, sector_t *count);
#endif
void pmd_data_close(void);
#endif
#endif
