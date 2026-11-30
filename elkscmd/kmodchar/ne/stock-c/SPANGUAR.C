/* Regression fixture only. Probe range and budget checks during an actual
 * PUMP, when both services can strobe. The spool must still exactly match
 * PRINTER's output. Every invalid request must fail before consuming budget. */
#define LPT_BULK
#define LptOp1 DriverOp
#include "PRINTER.C"
#undef LptOp1
extern unsigned _far _cdecl Emit(unsigned);
#define REFUSED KMOD_LPT_REPLY(0,KMOD_LPT_IOERR)

static unsigned checked;
unsigned _far _cdecl _export GuardPass(void) { return checked; }

int _far _cdecl _export LptOp1(unsigned op,unsigned value)
{
    const unsigned char _far *p=queue;
    unsigned long dg=(unsigned long)p & 0xffff0000UL;
    unsigned i,r,rc;
    if (checked==2)
        return KMOD_LPT_IOERR;
    if (checked || op!=KMOD_LPT_PUMP || used!=KMOD_LPT_BATCH)
        return DriverOp(op,value);

    checked=2;
    if (WriteSpan(p,0)!=REFUSED || WriteSpan(p,KMOD_LPT_BATCH+1)!=REFUSED ||
        WriteSpan((const unsigned char _far *)CheckGate,1)!=REFUSED ||
        WriteSpan((const unsigned char _far *)(dg | 0xfffe),3)!=REFUSED ||
        WriteSpan((const unsigned char _far *)(dg | 0x7000),1)!=REFUSED)
        return KMOD_LPT_IOERR;
    /* Spend exactly 16 attempts, counting BUSY too. Alternate the
     * imports and advance only on success, so the test cannot duplicate
     * data just because a real Centronics device is busy. */
    for (i=0;i<KMOD_LPT_BATCH;++i) {
        if (!(i&1)) {
            rc=Emit(queue[sent]);
            if (!rc) ++sent;
        } else {
            r=WriteSpan(queue+sent,1);
            rc=KMOD_LPT_STATUS(r);
            if (KMOD_LPT_ACCEPTED(r)!=(rc==0)) return KMOD_LPT_IOERR;
            sent+=KMOD_LPT_ACCEPTED(r);
        }
        if (rc>KMOD_LPT_BUSY) return KMOD_LPT_IOERR;
        if (!i && WriteSpan(p,KMOD_LPT_BATCH)!=REFUSED)
            return KMOD_LPT_IOERR;
    }
    if (WriteSpan(p,1)!=REFUSED || Emit('!')!=KMOD_LPT_IOERR)
        return KMOD_LPT_IOERR;
    checked=1;
    return sent==used ? KMOD_LPT_SENT : KMOD_LPT_BUSY;
}
