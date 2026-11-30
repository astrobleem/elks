#ifdef __KERNEL__
#include <linuxmt/string.h>
#include <linuxmt/memory.h>
#else
#include <string.h>
#endif
#include <kmodne_internal.h>

static unsigned get(ne_bytes f, uint32_t at)
{
#ifdef __KERNEL__
    /* A real-mode selector is not the numeric high half of a linear
     * address. Combine offsets explicitly before reading the selector. */
    return peekb((unsigned int)_FP_OFF(f)+(unsigned int)at,_FP_SEG(f));
#else
    return f[at];
#endif
}
static unsigned u16(ne_bytes f, uint32_t at)
{
    return get(f,at) | (get(f,at+1)<<8);
}
static uint32_t u32(ne_bytes f, uint32_t at)
{
    return u16(f,at) | ((uint32_t)u16(f,at+2) << 16);
}
static int span(uint32_t off, uint32_t len, uint32_t end)
{
    return off <= end && len <= end-off;
}
static int upper(int c)
{
    return c >= 'a' && c <= 'z' ? c-32 : c;
}
static int same(ne_bytes file, uint32_t p, unsigned len, const char *s)
{
    while (len--) {
        if (!*s || upper(get(file,p++)) != upper(*s++))
            return 0;
    }
    return !*s;
}

static int entry(const struct ne_dll *n, unsigned ordinal, unsigned *seg,
    unsigned *off, int exported)
{
    uint32_t p = n->entries, base = 1;
    ne_bytes f = n->file;
    while (p < n->entries_end && get(f,p)) {
        unsigned count = get(f,p++), type, width;
        if (p >= n->entries_end)
            break;
        type = get(f,p++);
        width = type == 0 ? 0 : type == 255 ? 6 : 3;
        if (!span(p, (uint32_t)width*count, n->entries_end))
            break;
        if (ordinal >= base && ordinal < base+count) {
            p += (ordinal-base)*width;
            if (!type || (exported && !(get(f,p)&1)))
                break;
            if (type == 255 && u16(f,p+1) != 0x3fcd)
                break;
            *seg = type == 255 ? get(f,p+3) : type;
            *off = u16(f,p+(type == 255 ? 4 : 1));
            if (*seg && *seg <= n->nseg && *off < n->segs[*seg-1].alloc)
                return 0;
            break;
        }
        p += (uint32_t)width*count;
        base += count;
    }
    return NE_FORMAT;
}

static int lookup_name(ne_bytes f, uint32_t p, uint32_t end,
    const char *name, unsigned *ordinal)
{
    *ordinal = 0;
    while (p < end) {
        unsigned len = get(f,p++), ord;
        if (!len)
            return 0;
        if (!span(p, len+2, end))
            break;
        ord = u16(f,p+len);
        if (ord && same(f,p,len,name)) {
            if (*ordinal && *ordinal != ord)
                break;
            *ordinal = ord;
        }
        p += len+2;
    }
    return NE_FORMAT;
}

int ne_find_export(const struct ne_dll *n, const char *name, unsigned ordinal,
    struct ne_addr *out)
{
    unsigned index, offset;
    if (name) {
        if (lookup_name(n->file,n->resident,n->resident_end,name,&ordinal))
            return NE_FORMAT;
        if (!ordinal && n->nonresident_end>n->nonresident &&
            lookup_name(n->file,n->nonresident,n->nonresident_end,name,&ordinal))
            return NE_FORMAT;
    }
    if (!ordinal || entry(n,ordinal,&index,&offset,1))
        return NE_IMPORT;
    out->seg = n->segs[index-1].seg;
    out->off = offset;
    return out->seg ? 0 : NE_IMPORT;
}

int ne_get_module_name(const struct ne_dll *n, char *out, unsigned cap)
{
    unsigned i, len = get(n->file,n->resident);
    uint32_t p = n->resident+1;
    if (!len || len >= cap || !span(p,len+2,n->resident_end) ||
        u16(n->file,p+len))
        return NE_FORMAT;
    for (i=0;i<len;++i)
        if (!(out[i]=get(n->file,p+i)))
            return NE_FORMAT;
    out[len]=0;
    return 0;
}

static int import_str(const struct ne_dll *n, unsigned off, char *out)
{
    uint32_t p = n->imports+off;
    unsigned len;
    if (p >= n->imports_end)
        return NE_FORMAT;
    len = get(n->file,p++);
    if (!len || len > 63 || !span(p,len,n->imports_end))
        return NE_FORMAT;
    for (off=0;off<len;++off)
        if (!(out[off]=get(n->file,p+off)))
            return NE_FORMAT;
    out[len] = 0;
    return 0;
}

