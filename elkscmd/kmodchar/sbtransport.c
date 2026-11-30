/* An 8086 code-only leaf. IRQ, DMA, timeouts and user buffers stay in ELKS. */
#include <kmodchar.h>

static inline unsigned char in(unsigned int port)
{
    unsigned char v;
    __asm__ volatile ("inb %%dx,%%al; outb %%al,$0x80" : "=a" (v) : "d" (port));
    return v;
}
static inline void out(unsigned int port, unsigned char v)
{
    __asm__ volatile ("outb %%al,%%dx; outb %%al,$0x80" : : "a" (v), "d" (port));
}

static __attribute__((noinline)) int probe(void);
static __attribute__((noinline)) void mix(unsigned char reg, unsigned char value);

__attribute__((__cdecl__)) __far int sb_transport(unsigned int op)
{
    unsigned int i;
    if (op == KMOD_SB_ACK) {
        for (i = 0; i < 8 && (in(0x22e) & 0x80); ++i)
            in(0x22a);
        return 0;
    }
    if (op == KMOD_SB_PROBE)
        return probe();
    if ((op & 0xff00) == KMOD_SB_TRY_WRITE) {
        if (in(0x22c) & 0x80)
            return -1;
        out(0x22c, op);
        return 0;
    }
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
    for (i = 0; i < 20000; ++i)
        if (!(in(0x22c) & 0x80))
            break;
    if (i == 20000)
        return 0;
    out(0x22c, 0xe1);
    major = version_byte();
    if (major <= 0)
        return 0;
    minor = version_byte();
    if (minor < 0)
        return 0;
    return ((unsigned int)major << 8) | (unsigned int)minor;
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
