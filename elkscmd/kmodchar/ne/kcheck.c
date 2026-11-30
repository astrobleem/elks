#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <unistd.h>
#include <kmodne.h>
#include <linuxmt/mem.h>

static unsigned char file[8192];
static int serial, ctl;
static void say(const char *s) { write(serial,s,strlen(s)); }
static void check(int yes,const char *s)
{
    if (yes) return;
    say("KNE FAIL: "); say(s); say("\n");
    exit(1);
}

static void load(const char *path,int error)
{
    int f=open(path,O_RDONLY), n;
    struct kmodne_upload u;
    char log[100];
    check(f>=0,"open library");
    n=read(f,file,sizeof(file));
    check(n>64 && n<(int)sizeof(file) && !close(f),"read library");
    u.bytes=n;
    u.data=file;
    n=ioctl(ctl,KMODNE_LOAD,&u);
    sprintf(log,"KNE load %s rc=%d errno=%d expected=%d\n",path,n,errno,error);
    say(log);
    check(error ? n<0 && errno==error : !n,"load outcome");
}

static void unload(const char *name,int error)
{
    struct kmodne_request q;
    int r;
    memset(&q,0,sizeof(q));
    strcpy(q.module,name);
    r=ioctl(ctl,KMODNE_UNLOAD,&q);
    check(error ? r<0 && errno==error : !r,"unload/dependency pin");
}

static unsigned int invoke(const char *mod,const char *symbol,unsigned int ordinal)
{
    struct kmodne_request q;
    memset(&q,0,sizeof(q));
    strcpy(q.module,mod);
    if (symbol) strcpy(q.symbol,symbol);
    q.ordinal=ordinal;
    check(!ioctl(ctl,KMODNE_CALL,&q),"invoke");
    return q.result;
}

static int is_loaded(const char *name)
{
    struct kmodne_request q;
    memset(&q,0,sizeof(q));
    strcpy(q.module,name);
    if (!ioctl(ctl,KMODNE_QUERY,&q))
        return 1;
    check(errno==ENOENT,"query");
    return 0;
}
static void auto_load(const char *path,unsigned int fail)
{
    pid_t child=fork();
    int status;
    check(child!=(pid_t)-1,"fork dependency loader");
    if (!child) {
        execl("/root/knedll","knedll","load",path,(char *)0);
        _exit(127);
    }
    check(wait(&status)==child && WIFEXITED(status) &&
        WEXITSTATUS(status)==fail,"knedll load outcome");
}

static void cli_call(const char *mod,const char *ex,const char *value)
{
    pid_t child;
    int p[2], status, got;
    char bytes[16]={0};
    check(!pipe(p),"knedll pipe");
    child=fork();
    check(child!=(pid_t)-1,"fork CLI call");
    if (!child) {
        close(p[0]);
        if (dup2(p[1],1)!=1)
            _exit(126);
        close(p[1]);
        execl("/root/knedll","knedll","call",mod,ex,(char *)0);
        _exit(127);
    }
    close(p[1]);
    got=read(p[0],bytes,sizeof(bytes)-1);
    close(p[0]);
    check(wait(&status)==child && !status && got>0 && !strcmp(bytes,value),
        "knedll printed returned AX");
}

static unsigned int main_used(int mem)
{
    struct mem_usage u;
    check(!ioctl(mem,MEM_GETUSAGE,&u),"read main memory usage");
    return u.main_used;
}

static void verify_export_storage(void)
{
    int mem=open("/dev/kmem",O_RDONLY);
    unsigned int before,normal,padded;
    char log[96];
    check(mem>=0,"open memory info");
    before=main_used(mem);
    load("/root/provider.dll",0);
    normal=main_used(mem);
    check(invoke("provider","ADD",0)==10,"compact named export");
    unload("provider",0);
    check(main_used(mem)==before,"compact ordinary unload");
    load("/root/nepad.dll",0);
    padded=main_used(mem);
    check(invoke("provider",NULL,1)==10,"padded DLL ordinal");
    unload("provider",0);
    sprintf(log,"KNE resident RAM KiB: empty %u, normal %u, padded %u, after %u\n",
        before,normal,padded,main_used(mem));
    say(log);
    check(padded==normal && main_used(mem)==before,"do not retain unused file bytes");
    close(mem);
}