int ne_get_dependency(const struct ne_dll *n,unsigned i,char *name,unsigned cap)
{
    char buf[64];
    unsigned k=0;
    if (i>=n->nmod || import_str(n,u16(n->file,n->modref+2UL*i),buf))
        return NE_FORMAT;
    while (k<cap) {
        if (!(name[k]=buf[k]))
            return 0;
        ++k;
    }
    return NE_FEATURE;
}

static unsigned getword(const struct ne_ops *v, unsigned seg, unsigned off)
{
    return v->read(seg,off) | ((unsigned)v->read(seg,off+1)<<8);
}

static void setword(const struct ne_ops *v, unsigned seg, unsigned off,
    unsigned val)
{
    v->write(seg,off,val);
    v->write(seg,off+1,val>>8);
}

static int relocate(const struct ne_dll *n, const struct ne_segment_map *s,
    const struct ne_ops *v)
{
    uint32_t p = s->pos+s->size, i;
    unsigned records;
    ne_bytes f = n->file;

    if (!span(p,2,n->size))
        return NE_FORMAT;
    records = u16(f,p);
    p += 2;
    if (!span(p,(uint32_t)records*8,n->size))
        return NE_FORMAT;
    for (; records; --records,p+=8) {
        unsigned ty=get(f,p), fl=get(f,p+1), off=u16(f,p+2);
        unsigned t1=u16(f,p+4), t2=u16(f,p+6), width;
        struct ne_addr target;
        if (fl&~7 || (fl&3)==3)
            return NE_FEATURE;
        switch (ty) {
        case 0: width=1; break;
        case 2: case 5: width=2; break;
        case 3: width=4; break;
        default: return NE_FEATURE;
        }
        if (!(fl&3)) {
            if (t1==255 && entry(n,t2,&t1,&t2,0))
                return NE_FORMAT;
            if (!t1 || t1>n->nseg || (ty!=2 && t2>=n->segs[t1-1].alloc))
                return NE_FORMAT;
            target.seg=n->segs[t1-1].seg;
            target.off=t2;
        } else {
            char module[64], sym[64];
            int named=(fl&3)==2;
            if (!t1 || t1>n->nmod ||
                import_str(n,u16(f,n->modref+(t1-1)*2),module) ||
                (named && import_str(n,t2,sym)))
                return NE_FORMAT;
            if (!v->find || v->find(module,named?sym:0,named?0:t2,&target))
                return NE_IMPORT;
        }
        if ((fl&4) || off != 0xffff) {
            /* Follow original file links, not already-relocated words. Bound
             * the chain; failure rolls the whole loaded image back. */
            for (i=0;;++i) {
                unsigned next, add;
                if (i>s->size/2 || !span(off,(fl&4)||width>=2?width:2,s->size))
                    return NE_FORMAT;
                next=fl&4 ? 0xffff : u16(f,s->pos+off);
                add=fl&4 ? (width==1?v->read(s->seg,off):getword(v,s->seg,off)) : 0;
                if (ty==0)
                    v->write(s->seg,off,target.off+add);
                else if (ty==2)
                    setword(v,s->seg,off,target.seg+add);
                else {
                    setword(v,s->seg,off,target.off+add);
                    if (ty==3)
                        setword(v,s->seg,off+2,target.seg+
                            ((fl&4)?getword(v,s->seg,off+2):0));
                }
                if (next==0xffff)
                    break;
                off=next;
            }
        }
    }
    return 0;
}

/* Win16's exported public-data entries can contain a three-byte placeholder
 * used by stock C compilers to request the DLL's automatic data segment.
 * Bind it in the loaded image; raw DLL-to-DLL far calls do not pass our gate.
 * Leave ordinary code and explicit DGROUP-loading prologues unchanged. */
static int bind_public_data(const struct ne_dll *n,const struct ne_ops *v)
{
    uint32_t p=n->entries;
    const struct ne_segment_map *ds=&n->segs[n->ds-1];

    while (p<n->entries_end) {
        unsigned k, count=get(n->file,p++), kind, width;
        if (!count)
            return 0;
        if (p>=n->entries_end)
            return NE_FORMAT;
        kind=get(n->file,p++);
        width=kind==255 ? 6 : kind ? 3 : 0;
        if (!span(p,(uint32_t)count*width,n->entries_end))
            return NE_FORMAT;
        for (k=0;kind && k<count;++k,p+=width) {
            unsigned idx, off, prefix;
            const struct ne_segment_map *seg;
            if (!(get(n->file,p)&2))
                continue;
            idx=kind==255?get(n->file,p+3):kind;
            off=u16(n->file,p+(kind==255?4:1));
            if (!idx || idx>n->nseg)
                return NE_FORMAT;
            seg=&n->segs[idx-1];
            if ((seg->flags&1) || !span(off,3,seg->size) ||
                v->read(seg->seg,off+2)!=0x90)
                continue;
            prefix=getword(v,seg->seg,off);
            if (prefix!=0x581e && prefix!=0xd88c)
                continue;
            v->write(seg->seg,off,0xb8);
            setword(v,seg->seg,off+1,ds->seg);
        }
    }
    return NE_FORMAT;
}

