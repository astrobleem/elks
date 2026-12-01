/*
 * Native ELKS regression for the opt-in protected-mode PicoMEM HDD1.
 * Run as root with /dev/cfa on the boot transport, /dev/cfb1 detached,
 * /mnt unmounted, and a disposable FAT16 volume in the HDD1 slot.
 * No disk writes: even the attempted RW open must be rejected. Pass a PMD1 module
 * filename when testing a module-enabled kernel. Use --live to check
 * a read-only mount after pmdctl attaches the module and exits.
 */
#include <fcntl.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <errno.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <pmdmodule.h>
#define ATTACH PMD_DATA_ATTACH
#define DETACH PMD_DATA_DETACH
static struct {
 struct pmdmod_header header;
 char code[PMDMOD_MAX+1];
} blob;
static char before[512], after[512];
static void check(int result, const char *tag) {
 if (!result) { printf("FAIL %s errno %d\n",tag,errno); exit(1); }
 printf("OK %s\n",tag);
}
int main(int argc, char **argv) {
 int boot, data, i, f, n;
 void *mod=0;
 if (argc == 2 && !strcmp(argv[1],"--live")) {
  data=open("/dev/cfb1",O_RDONLY);
  check(data>=0 && read(data,after,512)==512,"live volume");
  close(data);
  check(mount("/dev/cfb1","/mnt",FST_MSDOS,MS_RDONLY)==0,"live mount");
  check(umount("/mnt")==0,"live unmount");
  return 0;
 }
 boot=open("/dev/cfa",O_RDONLY);
 check(boot>=0,"boot open");
 check(read(boot,before,512)==512,"boot read");
 check(open("/dev/cfb1",O_RDONLY)<0 && errno==ENXIO,"initially hidden");
 if (argc > 1) {
  f=open(argv[1],O_RDONLY);
  check(f>=0,"module file open");
  n=read(f,&blob,sizeof(blob));
  close(f);
  check(n>(int)sizeof(blob.header) && n==(int)(sizeof(blob.header)+blob.header.bytes) &&
        blob.header.magic==PMDMOD_MAGIC && blob.header.version==PMDMOD_VERSION &&
        blob.header.bytes<=PMDMOD_MAX,"module file validated");
  check(ioctl(boot,ATTACH,0)<0 && errno==EFAULT,"missing module refused");
  blob.header.version++;
  check(ioctl(boot,ATTACH,&blob)<0 && errno==EINVAL,"wrong version refused");
  blob.header.version--;
  mod=&blob;
 }
 check(ioctl(boot,ATTACH,mod)==0,"attach");
 check(ioctl(boot,ATTACH,mod)<0 && errno==EBUSY,"duplicate refused");
 data=open("/dev/cfb1",O_RDONLY);
 check(data>=0,"second open");
 check(ioctl(boot,DETACH,0)<0 && errno==EBUSY,"open pins");
 check(read(data,after,512)==512 && (unsigned char)after[510]==0x55 &&
       (unsigned char)after[511]==0xaa,"second read");
 close(data);
 check(open("/dev/cfb1",O_RDWR)<0 && errno==EROFS,"RW open refused");
 check(mount("/dev/cfb1","/mnt",FST_MSDOS,MS_RDONLY)==0,"mounted read only");
 check(ioctl(boot,DETACH,0)<0 && errno==EBUSY,"mount pins");
 check(umount("/mnt")==0,"unmounted");
 check(ioctl(boot,DETACH,0)==0,"detach");
 check(open("/dev/cfb1",O_RDONLY)<0 && errno==ENXIO,"hidden again");
 check(lseek(boot,0L,0)==0 && read(boot,after,512)==512 && !memcmp(before,after,512),"boot unchanged");
 check(ioctl(boot,ATTACH,mod)==0,"reattach");
 check(ioctl(boot,DETACH,0)==0,"detach again");
 for (i=0;i<80;i++) {
  if (ioctl(boot,ATTACH,mod)<0 || mount("/dev/cfb1","/mnt",FST_MSDOS,MS_RDONLY)<0 ||
      umount("/mnt")<0 || ioctl(boot,DETACH,0)<0) {
    printf("FAIL cycle %d errno %d\n",i,errno);
    return 1;
  }
 }
 puts("OK 80 mount cycles");
 close(boot);
 puts("PM DISK PASS");
 return 0;
}
