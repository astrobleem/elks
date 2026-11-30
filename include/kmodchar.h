#ifndef ELKS_KMODCHAR_H
#define ELKS_KMODCHAR_H

#define KMODCHAR_LOAD       0x6d01
#define KMODCHAR_UNLOAD     0x6d02
#define KMODCHAR_CTL_MINOR  0
#define KMODCHAR_DEV_MINOR  1
#define KMODCHAR_MOUSE_MINOR 2
#define KMODCHAR_PRINTER_MINOR 3
#define KMODCHAR_AUX_MINOR 4
#define KMOD_UNLOAD_DEVICE 1
#define KMOD_UNLOAD_MOUSE 2
#define KMOD_MOUSE_OPEN  0
#define KMOD_MOUSE_CLOSE 1
#define KMOD_MOUSE_READY 2
#define KMOD_MOUSE_READ  3
#define KMOD_MOUSE_TICK  4
#define KMOD_MOUSE_KEYS  1  /* KMC4 flags word: fallback only on absent backend */
#define KMOD_MOUSE_AUX   2  /* raw PS/2; TICK runs on AT IRQ 12, not a timer */

#define KMODCHAR_MAX_CODE   896
#define KMODCHAR_MAX_OUTPUT 64
#define KMODCHAR_HEADER_LEN 10

#define KMOD_PC98_BEEP_PORT  0x0037
#define KMOD_PC98_BEEP_OFF   0
#define KMOD_PC98_BEEP_ON    1

#define KMOD_LPT_PORT       0x0378
#define KMOD_LPT_ALT_PORT   0x0278
#define KMOD_LPT_SENT       0
#define KMOD_LPT_BUSY       1
#define KMOD_LPT_PAPER      2
#define KMOD_LPT_IOERR      3

#define KMOD_SB_PORT        0x0220
#define KMOD_SB_IRQ         5
#define KMOD_UNLOAD_SOUND   3
#define KMOD_SB_ABI         4
#define KMOD_SB_TRY_WRITE   0x100
#define KMOD_SB_MIX_FILTER  0x200
#define KMOD_SB_MIX_DEFAULTS 0x300
#define KMOD_SB_START_SINGLE 0x400   /* low byte: time constant; argument: length */
#define KMOD_SB_START_AUTO   0x500   /* low byte: time constant; argument: half size */
#define KMOD_SB_MAX_CODE    640
#define KMOD_SB_MIX_BYPASS  1
#define KMOD_SB_MIX_SB16    2
#define KMOD_SB_DMA         1
#define KMOD_SB_PROBE       0
#define KMOD_SB_ACK         1

/*
 * KMC1: magic[4], text size, entry offset, output length (little-endian words),
 * followed by position-independent 8086 text. The entry is called far using
 * cdecl, with a word offset parameter. Return that byte (zero-extended in AX).
 * KMC2: same layout, last word is the BIOS-advertised LPT base (0x378 or 0x278). The
 * cdecl far entry takes one word (the byte to write) and returns a
 * KMOD_LPT_* result in AX. The kernel uses a one-writer file policy.
 * KMC5: same layout, last word is the Sound Blaster module ABI (KMOD_SB_ABI).
 * A cdecl far entry takes an operation word and a scalar argument word.
 * PROBE resets the DSP and returns major:minor
 * packed in AX, or zero on failure. ACK returns zero
 * and can run in interrupt context. It must not call the kernel or sleep.
 * KMCB: same layout, last word is the PC-98 system PPI control port
 * (0x37 only). cdecl far entry takes KMOD_PC98_BEEP_ON/OFF, returns zero.
 * The kernel supplies a short, fixed-duration console BEL, not raw I/O.
 * KMC4: same layout, final word flags (KMOD_MOUSE_KEYS or zero). OPEN
 * returns zero for a device, one for missing, other nonzero for errors; CLOSE
 * releases input; READY is non-consuming (1 ready, 0 empty/error);
 * READ consumes one byte (0..255), or returns negative when empty.
 * TICK is a short timer or AUX IRQ callback; return 1 if input is ready.
 * AUX exposes raw PS/2 bytes on an exclusive device and requires an AT PIC.
 * Preserve DS/ES and cdecl callee-saved registers. No callbacks into the kernel,
 * blocking, IRQ registration or DMA work. This is trusted native code.
 */
#ifndef __ASSEMBLER__
#ifdef __KERNEL__
#if defined(CONFIG_KMOD_CHAR) && defined(CONFIG_ARCH_IBMPC) && defined(CONFIG_ASYNCIO) && defined(CONFIG_CONSOLE_DIRECT)
int kmodchar_mouse_key(unsigned int scan, unsigned int vc);
#endif
typedef __attribute__((__cdecl__)) __far int (*module_entry_t)(unsigned int);
#ifdef CONFIG_KMOD_DSP
typedef __attribute__((__cdecl__)) __far int (*sb_module_entry_t)(unsigned int, unsigned int);
#endif
#if defined(CONFIG_ARCH_PC98) && defined(CONFIG_KMOD_CHAR)
void kmodchar_pc98_bell(void);
#endif
#endif

struct kmodchar_upload {
    unsigned int bytes;
    unsigned char image[KMODCHAR_HEADER_LEN + KMODCHAR_MAX_CODE];
};

#endif

#endif
