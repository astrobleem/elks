#include <errno.h>
#include <fcntl.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <unistd.h>
#include <kmodne.h>
#include <linuxmt/mem.h>

static int serial, ctl, mem;
static unsigned short reservation[48];

static void say(const char *s) { write(serial,s,strlen(s)); }
static void check(int yes,const char *why)
{
    if (yes)
        return;
    say("NE STAGE FAIL: "); say(why); say("\n");
    exit(1);
}
static unsigned int free_kib(void)
{
    struct mem_usage m;
    check(!ioctl(mem,MEM_GETUSAGE,&m),"free memory query");
    return m.main_free;
}
static int cli(const char *exe,const char *op,const char *arg)
{
    int status;
    pid_t child=fork();
    check(child!=(pid_t)-1,"fork CLI");
    if (!child) {
        execl(exe,"knedll",op,arg,(char *)0);
        _exit(errno==ENOMEM ? 120 : 127);
    }
    check(wait(&status)==child && WIFEXITED(status),"CLI exit");
    return WEXITSTATUS(status);
}
static void ownership(void)
{
    unsigned short seg;
    struct kmodne_far_upload u;
    int status;
    pid_t child;
    check(!_fmemalloc(2,&seg),"allocate validation segment");
    u.bytes=64;
    u.segment=seg;
    check(ioctl(ctl,KMODNE_LOAD_FAR,&u)<0 && errno==EFAULT,"too short segment");
    check(!_fmemfree(seg),"free small segment");
    check(!_fmemalloc(4,&seg),"allocate cross-process test segment");
    u.segment=seg;
    child=fork();
    check(child!=(pid_t)-1,"fork ownership test");
    if (!child)
        _exit(ioctl(ctl,KMODNE_LOAD_FAR,&u)<0 && errno==EFAULT ? 0 : 1);
    check(wait(&status)==child && !status,"reject another process's segment");
    check(!_fmemfree(seg),"free parent segment");
}

int main(void)
{
    unsigned int i=0, n, before;
    int f, rc;
    char log[96];
    static const char line[]="ELKS NE driver: the quick brown fox\r\n";
    serial=open("/dev/ttyS0",O_WRONLY|O_NOCTTY);
    if (serial<0)
        return 2;
    ctl=open("/dev/kmodctl",O_RDWR);
    mem=open("/dev/kmem",O_RDONLY);
    check(ctl>=0 && mem>=0,"open control devices");
    ownership();
    before=free_kib();
    check(cli("/root/knedll","load","/root/tiny.dll")==1,"short image refusal");
    check(cli("/root/knedll","load","/root/huge.dll")==1,"oversize image refusal");
    check(cli("/root/knedll","load","/root/max.dll")==0,"32767-byte boundary");
    check(cli("/root/knedll","unload","PROVIDER")==0,"unload boundary image");
    check(free_kib()==before,"return all temporary and resident memory");
    while (free_kib()>44 && i<sizeof(reservation)/sizeof(reservation[0])) {
        n=free_kib()-44;
        if (n>8) n=8;
        check(!_fmemalloc(n*64,&reservation[i]),"reserve controlled memory");
        ++i;
    }
    sprintf(log,"NE STAGE headroom %u KiB before launching CLI\n",free_kib());
    say(log);
    rc=cli("/root/kneold","load","/root/printer.dll");
    sprintf(log,"NE STAGE old status %d (120 means exec ENOMEM)\n",rc);
    say(log);
    check(rc==120,"old loader runs out of memory");
    rc=cli("/root/knedll","load","/root/printer.dll");
    sprintf(log,"NE STAGE new status %d\n",rc);
    say(log);
    check(!rc,"small DLL low-memory load");
    check(cli("/root/knedll","lpt-attach","PRINTER")==0,"low-memory attach");
    f=open("/dev/lp0",O_WRONLY);
    check(f>=0,"open low-memory printer");
    for (n=0;n<sizeof(line)-1;n+=rc) {
        rc=write(f,line+n,sizeof(line)-1-n);
        check(rc>0,"low-memory print");
    }
    check(!close(f),"close low-memory printer");
    check(cli("/root/knedll","lpt-detach","PRINTER")==0,"low-memory detach");
    check(cli("/root/knedll","unload","PRINTER")==0,"low-memory unload");
    check(cli("/root/knedll","load","/root/front.dll")==0,"load DLL and dependency");
    check(cli("/root/knedll","unload","FRONT")==0 &&
          cli("/root/knedll","unload","BASE")==0,"dependency unload");
    while (i)
        check(!_fmemfree(reservation[--i]),"release controlled reservation");
    check(free_kib()==before,"no memory leak after low-memory run");
    say("NE STAGE PASS\n");
    return 0;
}
