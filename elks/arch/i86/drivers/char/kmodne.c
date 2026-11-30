#include <linuxmt/config.h>
#include <linuxmt/errno.h>
#include <linuxmt/memory.h>
#include <linuxmt/mm.h>
#include <linuxmt/sched.h>
#include <linuxmt/string.h>
#include <kmodne.h>
#include <kmodne_internal.h>

#if defined(CONFIG_286_PMODE) || !defined(CONFIG_ARCH_IBMPC)
#error NE driver prototype requires a real-mode IBM PC kernel
#endif

/* The root-only control device loads trusted native code, not a sandbox.
 * NE supplies binary linkage; the ELKS service exports are the host ABI. */
#define SLOT_COUNT KMODNE_SLOTS
struct library {
    struct ne_dll ne;
    segment_s *file, *segment[NE_SEG_LIMIT];
    unsigned char depends, loaded;
    char name[KMODNE_NAME];
};
static struct library libs[SLOT_COUNT];
/* Supply the current slot to parser callbacks without exposing kernel
 * objects to the DLL. Neither loading nor a DLL call may reenter. */
static struct library *building;
static unsigned char executing;
static volatile unsigned int addend = 1;
#if defined(CONFIG_KMOD_LPT) && defined(CONFIG_KMOD_STATEFUL)
#define NE_LPT 1
static struct library *printer;
static struct ne_addr printer_entry;
unsigned int __far __attribute__((__cdecl__)) kmod_ne_lpt_emit_gate(unsigned int);
unsigned int __far __attribute__((__cdecl__)) kmod_ne_lpt_write_gate(
    const unsigned char __far *,unsigned int);
int __attribute__((__cdecl__)) kmod_ne_invoke_lpt(unsigned int,
    unsigned int,unsigned int,unsigned int,unsigned int);
#endif

unsigned int __attribute__((__cdecl__)) kmod_ne_invoke(unsigned int,
    unsigned int, unsigned int);
unsigned int __attribute__((__cdecl__)) kmod_ne_init(unsigned int,
    unsigned int,unsigned int,unsigned int);
void __attribute__((__cdecl__)) kmod_ne_wep(unsigned int,
    unsigned int,unsigned int);
unsigned int __far __attribute__((__cdecl__)) kmod_ne_inc(unsigned int);

unsigned int __attribute__((__cdecl__)) kmod_ne_inc_impl(unsigned int value)
{
    return value+addend; /* Deliberate kernel DS access. */
}

static int eq(const char *a,const char *b)
{
    unsigned char x,y;
    do {
        x=*a++; y=*b++;
        if (x>='a' && x<='z') x-=32;
        if (y>='a' && y<='z') y-=32;
        if (x!=y)
            return 0;
    } while (x);
    return 1;
}

static int allocate(uint32_t bytes,int data,uint16_t *seg)
{
    unsigned int i;
    segment_s *s;
    (void)data;
    for (i=0;i<NE_SEG_LIMIT && building->segment[i];++i)
        ;
    if (i==NE_SEG_LIMIT)
        return -1;
    s=seg_alloc((unsigned int)((bytes+15)>>4),SEG_FLAG_KMOD);
    if (!s)
        return -1;
    building->segment[i]=s;
    *seg=s->base;
    return 0;
}

static void release(uint16_t seg)
{
    unsigned int i;
    for (i=0;i<NE_SEG_LIMIT;++i) {
        segment_s *s=building->segment[i];
        if (s && s->base==seg) {
            building->segment[i]=NULL;
            seg_put(s);
            return;
        }
    }
}
static unsigned char read_byte(uint16_t seg,uint16_t off)
{
    return peekb(off,seg);
}
static void write_byte(uint16_t seg,uint16_t off,unsigned char b)
{
    pokeb(off,seg,b);
}

static int slot_by_name(const char *name)
{
    unsigned int i;
    for (i=0;i<SLOT_COUNT;++i)
        if (libs[i].loaded && eq(name,libs[i].name))
            return i;
    return -1;
}

static int resolve(const char *module,const char *symbol,unsigned ordinal,
    struct ne_addr *out)
{
    if (eq(module,"ELKS")) {
        unsigned long p;
        if ((symbol && eq(symbol,"INC")) || (!symbol && ordinal==1))
            p=(unsigned long)kmod_ne_inc;
#ifdef NE_LPT
        else if (symbol && eq(symbol,"LPTEMIT1"))
            p=(unsigned long)kmod_ne_lpt_emit_gate;
        else if (symbol && eq(symbol,"LPTWRITE1"))
            p=(unsigned long)kmod_ne_lpt_write_gate;
#endif
        else
            return -1;
        out->seg=p>>16;
        out->off=p;
        return 0;
    } else {
        int found=slot_by_name(module);
        if (found >= 0 && !ne_find_export(&libs[found].ne,symbol,ordinal,out)) {
            /* A relocated far address remains live until its importing
             * DLL unloads, so pin the provider's slot. */
            building->depends|=1<<found;
            return 0;
        }
    }
    return -1;
}