void ne_unload_dll(struct ne_dll *n, const struct ne_ops *v)
{
    while (n->nseg) {
        struct ne_segment_map *s=&n->segs[--n->nseg];
        if (s->seg)
            v->release(s->seg);
    }
}

int ne_inspect(struct ne_dll *n, ne_bytes f, uint32_t size)
{
    uint32_t h;
    uint32_t p, first;
    unsigned i, align, flags, segs;
    int err=NE_FORMAT;
    memset(n,0,sizeof(*n));
    n->file=f;
    n->size=size;
    if (size<64 || size>65535 || u16(f,0)!=0x5a4d ||
        (n->base=u32(f,60))<64 || !span(n->base,64,size))
        return NE_FORMAT;
    h=n->base;
    if (u16(f,h)!=0x454e)
        return NE_FORMAT;
    n->flags=flags=u16(f,h+12);
    n->target=get(f,h+54);
    n->heap=u16(f,h+16);
    if (!(flags&0x8000) || (flags&0x286a) || n->target>2)
        return NE_FEATURE;
    segs=u16(f,h+28);
    if (!segs || segs>NE_SEG_LIMIT)
        return NE_FEATURE;
    n->nseg=segs;
    n->nmod=u16(f,h+30);
    n->ds=u16(f,h+14);
    n->initseg=u16(f,h+22);
    n->initoff=u16(f,h+20);
    align=u16(f,h+50);
    if (align>15 || n->ds>segs || n->initseg>segs || u16(f,h+34)<64)
        goto failed;
    p=n->base+u16(f,h+34);
    if (!span(p,(uint32_t)segs*8,size))
        goto failed;
    n->entries=n->base+u16(f,h+4);
    n->entries_end=n->entries+u16(f,h+6);
    n->resident=n->base+u16(f,h+38);
    n->modref=n->base+u16(f,h+40);
    n->resident_end=n->modref;
    n->imports=n->base+u16(f,h+42);
    n->nonresident=u32(f,h+44);
    if (!span(n->nonresident,u16(f,h+32),size))
        goto failed;
    n->nonresident_end=n->nonresident+u16(f,h+32);
    if (n->resident<p+segs*8 || n->resident>=n->modref ||
        !span(n->modref,(uint32_t)n->nmod*2,n->imports) ||
        n->imports>size || n->entries<n->imports || n->entries_end>size)
        goto failed;
    n->imports_end=n->entries;
    first=size;
    for (i=0;i<segs;++i,p+=8) {
        struct ne_segment_map *s=&n->segs[i];
        s->pos=(uint32_t)u16(f,p)<<align;
        s->size=s->pos ? (u16(f,p+2)?u16(f,p+2):65536UL) : 0;
        s->flags=u16(f,p+4);
        s->alloc=u16(f,p+6)?u16(f,p+6):65536UL;
        if (s->alloc<s->size)
            s->alloc=s->size;
        if (s->flags&8) { err=NE_FEATURE; goto failed; }
        if ((s->pos && (!span(s->pos,s->size,size) || s->pos<n->entries_end)) ||
            (!s->pos && (s->flags&0x100)))
            goto failed;
        if (s->pos && s->pos<first)
            first=s->pos;
    }
    if (n->entries_end>first || (n->ds && !(n->segs[n->ds-1].flags&1)) ||
        (n->initseg && ((n->segs[n->initseg-1].flags&1) ||
         n->initoff>=n->segs[n->initseg-1].size)))
        goto failed;
    return 0;
failed:
    return err;
}

int ne_load_dll(struct ne_dll *n,ne_bytes f,uint32_t size,const struct ne_ops *v)
{
    uint32_t j;
    unsigned i;
    int err=ne_inspect(n,f,size);
    if (err) {
        n->nseg=0;
        return err;
    }
    for (i=0;i<n->nseg;++i) {
        struct ne_segment_map *s=&n->segs[i];
        if (v->alloc(s->alloc,s->flags&1,&s->seg) || !s->seg) {
            err=NE_MEMORY;
            goto failed;
        }
        for (j=0;j<s->alloc;++j)
            v->write(s->seg,(uint16_t)j,j<s->size?get(f,s->pos+j):0);
    }
    for (i=0;i<n->nseg;++i)
        if ((n->segs[i].flags&0x100) && (err=relocate(n,&n->segs[i],v)))
            goto failed;
    if (n->target==2 && n->ds && (n->flags&1) &&
        (err=bind_public_data(n,v)))
        goto failed;
    return 0;
failed:
    ne_unload_dll(n,v);
    return err;
}
