#include <fcntl.h>
#include <malloc.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <kmodne_internal.h>

#define FILE_LIMIT 8192
static struct ne_dll provider, consumer;
static unsigned char pfile[FILE_LIMIT], cfile[FILE_LIMIT];
static int serial, segments;
static unsigned host_called;
static int real_alloc(uint32_t size, int data, uint16_t *seg)
{
    (void)data; /* This adapter is real-mode only, no selector permissions. */
    if (_fmemalloc((unsigned)((size+15)>>4),seg))
        return -1;
    ++segments;
    return 0;
}
static void real_release(uint16_t seg) { if (!_fmemfree(seg)) --segments; }
#define PTR(seg,off) ((unsigned char __far *)(((uint32_t)(seg)<<16)|(off)))
static unsigned char real_read(uint16_t s, uint16_t o) { return *PTR(s,o); }
static void real_write(uint16_t s, uint16_t o, unsigned char c) { *PTR(s,o)=c; }
unsigned int __far __attribute__((__cdecl__)) ne_service_inc(unsigned int);
static int real_find(const char *mod, const char *name, unsigned ordinal,
    struct ne_addr *addr)
{
    if (!strcmp(mod,"PROVIDER"))
        return ne_find_export(&provider,name,ordinal,addr);
    if (!strcmp(mod,"ELKS") && name && !strcmp(name,"INC")) {
        uint32_t p=(uint32_t)ne_service_inc;
        addr->seg=p>>16;
        addr->off=p;
        ++host_called;
        return 0;
    }
    return -1;
}
static const struct ne_ops ops={real_alloc,real_release,real_read,real_write,real_find};
static void say(const char *s) { write(serial,s,strlen(s)); }
static void check(int yes, const char *s)
{
    if (yes) return;
    say("NE FAIL: "); say(s); say("\n");
    exit(1);
}
static int image(const char *path, unsigned char *f)
{
    int fd=open(path,O_RDONLY), n=0, r;
    check(fd>=0,"DLL open");
    while (n<FILE_LIMIT && (r=read(fd,f+n,FILE_LIMIT-n))>0)
        n+=r;
    check(n && n<FILE_LIMIT && !r && !close(fd),"DLL read");
    return n;
}
unsigned __attribute__((__cdecl__)) call_ne(unsigned,unsigned,unsigned);
int main(void)
{
    struct ne_addr run, view;
    int pl, cl;
    unsigned actual, ss, pa, pb, at, loc;
    char diag[120];
    serial=open("/dev/ttyS0",O_WRONLY|O_NOCTTY);
    if (serial<0)
        return 2;
    pl=image("/root/provider.dll",pfile);
    cl=image("/root/consumer.dll",cfile);
    check(ne_load_dll(&consumer,cfile,cl,&ops)==NE_IMPORT && !segments,
        "missing dependency rollback");
    /* Pick the source link from the fixture's only provider record. */
    pa=pfile[60]|((unsigned)pfile[61]<<8);
    pb=pfile[pa+34]|((unsigned)pfile[pa+35]<<8);
    at=(pfile[pa+pb]|((unsigned)pfile[pa+pb+1]<<8))<<pfile[pa+50];
    loc=at+(pfile[pa+pb+2]|((unsigned)pfile[pa+pb+3]<<8))+4;
    loc=at+(pfile[loc]|((unsigned)pfile[loc+1]<<8));
    pa=pfile[loc]; pb=pfile[loc+1];
    pfile[loc]=loc-at; pfile[loc+1]=0;
    check(ne_load_dll(&provider,pfile,pl,&ops)==NE_FORMAT && !segments,
        "cycle guard and rollback");
    pfile[loc]=pa; pfile[loc+1]=pb;
    check(!ne_load_dll(&provider,pfile,pl,&ops),"provider");
    check(ne_load_dll(&consumer,cfile,cl-1,&ops)==NE_FORMAT && segments==2,
        "truncated file rollback");
    check(!ne_load_dll(&consumer,cfile,cl,&ops),"consumer");
    check(host_called==1 && segments==4,"independent imports and segments");
    check(!ne_find_export(&consumer,"run",0,&run),"resident named export");
    check(!ne_find_export(&consumer,"view",0,&view),"nonresident movable export");
    __asm__ volatile ("movw %%ss,%0" : "=r" (ss));
    check(ss!=consumer.segs[consumer.ds-1].seg,"foreign DLL DS differs from SS");
    actual=call_ne(run.off,run.seg,consumer.segs[consumer.ds-1].seg);
    sprintf(diag,"NE actual %u pstate %u cstate %u ds %x cs %x ip %x\n",actual,
        real_read(provider.segs[1].seg,0),real_read(consumer.segs[1].seg,0),
        consumer.segs[1].seg,run.seg,run.off);
    say(diag);
    check(actual==29,"first far call");
    check(call_ne(run.off,run.seg,consumer.segs[consumer.ds-1].seg)==65,
        "private DLL state and host call");
    check(call_ne(view.off,view.seg,consumer.segs[consumer.ds-1].seg)==2,
        "private zero-fill and movable entry");
    ne_unload_dll(&consumer,&ops);
    ne_unload_dll(&provider,&ops);
    check(!segments,"unload release");
    say("NE DLL PASS\n");
    return 0;
}
