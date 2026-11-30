#include "KMODLPT.H"

/* Two equivalent drivers: by default use the original per-byte import;
 * with LPT_BULK send a bounded span of the DLL's own queue in one call. */
#ifdef LPT_BULK
extern unsigned _far _cdecl WriteSpan(const unsigned char _far *, unsigned);
#else
extern unsigned _far _cdecl Emit(unsigned);
#endif
#ifdef LPT_GATE_AUDIT
static unsigned calls, busy, partial;
unsigned _far _cdecl _export GateCalls(void) { return calls; }
unsigned _far _cdecl _export BusyCalls(void) { return busy; }
unsigned _far _cdecl _export ShortBusy(void) { return partial; }
static void record(unsigned status,unsigned n)
{
    ++calls;
    if (status==KMOD_LPT_BUSY) {
        ++busy;
        if (n) ++partial;
    }
}
#else
#define record(status,n) ((void)0)
#endif
static unsigned char queue[KMOD_LPT_BATCH];
static unsigned used, sent;

int _far _cdecl _export LptOp1(unsigned op,unsigned value)
{
    unsigned rc;
    switch (op) {
    case KMOD_LPT_RESET:
        sent=used=0;
        return 0;
    case KMOD_LPT_APPEND:
        if (used>=sizeof(queue) || value>255)
            return -1;
        queue[used++]=(unsigned char)value;
        return 0;
    case KMOD_LPT_COUNT:
        return sent;
    case KMOD_LPT_PUMP:
#ifdef LPT_BULK
        if (sent==used)
            return 0;
        rc=WriteSpan(queue+sent,used-sent);
        record(KMOD_LPT_STATUS(rc),KMOD_LPT_ACCEPTED(rc));
        /* The prefix may already be on paper when the next byte is busy.
         * Advance even on a short result; never retransmit that prefix. */
        sent+=KMOD_LPT_ACCEPTED(rc);
        return KMOD_LPT_STATUS(rc);
#else
        while (sent<used) {
            rc=Emit(queue[sent]);
            record(rc,0);
            if (rc)
                return rc;
            ++sent;
        }
        return 0;
#endif
    }
    return -1;
}

/* A direct call cannot strobe the port, even with this DLL attached. */
unsigned _far _cdecl _export CheckGate(void)
{
#ifdef LPT_BULK
    return KMOD_LPT_STATUS(WriteSpan(queue,1));
#else
    return Emit('!');
#endif
}