static const struct ne_ops ops={allocate,release,read_byte,write_byte,resolve};

static void drop(struct library *m)
{
    building=m;
    ne_unload_dll(&m->ne,&ops);
    building=NULL;
    if (m->file)
        seg_put(m->file);
    memset(m,0,sizeof(*m));
}

/* Code/data have already been copied and fixed up. Only the entry table
 * and the two name tables are needed for future imports and calls. */
static void compact_exports(struct library *m)
{
    struct ne_dll *n=&m->ne;
    unsigned int ent=n->entries_end-n->entries;
    unsigned int res=n->resident_end-n->resident;
    unsigned int non=n->nonresident_end-n->nonresident;
    uint32_t bytes=(uint32_t)ent+res+non;
    segment_s *s;
    unsigned int paras;
    if (bytes >= n->size)
        return;
    paras=(unsigned int)((bytes+15)>>4);
    if (paras >= m->file->size)
        return;
    s=seg_alloc(paras,SEG_FLAG_KMOD);
    if (!s)
        return; /* Keep the valid backing image under memory pressure. */
    fmemcpyb(0,s->base,(void *)(unsigned int)n->entries,m->file->base,ent);
    fmemcpyb((void *)ent,s->base,(void *)(unsigned int)n->resident,m->file->base,res);
    if (non)
        fmemcpyb((void *)(ent+res),s->base,(void *)(unsigned int)n->nonresident,
            m->file->base,non);
    seg_put(m->file);
    m->file=s;
    n->file=(ne_bytes)_MK_FP(s->base,0);
    n->size=bytes;
    n->entries=0;
    n->entries_end=n->resident=ent;
    n->resident_end=n->nonresident=ent+res;
    n->nonresident_end=bytes;
    n->nmod=0;  /* The import table is no longer available. */
}

static int load_ne(unsigned int command,unsigned int arg)
{
    struct library *m;
    unsigned int bytes, srcseg, srcoff;
    int slot, rc;
    if (command==KMODNE_LOAD_FAR) {
        struct kmodne_far_upload u;
        if (verified_memcpy_fromfs(&u,(void *)arg,sizeof(u)))
            return -EFAULT;
        bytes=u.bytes;
        srcseg=u.segment;
        srcoff=0;
        if (bytes<64 || bytes>KMODNE_MAX_IMAGE)
            return -EINVAL;
        if (!seg_verify_area(current->pid,srcseg,bytes))
            return -EFAULT;
    } else {
        struct kmodne_upload u;
        if (verified_memcpy_fromfs(&u,(void *)arg,sizeof(u)))
            return -EFAULT;
        bytes=u.bytes;
        srcseg=current->t_regs.ds;
        srcoff=(unsigned int)u.data;
        if (bytes<64 || bytes>KMODNE_MAX_IMAGE)
            return -EINVAL;
        if (srcoff>0xffffU-bytes || verify_area(VERIFY_READ,(void *)srcoff,bytes))
            return -EFAULT;
    }
    for (slot=0;slot<SLOT_COUNT && libs[slot].loaded;++slot)
        ;
    if (slot==SLOT_COUNT)
        return -ENOSPC;
    m=&libs[slot];
    m->file=seg_alloc((bytes+15)>>4,SEG_FLAG_KMOD);
    if (!m->file)
        return -ENOMEM;
    fmemcpyb(0,m->file->base,(void *)srcoff,srcseg,bytes);
    building=m;
    rc=ne_load_dll(&m->ne,(ne_bytes)_MK_FP(m->file->base,0),bytes,&ops);
    building=NULL;
    if (!rc && (ne_get_module_name(&m->ne,m->name,sizeof(m->name)) ||
        (m->ne.initseg && (m->ne.target!=2 || m->ne.heap || !m->ne.ds))))
        rc=NE_FEATURE; /* No OS/2 init or Win16 local heap/runtime. */
    if (!rc && (eq(m->name,"ELKS") || slot_by_name(m->name)>=0)) {
        drop(m);
        return -EBUSY;
    }
    if (rc) {
        drop(m);
        return rc==NE_MEMORY ? -ENOMEM : rc==NE_IMPORT ? -ENOENT : -ENOEXEC;
    }
    if (m->ne.initseg) {
        unsigned int ok;
        executing=1;
        ok=kmod_ne_init(m->ne.initoff,m->ne.segs[m->ne.initseg-1].seg,
            m->ne.segs[m->ne.ds-1].seg,slot+1);
        executing=0;
        if (!ok) {
            drop(m);
            return -ENOEXEC;
        }
    }
    /* Publish only after relocation and optional LibEntry succeed. */
    compact_exports(m);
    m->loaded=1;
    return 0;
}

static int has_nul(const char *s,unsigned int n)
{
    while (n--)
        if (!*s++)
            return 1;
    return 0;
}

