#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/time.h>
#include <unistd.h>
#include <kmodchar.h>

static int serial, ctl;
static struct kmodchar_upload img;

static void say(const char *s) { write(serial, s, strlen(s)); }
static void check(int yes, const char *s)
{
    if (yes)
        return;
    say("LPT FAIL: "); say(s); say("\n");
    exit(1);
}
static long elapsed(struct timeval *a, struct timeval *b)
{
    return (b->tv_sec-a->tv_sec)*1000L+(b->tv_usec-a->tv_usec)/1000L;
}
static void load(const char *p, int absent)
{
    int f=open(p,O_RDONLY), n;
    check(f>=0,"module file");
    n=read(f,img.image,sizeof(img.image));
    check(n>KMODCHAR_HEADER_LEN&&!close(f),"module read");
    img.bytes=n;
    check(absent ? ioctl(ctl,KMODCHAR_LOAD,&img)<0 && errno==ENODEV :
        !ioctl(ctl,KMODCHAR_LOAD,&img),"load/absence");
}
static void unload(void)
{
    check(!ioctl(ctl,KMODCHAR_UNLOAD,KMOD_UNLOAD_DEVICE),"unload");
}

static int nonblock(int fd, const char *bytes, unsigned int count)
{
    int n, i;
    for (i = 0; i < 12; ++i) {
        n = write(fd, bytes, count);
        if (n >= 0 || errno != EAGAIN)
            return n;
    }
    return -1;
}

int main(int argc, char **argv)
{
    static const char direct[] = "0123456789abcdefghijklmnopqrstuvwxyz\r\n";
    static const char retry[] = "busy then ready\r\n";
    struct timeval before, after;
    int fd, n, off;
    (void)argv;

    serial=open("/dev/ttyS0", O_WRONLY|O_NOCTTY);
    if (serial<0)
        return 2;
    ctl=open("/dev/kmodctl",O_RDWR);
    check(ctl>=0,"control");
    if (argc>1) {
        load("/lib/kmod/direct.kmc",1);
        say("LPT ABSENT PASS\n");
        return 0;
    }
    load("/lib/kmod/direct.kmc",0);
    fd=open("/dev/lp0",O_WRONLY);
    check(fd>=0,"printer open");
    for (off=0;off<(int)sizeof(direct)-1;off+=n) {
        n=write(fd,direct+off,sizeof(direct)-1-off);
        check(n>0,"direct output");
    }
    check(ioctl(ctl,KMODCHAR_UNLOAD,KMOD_UNLOAD_DEVICE)<0 && errno==EBUSY,
        "open pins printer");
    check(!close(fd),"close");
    unload();

    load("/lib/kmod/busy.kmc",0);
    fd=open("/dev/lp0",O_WRONLY|O_NONBLOCK);
    check(fd>=0,"nonblock open");
    /* QEMU's LPT can first report BUSY for the previous physical strobe. */
    check(nonblock(fd,"ZY",2)==1,"only strobed byte accepted");
    check(nonblock(fd,"Y",1)==1 && !close(fd),"retry unsent suffix");
    fd=open("/dev/lp0",O_WRONLY);
    check(fd>=0 && !gettimeofday(&before,0),"blocking open");
    check(write(fd,retry,sizeof(retry)-1)==16 && !gettimeofday(&after,0),"resumed write");
    check(elapsed(&before,&after)>=25 && elapsed(&before,&after)<1000,"timer wake");
    check(write(fd,retry+16,sizeof(retry)-1-16)==sizeof(retry)-1-16 && !close(fd),
        "blocking suffix");
    unload();

    load("/lib/kmod/stall.kmc",0);
    fd=open("/dev/lp0",O_WRONLY);
    check(fd>=0 && !gettimeofday(&before,0),"stall open");
    check(write(fd,"NEVER",5)<0 && errno==EAGAIN && !gettimeofday(&after,0),"bounded stall");
    check(elapsed(&before,&after)>=850 && elapsed(&before,&after)<2300,"stall duration");
    check(!close(fd),"stall close");
    unload();

    load("/lib/kmod/direct.kmc",0);
    fd=open("/dev/lp0",O_WRONLY);
    check(fd>=0 && write(fd,"recovered\r\n",11)==11 && !close(fd),"unload and recover");
    unload();
    say("LPT PASS\n");
    return 0;
}
