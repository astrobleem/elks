#ifndef PMDMODULE_H
#define PMDMODULE_H
#define PMD_DATA_ATTACH 0x505a
#define PMD_DATA_DETACH 0x505b
#define PMD_DATA_ATTACH_RW 0x505c
#define PMD_DATA_ATTACH_SELECTED 0x505d
/* Decimal start/count, hex FAT serial. The request is followed by PMD1. */
struct pmd_selection {
    unsigned long first, count, serial;
};
#define PMDMOD_MAGIC    0x4d50
#define PMDMOD_VERSION  1
#define PMDMOD_MAX      768
/* LE header followed by exactly bytes of position-independent, trusted
 * 16-bit code. Entry offset zero is far cdecl. It receives a read-only
 * 512-byte sector, the candidate volume start, and a sector limit.
 * With start zero the sector is the MBR and the result is the first LBA.
 * Otherwise the sector is the BPB and the result is the usable count.
 * Return zero to reject either stage. No imports or persistent globals.
 * The kernel retains geometry, I/O, bounds, and device ownership. */
struct pmdmod_header {
    unsigned short magic, version, bytes;
};
#endif
