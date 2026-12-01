/* Protected-mode write/cold-read regression for the disposable selected FAT16 fixture. */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <unistd.h>
#include <pmdmodule.h>
static struct { struct pmd_selection selection; struct pmdmod_header header; char code[PMDMOD_MAX+1]; } mod;
static unsigned char io[257], mbr[512], after[512];
static void need(int ok, const char *what)
{
    if (!ok) { printf("PMRW FAIL %s errno=%d\n", what, errno); exit(1); }
}
static unsigned char pattern(unsigned i)
{
    return (i * 37U + (i >> 3) + 0x51U) & 255;
}
static void exact(const char *file)
{
    int f, n, k;
    unsigned pos = 0;
    f = open(file,O_RDONLY); need(f>=0,"file reopen");
    while ((n=read(f,io,sizeof(io)))>0) {
        for(k=0;k<n;k++,pos++) need(io[k]==pattern(pos),"file data");
        need(pos<=4097,"file size");
    }
    need(!n && pos==4097 && close(f)==0,"file length/close");
}
int main(int argc, char **argv)
{
    int boot, fd, i, n, verify, bad, fault;
    unsigned pos;
    need(argc==2,"usage: pmrw write/read/refuse/fault");
    verify=!strcmp(argv[1],"read"); bad=!strcmp(argv[1],"refuse");
    fault=!strcmp(argv[1],"fault");
    need(verify || bad || fault || !strcmp(argv[1],"write"),"mode");
    fd=open("/root/pmd1.kex",O_RDONLY); need(fd>=0,"module open");
    n=read(fd,&mod.header,sizeof(mod.header)+sizeof(mod.code)); close(fd);
    need(n>(int)sizeof(mod.header) && n==(int)(sizeof(mod.header)+mod.header.bytes),
        "module length");
    boot=open("/dev/cfa",O_RDONLY); need(boot>=0 && read(boot,mbr,512)==512,"HDD0 read");
    need(open("/dev/cfa",O_RDWR)<0 && errno==EROFS,"HDD0 write-open refused");
    need(open("/dev/cfa1",O_RDWR)<0 && errno==EROFS,"boot partition write-open refused");
    need(open("/dev/cfb1",O_RDONLY)<0 && errno==ENXIO,"HDD1 initially hidden");
    mod.selection.first=32; mod.selection.count=8000;
    mod.selection.serial=0x41a53918UL;
    if (bad) {
        need(ioctl(boot,PMD_DATA_ATTACH_SELECTED,&mod)<0 && errno==ENODEV,"wrong scratch identity rejected");
        need(open("/dev/cfb1",O_RDONLY)<0 && errno==ENXIO,"wrong volume still hidden");
        puts("PMRW REFUSAL PASS"); return 0;
    }
    need(ioctl(boot,PMD_DATA_ATTACH_SELECTED,&mod)<0 && errno==ENODEV,"wrong serial");
    mod.selection.serial=0x41a53917UL;
    need(ioctl(boot,PMD_DATA_ATTACH,&mod.header)==0,"default attach");
    need(open("/dev/cfb1",O_RDWR)<0 && errno==EROFS,"default is read-only");
    need(ioctl(boot,PMD_DATA_DETACH,0)==0,"readonly detach");
    need(ioctl(boot,PMD_DATA_ATTACH_SELECTED,&mod)==0,"scratch attach");
    need(ioctl(boot,PMD_DATA_ATTACH_SELECTED,&mod)<0 && errno==EBUSY,"duplicate attach");
    need(open("/dev/cfb",O_RDWR)<0,"whole scratch disk write-open refused");
    fd=open("/dev/cfb1",O_RDWR); need(fd>=0,"scratch status open");
    need(ioctl(boot,PMD_DATA_DETACH,0)<0 && errno==EBUSY,"open pins");
    /* The emitter injects an isolated FAT2 I/O failure. Even if the
     * buffered write or sync reports success, the driver must report EIO. */
    if (fault) {
        need(lseek(fd,1024,SEEK_SET)==1024 && read(fd,after,512)==512,"fault setup");
        after[511] ^= 0x40;
        need(lseek(fd,1024,SEEK_SET)==1024,"fault write seek");
        n=write(fd,after,512);
        need(n==512 || n<0,"fault write result");
        sync();
        need(ioctl(fd,0x5059,0)<0 && errno==EIO,"mirror failure observable");
        close(fd);
        need(ioctl(boot,PMD_DATA_DETACH,0)==0,"fault detach");
        need(ioctl(boot,PMD_DATA_ATTACH_SELECTED,&mod)<0 && errno==ENODEV,
             "refuse reattach with different FAT copies");
        need(lseek(boot,0,SEEK_SET)==0 && read(boot,after,512)==512 &&
             !memcmp(mbr,after,512),"HDD0 still readable after scratch failure");
        close(boot);
        puts("PMRW MIRROR FAULT PASS"); return 0;
    }
    close(fd);
    need(mount("/dev/cfb1","/mnt",FST_MSDOS,verify?MS_RDONLY:0)==0,"scratch mount");
    need(ioctl(boot,PMD_DATA_DETACH,0)<0 && errno==EBUSY,"mount pins");
    if (!verify) {
        fd=open("/mnt/pmcheck.dat",O_WRONLY|O_CREAT|O_EXCL,0644);
        need(fd>=0,"new scratch file");
        for(pos=0;pos<4097;pos+=n) {
            n=4097-pos;
            if (n>(int)sizeof(io)) n=sizeof(io);
            for(i=0;i<n;i++)io[i]=pattern(pos+i);
            need(write(fd,io,n)==n,"file write");
        }
        need(close(fd)==0,"file close"); sync();
    }
    exact("/mnt/pmcheck.dat");
    need(umount("/mnt")==0,"unmount");
    fd=open("/dev/cfb1",O_RDONLY); need(fd>=0,"reopen status");
    need(ioctl(fd,0x5059,0)==0,"scratch transport still healthy");
    close(fd);
    need(ioctl(boot,PMD_DATA_DETACH,0)==0,"detach");
    need(open("/dev/cfb1",O_RDONLY)<0 && errno==ENXIO,"HDD1 hidden again");
    need(lseek(boot,0,SEEK_SET)==0 && read(boot,after,512)==512 &&
         !memcmp(mbr,after,512),"boot MBR unchanged");
    close(boot);
    puts(verify?"PMRW COLD READ PASS":"PMRW WRITE PASS");
    return 0;
}
