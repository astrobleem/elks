/* Byte-level emulator of the PicoMEM disk mailbox; no host device access.
 * cc -DPMDISK_HOST picomem-mailbox.c ../../arch/i86/drivers/block/picomem-mailbox.c
 */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../../arch/i86/drivers/block/picomem-mailbox.h"

static unsigned char ram[8192], disk[512], buf[512];
static int issued, transfers, fault, phase, polls;
static const pmd_lba dp = 0xd4000UL, bp = 0x75407UL;

static void pointer(unsigned off, pmd_lba addr)
{
    ram[off] = addr & 15; ram[off+1] = 0;
    ram[off+2] = addr >> 4; ram[off+3] = addr >> 12;
}
unsigned char pmd_get(unsigned off) {assert(off<sizeof(ram)); polls++; return ram[off];}
unsigned char pmd_status(void) {return (fault==8 && phase==3) || phase==1 || phase==2;}
void pmd_issue(void)
{
    int wr = ram[0x41] == 3;
    assert(ram[PMD_PC]==1 && ram[0x40]==1 && (wr || ram[0x41]==2));
    assert(ram[0x42]==7 && ram[0x43]==0 && ram[0x4c]==0x40 && ram[0x4d]==0x75);
    assert(ram[0x44]==(63|0xc0) && ram[0x45]==0xff && ram[0x46]==0x81 && ram[0x47]==15);
    issued++; phase=1;
    ram[PMD_COMMAND] = fault==1 ? 9 : (fault==6 || fault==7) ? 0 : 8;
    if (fault!=3) ram[PMD_PM]=1;
    if (!wr) memcpy(ram+PMD_WINDOW,disk,512);
    pointer(PMD_PARAM, wr?bp:dp+PMD_WINDOW);
    pointer(PMD_PARAM+4, wr?dp+PMD_WINDOW:bp);
    if (fault==2) ram[PMD_PARAM]++;
}
void pmd_put(unsigned off,unsigned char val)
{
    assert(off<sizeof(ram)); ram[off]=val;
    if (off!=PMD_PC || !phase) return;
    if (val==3 && phase==1) {
        phase=2;
        if (ram[0x41]==3) memcpy(disk,ram+PMD_WINDOW,512);
        if (fault!=4) ram[PMD_PM]=2;
    } else if (val==1 && phase==2) {
        ram[PMD_COMMAND]=fault==5?8:0;
        ram[PMD_PM]=1;
    } else if (val==0) {
        phase=3; ram[0x41]=fault==7?4:0; ram[0x50]=fault==7?1:0;
    }
}
void pmd_copy(int wr,unsigned char *b)
{
    assert(b==buf);
    if (wr) memcpy(ram+PMD_WINDOW,b,512); else memcpy(b,ram+PMD_WINDOW,512);
    transfers++;
}
static void reset(int f)
{
    memset(ram,0,sizeof(ram)); ram[0]=0x12;
    fault=f; issued=transfers=phase=polls=0;
}
static int run(int wr) {return pmd_mailbox(dp,bp,1,1023,15,63,wr,buf,64);}
int main(void)
{
    int i;
    reset(0);
    for(i=0;i<512;i++) buf[i]=(unsigned char)(3*i+31);
    assert(run(1) && issued==1 && transfers==1 && !memcmp(disk,buf,512));
    reset(0); memset(buf,0,512);
    assert(run(0) && issued==1 && transfers==1 && !memcmp(disk,buf,512));
    reset(0); ram[26]=1; assert(!run(0) && !issued);
    reset(0); ram[PMD_PC]=2; assert(!run(1) && !issued);
    reset(0); assert(!pmd_mailbox(dp,bp,0,0,0,1,1,buf,42) && !issued);
    for(i=1;i<=8;i++) {
        reset(i); assert(!run(1)); assert(issued==1 && polls<220);
        if(i==1 || i==2 || i==3 || i==6 || i==7) assert(!transfers);
    }
    puts("PASS: sector write/read, CHS/physical pointer encoding, busy refusal, bounded failure at every handoff");
    return 0;
}
