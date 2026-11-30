#ifndef ELKS_KMODLPT_H
#define ELKS_KMODLPT_H

#define KMOD_LPT_SERVICE_ABI 1
#define KMOD_LPT_BATCH      16
#define KMOD_LPT_SENT       0
#define KMOD_LPT_BUSY       1
#define KMOD_LPT_PAPER      2
#define KMOD_LPT_IOERR      3

/* ELKS.LPTWRITE1: far cdecl (const byte far *source, unsigned count).
 * During PUMP only: 1..16 bytes from the printer DLL's own DGROUP.
 * AX low byte = accepted prefix, AX high byte = KMOD_LPT_* status
 * of the first unaccepted byte (or SENT if all were accepted).
 * Bad spans or exhausted budget return IOERR with no I/O. */
#define KMOD_LPT_REPLY(n,s) ((unsigned)(n) | ((unsigned)(s)<<8))
#define KMOD_LPT_ACCEPTED(r) ((r)&255)
#define KMOD_LPT_STATUS(r) ((unsigned)(r)>>8)

#define KMOD_LPT_STATE_SIZE 32
#define KMOD_LPT_RESET      0
#define KMOD_LPT_APPEND     1
#define KMOD_LPT_PUMP       2
#define KMOD_LPT_COUNT      3

#endif
