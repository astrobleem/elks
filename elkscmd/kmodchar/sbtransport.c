/* An 8086 code-only DSP leaf. DMA, IRQ ownership and user buffers stay in ELKS. */
#define __LIBC__
#include <linuxmt/types.h>
#include <kmodchar.h>
#include <arch/audio-sb.h>

static inline unsigned char in(unsigned int port)
{
    unsigned int v; /* Force AX: ia16 can otherwise allocate AH for a byte. */
    __asm__ volatile ("inb %%dx,%%al; outb %%al,$0x80" : "=a" (v) : "d" (port));
    return v;
}
static inline void out(unsigned int port, unsigned char v)
{
    __asm__ volatile ("outb %%al,%%dx; outb %%al,$0x80" : : "a" ((unsigned int)v), "d" (port));
}

static __attribute__((noinline)) int probe(void);
static __attribute__((noinline)) int try_cmd(unsigned char byte);
static __attribute__((noinline)) int cmd(unsigned char byte);
static __attribute__((noinline)) int start(unsigned int op, unsigned int len);
static __attribute__((noinline)) void mix(unsigned char reg, unsigned char value);

__attribute__((__cdecl__)) __far int sb_transport(unsigned int op, unsigned int arg)
{
    unsigned int i;
    if (op == KMOD_SB_ACK) {
        for (i = 0; i < 8 && (in(0x22e) & 0x80); ++i)
            in(0x22a);
        return 0;
    }
    if (op == KMOD_SB_PROBE)
        return probe();
    if ((op & 0xfe00) == KMOD_SB_START_SINGLE)
        return start(op, arg);
    if ((op & 0xff00) == KMOD_SB_TRY_WRITE)
        return try_cmd(op);
    if ((op & ~3U) == KMOD_SB_MIX_DEFAULTS) {
        unsigned char level = (op & KMOD_SB_MIX_SB16) ? 0xbb : 0xaa;
        mix(0x22, level);
        mix(0x04, level);
        mix(0x26, 0);
        mix(0x0a, 0);
        mix(0x28, 0);
        mix(0x2e, 0);
    } else if ((op & ~3U) != KMOD_SB_MIX_FILTER)
        return -2;
    mix(0x0e, (op & KMOD_SB_MIX_BYPASS) ? 0x20 : 0);
    return 0;
}

/* Probe runs in process context with the DSP IRQ masked. Polls are bounded
 * independently of the timer and use the same I/O recovery as the DSP path. */
static int version_byte(void)
{
    unsigned int n;
    for (n = 0; n < 20000; ++n)
        if (in(0x22e) & 0x80)
            return in(0x22a);
    return -1;
}

static int probe(void)
{
    unsigned int i;
    int major, minor;
    out(0x226, 1);
    for (i = 0; i < 200; ++i)
        in(0x61);
    out(0x226, 0);
    for (i = 0; i < 500; ++i) {
        if ((in(0x22e) & 0x80) && in(0x22a) == 0xaa)
            break;
    }
    if (i == 500)
        return 0;
    if (cmd(DSP_GET_VERSION))
        return 0;
    major = version_byte();
    if (major <= 0)
        return 0;
    minor = version_byte();
    if (minor < 0)
        return 0;
    return ((unsigned int)major << 8) | (unsigned int)minor;
}

static int try_cmd(unsigned char byte)
{
    if (in(KMOD_SB_PORT + SB_WRITE_DATA) & 0x80)
        return -1;
    out(KMOD_SB_PORT + SB_WRITE_DATA, byte);
    return 0;
}

/* A bounded readiness poll in process context, never used by IRQ ACK. */
static int cmd(unsigned char byte)
{
    unsigned int n;
    for (n = 0; n < 20000; ++n)
        if (!try_cmd(byte))
            return 0;
    return -1;
}

static int start(unsigned int op, unsigned int len)
{
    unsigned int automatic = op & 0x100;
    if (!len || len > SB_BUFSIZE)
        return -1;
    --len;
    if (cmd(DSP_SET_RATE) || cmd(op) || cmd(automatic ? DSP_DMA_BLKSIZE : DSP_DMA_OUT_8) ||
        cmd(len) || cmd(len >> 8))
        return -1;
    if (automatic) {
        if (cmd(DSP_DMA_OUT_8AI))
            return -1;
        (void)cmd(DSP_SPEAKER_ON);
    }
    return 0;
}

static void mix(unsigned char reg, unsigned char value)
{
    unsigned int i;
    out(0x224, reg);
    for (i = 0; i < 1200; ++i)
        in(0x61);
    out(0x225, value);
    for (i = 0; i < 1200; ++i)
        in(0x61);
}
