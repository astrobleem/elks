#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <kmodchar.h>
#include <kmodlpt.h>
#include <kmodne.h>

static int serial,ctl;
static unsigned char dll[4096];
static struct kmodchar_upload old;
static struct kmodne_request q;

static void say(const char *s) { write(serial,s,strlen(s)); }
static void check(int yes,const char *s)
{
    if (yes) return;
    say("LPT NE FAIL: "); say(s); say("\n");
    exit(1);
}
static void control(unsigned int cmd,int error,const char *msg)
{
    int r=ioctl(ctl,cmd,&q);
    check(error ? r<0 && errno==error : !r,msg);
}

int main(int argc,char **argv)
{
    static const char text[]="ELKS NE driver: the quick brown fox\r\n";
    struct kmodne_upload u;
    int fd,n,i;
    int audit=argc>1 && (!strcmp(argv[1],"scalar") || !strcmp(argv[1],"bulk"));
    serial=open("/dev/ttyS0",O_WRONLY|O_NOCTTY);
    if (serial<0)
        return 2;
    ctl=open("/dev/kmodctl",O_RDWR);
    check(ctl>=0,"open control");
    check(open("/dev/lp0",O_WRONLY)<0 && errno==ENODEV,"before attach");
    fd=open("/root/printer.dll",O_RDONLY);
    check(fd>=0,"open LINK4 printer.dll");
    n=read(fd,dll,sizeof(dll));
    check(n>64 && n<(int)sizeof(dll) && !close(fd),"read LINK4 printer.dll");
    u.bytes=n;
    u.data=dll;
    check(!ioctl(ctl,KMODNE_LOAD,&u),"load NE printer");
    strcpy(q.module,"PRINTER");
    strcpy(q.symbol,"_CheckGate");
    control(KMODNE_CALL,0,"probe service outside operation");
    check(q.result==KMOD_LPT_IOERR,"service refused when not pumping");
    if (argc>1 && !strcmp(argv[1],"absent")) {
        control(KMODNE_LPT_ATTACH,ENODEV,"no BIOS port");
        control(KMODNE_UNLOAD,0,"failure leaves DLL unpinned");
        say("LPT NE ABSENT PASS\n");
        return 0;
    }
    control(KMODNE_LPT_ATTACH,0,"attach /dev/lp0");
    control(KMODNE_LPT_ATTACH,EBUSY,"duplicate attach");
    control(KMODNE_CALL,0,"probe while attached but idle");
    check(q.result==KMOD_LPT_IOERR,"idle did not strobe");
    q.symbol[0]=0;
    q.ordinal=1;
    control(KMODNE_CALL,EINVAL,"typed callback is not a generic call");
    fd=open("/lib/kmod/direct.kmc",O_RDONLY);
    check(fd>=0,"open KMC7 control");
    n=read(fd,old.image,sizeof(old.image));
    check(n>KMODCHAR_HEADER_LEN && !close(fd),"read KMC7 control");
    old.bytes=n;
    check(ioctl(ctl,KMODCHAR_LOAD,&old)<0 && errno==EBUSY,"KMC7 cannot claim port");
    check(open("/dev/lp0",O_RDONLY)<0 && errno==EACCES,"write-only device");
    fd=open("/dev/lp0",O_WRONLY);
    check(fd>=0,"open NE driver");
    control(KMODNE_UNLOAD,EBUSY,"attachment pins library");
    control(KMODNE_LPT_DETACH,EBUSY,"open writer pins attachment");
    for (i=0;i<(int)sizeof(text)-1;i+=n) {
        n=write(fd,text+i,sizeof(text)-1-i);
        check(n>0,"write NE printer");
    }
    check(!close(fd),"close writer");
    if (audit) {
        unsigned calls,busy,partial;
        char log[80];
        strcpy(q.symbol,"_GateCalls");
        q.ordinal=0;
        control(KMODNE_CALL,0,"query DLL-to-host PUMP calls");
        calls=q.result;
        strcpy(q.symbol,"_BusyCalls");
        control(KMODNE_CALL,0,"query BUSY results");
        busy=q.result;
        strcpy(q.symbol,"_ShortBusy");
        control(KMODNE_CALL,0,"query BUSY with accepted prefix");
        partial=q.result;
        sprintf(log,"PUMP service calls %u, BUSY %u, BUSY with prefix %u\n",
            calls,busy,partial);
        say(log);
        /* Count actual service calls, not an always-ready port assumption.
         * Scalar needs one success per byte, span one per completed batch. */
        check(calls>=busy && calls-busy==(!strcmp(argv[1],"scalar")
            ? sizeof(text)-1 : (sizeof(text)-2)/KMOD_LPT_BATCH+1),"PUMP counts");
        check(partial<=busy,"short BUSY count");
    }
    if (argc>1 && !strcmp(argv[1],"guard")) {
        strcpy(q.symbol,"_GuardPass");
        q.ordinal=0;
        control(KMODNE_CALL,0,"query active PUMP guard probes");
        check(q.result==1,"active PUMP span guards");
        say("PUMP span guards passed\n");
    }
    control(KMODNE_UNLOAD,EBUSY,"attachment stays pinned after close");
    control(KMODNE_LPT_DETACH,0,"detach");
    check(open("/dev/lp0",O_WRONLY)<0 && errno==ENODEV,"after detach");
    check(!ioctl(ctl,KMODCHAR_LOAD,&old),"KMC7 can reclaim port");
    control(KMODNE_LPT_ATTACH,EBUSY,"NE cannot take KMC7's port");
    check(!ioctl(ctl,KMODCHAR_UNLOAD,KMOD_UNLOAD_DEVICE),"unload KMC7");
    control(KMODNE_UNLOAD,0,"unload NE DLL");
    say("LPT NE PASS\n");
    return 0;
}