int main(void)
{
    pid_t child;
    int status;
    serial=open("/dev/ttyS0",O_WRONLY|O_NOCTTY);
    if (serial<0) return 2;
    ctl=open("/dev/kmodctl",O_RDWR);
    check(ctl>=0,"control");
    load("/root/consumer.dll",ENOENT);
    load("/root/provider.dll",0);
    load("/root/provider.dll",EBUSY);
    load("/root/consumer.dll",0);
    unload("provider",EBUSY);
    check(invoke("consumer","Run",0)==29,"first kernel call and restored DS");
    check(invoke("consumer",NULL,1)==65,"second call by ordinal, private data");
    check(invoke("consumer","view",0)==2,"movable named export");
    child=fork();
    check(child!=(pid_t)-1,"fork");
    if (!child) {
        struct kmodne_request q;
        memset(&q,0,sizeof(q));
        strcpy(q.module,"consumer");
        _exit(!setuid(1) && ioctl(ctl,KMODNE_UNLOAD,&q)<0 &&
            errno==EPERM ? 0 : 1);
    }
    check(wait(&status)==child && !status,"root-only control");
    unload("consumer",0);
    unload("provider",0);
    unload("provider",ENOENT);
    load("/root/provider.dll",0);
    load("/root/consumer.dll",0);
    check(invoke("consumer","RUN",0)==29,"fresh private data on reload");
    unload("consumer",0);
    unload("provider",0);
    load("/root/stock.dll",0);
    check(invoke("stock","ADDTHREE",0)==11,"Microsoft LINK4 export and host import");
    check(invoke("stock",NULL,1)==15,"LINK4 private initialized data");
    unload("stock",0);
    load("/root/bad.dll",ENOEXEC);
    load("/root/bad.dll",ENOEXEC);
    unload("bad",ENOENT);
    load("/root/init.dll",0);
    check(invoke("init","ADDTHREE",0)==11,"LINK4 header initialization and host gate");
    check(invoke("init",NULL,1)==15,"LibEntry ran exactly once");
    unload("init",0);
    load("/root/init.dll",0);
    check(invoke("init",NULL,1)==11,"LibEntry ran on reload");
    unload("init",0);
    /* Explicit _loadds is the control: the compiler already reloads DS.
     * Reset both libraries before testing the ordinary /Gw prologue. */
    load("/root/base.dll",0);
    load("/root/front.dll",0);
    check(invoke("front","_RunExplicit",0)==16,"explicit Microsoft C _loadds control");
    say("KNE EXPLICIT DS PASS\n");
    unload("front",0);
    unload("base",0);
    load("/root/base.dll",0);
    load("/root/front.dll",0);
    check(invoke("front","_Run",0)==28,"Microsoft C DLL-to-DLL DS");
    check(invoke("front",NULL,1)==63,"Microsoft C independent data across calls");
    check(invoke("base","_Bump",0)==22,"Microsoft C provider's own state");
    unload("front",0);
    check(invoke("base","_Bump",0)==29,"stock C WEP ran once with provider pinned");
    unload("base",0);
    auto_load("/root/front.dll",0);
    check(is_loaded("base") && is_loaded("front"),"automatic dependency");
    cli_call("front","_Run","28\n");
    auto_load("/root/front.dll",0);
    cli_call("front","@1","63\n");
    unload("base",EBUSY);
    unload("front",0);
    unload("base",0);

    auto_load("/root/wrong/consumer.dll",1);
    check(!is_loaded("stock") && !is_loaded("provider") && !is_loaded("consumer"),
        "misnamed file not published");
    auto_load("/root/cycle/consumer.dll",1);
    check(!is_loaded("consumer"),"cycle rejection");

    auto_load("/root/rollback/consumer.dll",1);
    check(!is_loaded("provider") && !is_loaded("consumer"),"rollback new dependency");
    load("/root/provider.dll",0);
    check(invoke("provider","ADD",0)==10,"pre-existing private data");
    auto_load("/root/rollback/consumer.dll",1);
    check(is_loaded("provider") && invoke("provider",NULL,1)==13 &&
        !is_loaded("consumer"),"rollback preserved existing instance");
    unload("provider",0);
    if (!access("/root/wfront.dll",R_OK)) {
        auto_load("/root/wfront.dll",0);
        check(is_loaded("wbase") && is_loaded("wfront"),"Watcom dependency");
        unload("wbase",EBUSY);
        cli_call("wfront","_ByName","16\n");
        cli_call("wfront","@2","30\n");
        cli_call("wfront","@1","49\n");
        check(invoke("wbase","_Bump",0)==21,"Watcom provider has its own DS");
        unload("wfront",0);
        unload("wbase",0);
        say("KNE OPEN WATCOM PASS\n");
    }
    verify_export_storage();
    say("KERNEL NE PASS\n");
    return 0;
}
