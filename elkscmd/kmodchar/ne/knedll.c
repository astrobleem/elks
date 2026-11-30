/* Explicit loader for trusted NE libraries. Search only beside the top DLL. */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <kmodne.h>
#include <kmodne_internal.h>

#define PATH_CAP 128
#define MAX_REFS 12
struct node {
    char name[KMODNE_NAME], ref[MAX_REFS][KMODNE_NAME];
    unsigned refs;
};
static struct node chain[KMODNE_SLOTS];
static char added[KMODNE_SLOTS][KMODNE_NAME], directory[PATH_CAP];
static unsigned nadded;
static unsigned char file[KMODNE_MAX_IMAGE];
static struct ne_dll info;
static int ctl;

static unsigned char lower(unsigned char c)
{
    return c>='A' && c<='Z' ? c+32 : c;
}
static int eq(const char *a,const char *b)
{
    while (*a && lower(*a)==lower(*b)) {
        ++a; ++b;
    }
    return lower(*a)==lower(*b);
}
static int safe_name(const char *s)
{
    if (!*s)
        return 0;
    for (;*s;++s)
        if (!((lower(*s)>='a' && lower(*s)<='z') ||
              (*s>='0' && *s<='9') || *s=='_' || *s=='-'))
            return 0;
    return 1;
}

static int query(unsigned int op,const char *name)
{
    struct kmodne_request q;
    if (strlen(name)>=sizeof(q.module)) {
        errno=EINVAL;
        return -1;
    }
    memset(&q,0,sizeof(q));
    strcpy(q.module,name);
    return ioctl(ctl,op,&q);
}

static int read_image(const char *path,struct node *n)
{
    unsigned i, total=0;
    int fd=open(path,O_RDONLY), r;
    unsigned char last;
    if (fd<0)
        return -1;
    while (total<sizeof(file)) {
        unsigned want=sizeof(file)-total;
        if (want>2048) want=2048;
        r=read(fd,file+total,want);
        if (r<=0)
            break;
        total+=r;
    }
    if (total==sizeof(file)) {
        r=read(fd,&last,1);
        if (r>0) {
            close(fd);
            errno=EFBIG;
            return -1;
        }
    }
    close(fd);
    if (r<0)
        return -1;
    if (ne_inspect(&info,file,total) || info.nmod>MAX_REFS ||
        ne_get_module_name(&info,n->name,sizeof(n->name)) || !safe_name(n->name)) {
        errno=ENOEXEC;
        return -1;
    }
    n->refs=info.nmod;
    for (i=0;i<n->refs;++i)
        if (ne_get_dependency(&info,i,n->ref[i],sizeof(n->ref[i])) ||
            !safe_name(n->ref[i])) {
            errno=ENOEXEC;
            return -1;
        }
    return total;
}

static int load_node(const char *path,const char *want,unsigned depth);

static int dependency(const char *name,unsigned int depth)
{
    char path[PATH_CAP];
    unsigned i, dirlen=strlen(directory), len=strlen(name);
    int rc;
    if (eq(name,"ELKS"))
        return 0;
    if (!query(KMODNE_QUERY,name))
        return 0;
    if (errno!=ENOENT)
        return -1;
    if (dirlen+len+5>sizeof(path)) {
        errno=ENAMETOOLONG;
        return -1;
    }
    strcpy(path,directory);
    for (i=0;i<len;++i)
        path[dirlen+i]=lower(name[i]);
    strcpy(path+dirlen+len,".dll");
    rc=load_node(path,name,depth);
    if (rc<0 && errno==ENOENT) {
        /* On a case-sensitive filesystem, try the conventional DOS spelling. */
        for (i=0;i<len;++i) {
            unsigned char c=lower(name[i]);
            path[dirlen+i]=(c>='a' && c<='z') ? c-32 : c;
        }
        strcpy(path+dirlen+len,".DLL");
        rc=load_node(path,name,depth);
    }
    return rc;
}