static int code_entry(const struct ne_dll *n,const struct ne_addr *entry)
{
    unsigned int i;
    for (i=0;i<n->nseg;++i) {
        const struct ne_segment_map *seg=&n->segs[i];
        if (seg->seg==entry->seg)
            return !(seg->flags&1) && entry->off<seg->size;
    }
    return 0;
}

static unsigned int module_ds(const struct ne_dll *n)
{
    unsigned int ds;
    if (n->ds)
        return n->segs[n->ds-1].seg;
    __asm__ volatile ("movw %%ds,%0" : "=r"(ds));
    return ds;
}

#ifdef NE_LPT
/* Only an exact far address in the attached printer's own DGROUP is a
 * bulk-service buffer. DOS segment aliases, code, the kernel stack, and
 * other DLLs' allocations do not qualify. alloc includes zero-filled BSS
 * but not paragraph padding. Widen before adding for a full 64K segment. */
int kmod_ne_lpt_datarange(unsigned int seg,unsigned int off,unsigned int count)
{
    const struct ne_segment_map *d;
    if (!executing || !printer || !printer->ne.ds)
        return 0;
    d=&printer->ne.segs[printer->ne.ds-1];
    return (d->flags&1) && seg==d->seg && (uint32_t)off + count<=d->alloc;
}

int kmod_ne_lpt_op(unsigned int op,unsigned int arg)
{
    int rc;
    if (!printer || executing || building)
        return -EBUSY;
    executing=1;
    rc=kmod_ne_invoke_lpt(printer_entry.off,printer_entry.seg,
        module_ds(&printer->ne),op,arg);
    executing=0;
    return rc;
}
#endif

int kmod_ne_ioctl(unsigned int command,unsigned int arg)
{
    struct kmodne_request q;
    struct library *m;
    int slot;
    unsigned int i;
    struct ne_addr entry,wep;
    if (executing || building)
        return -EBUSY;
    if (command==KMODNE_LOAD || command==KMODNE_LOAD_FAR)
        return load_ne(command,arg);
    if (verified_memcpy_fromfs(&q,(void *)arg,sizeof(q)))
        return -EFAULT;
    if (!has_nul(q.module,sizeof(q.module)) || !has_nul(q.symbol,sizeof(q.symbol)))
        return -EINVAL;
    slot=slot_by_name(q.module);
    if (slot<0)
        return -ENOENT;
    m=&libs[slot];
    if (command==KMODNE_QUERY)
        return 0;
#ifdef NE_LPT
    if (command==KMODNE_LPT_ATTACH) {
        int rc;
        if (printer)
            return -EBUSY;
        if (ne_find_export(&m->ne,"_LptOp1",0,&entry) ||
            !code_entry(&m->ne,&entry))
            return -ENOEXEC;
        rc=kmod_lpt_ne_prepare();
        if (rc)
            return rc;
        printer_entry=entry;
        printer=m;
        return 0;
    }
    if (command==KMODNE_LPT_DETACH) {
        int rc;
        if (printer!=m)
            return -ENODEV;
        rc=kmod_lpt_ne_detach();
        if (!rc)
            printer=NULL;
        return rc;
    }
#endif
    if (command==KMODNE_UNLOAD) {
#ifdef NE_LPT
        if (printer==m)
            return -EBUSY;
#endif
        for (i=0;i<SLOT_COUNT;++i)
            if (libs[i].loaded && (libs[i].depends & (1<<slot)))
                return -EBUSY;
        /* WEP may call already-linked imports during cleanup. Keep
         * this slot and its dependency pins live until WEP returns. */
        if (m->ne.target==2 && !ne_find_export(&m->ne,"WEP",0,&entry) &&
            code_entry(&m->ne,&entry)) {
            executing=1;
            kmod_ne_wep(entry.off,entry.seg,module_ds(&m->ne));
            executing=0;
        }
        drop(m);
        return 0;
    }
    if (command!=KMODNE_CALL ||
        ne_find_export(&m->ne,*q.symbol ? q.symbol : NULL,q.ordinal,&entry))
        return -ENOENT;
    if (!code_entry(&m->ne,&entry))
        return -ENOEXEC;
    if (m->ne.target==2 && !ne_find_export(&m->ne,"WEP",0,&wep) &&
        entry.seg==wep.seg && entry.off==wep.off)
        return -EINVAL; /* Cleanup takes a parameter; not a no-arg export. */
#ifdef NE_LPT
    if (!ne_find_export(&m->ne,"_LptOp1",0,&wep) &&
        entry.seg==wep.seg && entry.off==wep.off)
        return -EINVAL; /* Device callback requires arguments. */
#endif
    if (verify_area(VERIFY_WRITE,(void *)arg,sizeof(q)))
        return -EFAULT;
    executing=1;
    q.result=kmod_ne_invoke(entry.off,entry.seg,module_ds(&m->ne));
    executing=0;
    memcpy_tofs((void *)arg,&q,sizeof(q));
    return 0;
}
