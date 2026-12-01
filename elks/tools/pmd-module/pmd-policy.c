/* Read-only PicoMEM HDD1 volume validator, with no external imports. */
typedef unsigned char byte;
typedef unsigned long lba;
static inline unsigned int u16(const byte __far *p)
{
    return p[0] | ((unsigned int)p[1] << 8);
}
static inline lba u32(const byte __far *p)
{
    return (lba)u16(p) | ((lba)u16(p+2) << 16);
}
lba __far __attribute__((__cdecl__)) pmd_policy(const byte __far *p,
                                              lba first, lba limit)
{
    lba fat, data, total, clusters;
    unsigned int spc, reserved, fats, roots, fat16;
    if (p[510] != 0x55 || p[511] != 0xaa) return 0;
    if (!first) {
        if (p[446] != 0 && p[446] != 0x80) return 0;
        if (p[450] != 4 && p[450] != 6 && p[450] != 0x0e) return 0;
        return u32(p+454);
    }
    if (u16(p+11) != 512 || u32(p+28) != first) return 0;
    spc=p[13]; reserved=u16(p+14); fats=p[16];
    roots=u16(p+17); fat16=u16(p+22);
    if (!spc || (spc & (spc-1)) || spc > 128 || !reserved ||
        (fats != 1 && fats != 2) || !roots || !fat16) return 0;
    total=u16(p+19);
    if (!total) total=u32(p+32);
    if (!total || total > limit) return 0;
    fat=fat16;
    if (fats == 2) fat += fat16;
    data=reserved + fat + (((lba)roots + 15) >> 4);
    if (data >= total) return 0;
    clusters=total-data;
    while (spc > 1) { clusters >>= 1; spc >>= 1; }
    return clusters >= 4085 && clusters < 65525UL &&
           clusters+2 <= ((lba)fat16 << 8) ? total : 0;
}
