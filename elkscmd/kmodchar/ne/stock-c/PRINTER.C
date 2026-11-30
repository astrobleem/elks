#include "KMODLPT.H"

/* Version 1 imports one bounded Centronics attempt. The queue is normal
 * Microsoft C DLL data, not part of the ELKS kernel's data segment. */
extern unsigned _far _cdecl Emit(unsigned);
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
        while (sent<used) {
            rc=Emit(queue[sent]);
            if (rc)
                return rc;
            ++sent;
        }
        return 0;
    }
    return -1;
}

/* A direct call cannot strobe the port, even with this DLL attached. */
unsigned _far _cdecl _export CheckGate(void)
{
    return Emit('!');
}