static int load_node(const char *path,const char *want,unsigned int depth)
{
    struct node *n, again;
    struct kmodne_upload upload;
    unsigned i;
    int len;
    if (depth>=KMODNE_SLOTS) {
        errno=ELOOP;
        return -1;
    }
    n=&chain[depth];
    len=read_image(path,n);
    if (len<0)
        return -1;
    if ((want && !eq(want,n->name)) || eq(n->name,"ELKS")) {
        fprintf(stderr,"%s: internal DLL name is %s\n",path,n->name);
        errno=ENOEXEC;
        return -1;
    }
    for (i=0;i<depth;++i)
        if (eq(chain[i].name,n->name)) {
            errno=ELOOP;
            return -1;
        }
    if (!query(KMODNE_QUERY,n->name))
        return 0; /* Do not reset or record a previously resident module. */
    if (errno!=ENOENT)
        return -1;
    for (i=0;i<n->refs;++i)
        if (dependency(n->ref[i],depth+1)<0)
            return -1;
    if (nadded==KMODNE_SLOTS) {
        errno=ENOSPC;
        return -1;
    }
    /* Re-read after recursive calls used the single shared near buffer. */
    len=read_image(path,&again);
    if (len<0)
        return -1;
    if (!eq(n->name,again.name) || n->refs!=again.refs) {
        errno=ENOEXEC;
        return -1;
    }
    for (i=0;i<n->refs;++i)
        if (!eq(n->ref[i],again.ref[i])) {
            errno=ENOEXEC;
            return -1;
        }
    upload.bytes=len;
    upload.data=file;
    if (ioctl(ctl,KMODNE_LOAD,&upload))
        return -1;
    strcpy(added[nadded++],n->name);
    return 0;
}

static int call_export(const char *name,const char *selector)
{
    struct kmodne_request q;
    unsigned int ord=0;
    if (!safe_name(name) || strlen(name)>=sizeof(q.module) || !*selector) {
        errno=EINVAL;
        return -1;
    }
    memset(&q,0,sizeof(q));
    strcpy(q.module,name);
    if (*selector=='@') {
        while (*++selector) {
            unsigned int d=*selector-'0';
            if (d>9 || ord>(65535U-d)/10U) {
                errno=EINVAL;
                return -1;
            }
            ord=ord*10+d;
        }
        if (!ord) {
            errno=EINVAL;
            return -1;
        }
        q.ordinal=ord;
    } else {
        if (strlen(selector)>=sizeof(q.symbol)) {
            errno=EINVAL;
            return -1;
        }
        strcpy(q.symbol,selector);
    }
    if (ioctl(ctl,KMODNE_CALL,&q))
        return -1;
    printf("%u\n",q.result);
    return 0;
}

int main(int argc,char **argv)
{
    const char *path, *slash;
    unsigned dirlen;
    int err;
    if (!((argc==3 && (!strcmp(argv[1],"load") || !strcmp(argv[1],"unload") ||
        !strcmp(argv[1],"lpt-attach") || !strcmp(argv[1],"lpt-detach"))) ||
        (argc==4 && !strcmp(argv[1],"call")))) {
        fputs("usage: knedll load path/to/name.dll | knedll unload NAME | knedll call NAME EXPORT|@ORDINAL | knedll lpt-attach|lpt-detach NAME\n",stderr);
        return 2;
    }
    ctl=open("/dev/kmodctl",O_RDWR);
    if (ctl<0) {
        perror("/dev/kmodctl");
        return 1;
    }
    path=argv[2];
    if (argc==4) {
        if (!call_export(path,argv[3]))
            return 0;
        perror(path);
        return 1;
    }
    if (strcmp(argv[1],"load")) {
        unsigned int op=!strcmp(argv[1],"unload") ? KMODNE_UNLOAD :
            !strcmp(argv[1],"lpt-attach") ? KMODNE_LPT_ATTACH : KMODNE_LPT_DETACH;
        if (!query(op,path))
            return 0;
        perror(path);
        return 1;
    }
    slash=strrchr(path,'/');
    dirlen=slash ? slash-path+1 : 0;
    if (dirlen>=sizeof(directory)) {
        errno=ENAMETOOLONG;
        perror(path);
        return 1;
    }
    memcpy(directory,path,dirlen);
    if (!load_node(path,NULL,0))
        return 0;
    err=errno;
    while (nadded) {
        const char *name=added[--nadded];
        if (query(KMODNE_UNLOAD,name))
            perror(name);
    }
    errno=err;
    perror(path);
    return 1;
}
