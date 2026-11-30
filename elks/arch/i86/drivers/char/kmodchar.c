#include <linuxmt/config.h>
#include <linuxmt/errno.h>
#include <linuxmt/fs.h>
#include <linuxmt/fcntl.h>
#include <linuxmt/init.h>
#include <linuxmt/memory.h>
#include <linuxmt/mm.h>
#include <linuxmt/sched.h>
#include <kmodchar.h>
#ifdef CONFIG_KMOD_NE
#include <kmodne.h>
#endif

#include <arch/irq.h>
#include <arch/io.h>
#include <linuxmt/timer.h>
#if defined(CONFIG_ARCH_IBMPC) && defined(CONFIG_ASYNCIO)
#include <linuxmt/termios.h>
#include <linuxmt/ntty.h>
#define KMOD_MOUSE_STREAM 1
#endif

#if (!defined(CONFIG_ARCH_IBMPC) && !(defined(CONFIG_ARCH_PC98) && defined(CONFIG_CONSOLE_DIRECT))) || defined(CONFIG_286_PMODE) || defined(CONFIG_ROMCODE)
#error Experimental character modules require a supported real-mode disk kernel
#endif
#if defined(CONFIG_KMOD_LPT) && defined(CONFIG_CHAR_DEV_LP)
#error Built-in LP and the LPT module must not claim the same ports
#endif

#if defined(CONFIG_KMOD_DSP) && defined(CONFIG_CHAR_DEV_DSP)
#error Built-in and loadable Sound Blaster routes are mutually exclusive
#endif

/*
 * Only process-context file operations access this state. The single-CPU
 * real-mode kernel does not preempt these paths, and they do not sleep.
 * One reference per open file description covers duplicates and fork.
 */
static segment_s *module_text;
static module_entry_t module_read_byte;
static unsigned int module_output;
static unsigned int open_files;
#ifdef CONFIG_KMOD_STATEFUL
#include <kmodservices.h>
static segment_s *module_state;
static kmod_stateful_t module_callback;

static unsigned int __far __attribute__((__cdecl__))
sample_byte(const unsigned char __far *p)
{
    return (unsigned int)*p + 40;
}

static int stateful_read_byte(unsigned int off)
{
    struct kmod_services services;
    unsigned char v = off + 2;
    unsigned int stackseg;

    services.version = KMOD_SERVICE_ABI;
    services.bytes = sizeof(services);
    services.sample = sample_byte;
    __asm__ volatile ("movw %%ss,%0" : "=r" (stackseg));
    return module_callback((unsigned int __far *)_MK_FP(module_state->base, 0),
        (const struct kmod_services __far *)_MK_FP(stackseg, &services),
        (const unsigned char __far *)_MK_FP(stackseg, &v));
}
#endif
#if defined(CONFIG_KMOD_LPT) && defined(CONFIG_KMOD_STATEFUL)
#define KMOD_LPT_BUFFERED 1
static segment_s *lpt_state;
static kmod_lpt_buffered_t lpt_buffer;
static unsigned int lpt_port;
static unsigned char lpt_writing;
#ifdef CONFIG_KMOD_NE
static unsigned char lpt_ne, lpt_ne_budget;
#endif

/* Only the kernel chooses the BIOS-advertised device. One bounded attempt
 * under this service ABI; it is the caller, not the module, that sleeps. */
static unsigned int __far __attribute__((__cdecl__))
lpt_emit(unsigned int value)
{
    unsigned int port = lpt_port;
    unsigned char status = inb(port + 1);
    if (status == 0xff)
        return KMOD_LPT_IOERR;
    if (status & 0x20)
        return KMOD_LPT_PAPER;
    if ((status & 0x18) != 0x18)
        return KMOD_LPT_IOERR;
    if (!(status & 0x80))
        return KMOD_LPT_BUSY;
    outb(value, port);
    outb(0x0d, port + 2);
    (void)inb(port + 1);
    outb(0x0c, port + 2);
    return KMOD_LPT_SENT;
}

static int lpt_op(unsigned int op, unsigned int arg)
{
    struct kmod_lpt_services services;
    unsigned int stackseg;
#ifdef CONFIG_KMOD_NE
    if (lpt_ne) {
        int status;
        /* Permit strobes only while pumping. The kernel chooses the
         * port, limits each callback's attempts and handles any wait. */
        lpt_ne_budget = op == KMOD_LPT_PUMP ? KMOD_LPT_BATCH : 0;
        status = kmod_ne_lpt_op(op, arg);
        lpt_ne_budget = 0;
        return status;
    }
#endif
    services.version = KMOD_LPT_SERVICE_ABI;
    services.bytes = sizeof(services);
    services.emit = lpt_emit;
    __asm__ volatile ("movw %%ss,%0" : "=r" (stackseg));
    return lpt_buffer(_MK_FP(lpt_state->base, 0),
        (const struct kmod_lpt_services __far *)_MK_FP(stackseg, &services),
        op, arg);
}

static unsigned int lpt_pick_port(void)
{
    unsigned int i, p;
    for (i = 8; i < 16; i += 2) {
        p = peekw(i, 0x40);
        if (p == KMOD_LPT_PORT || p == KMOD_LPT_ALT_PORT)
            return p;
    }
    return 0;
}

#ifdef CONFIG_KMOD_NE
unsigned int __attribute__((__cdecl__)) kmod_lpt_ne_emit(unsigned int value)
{
    if (!lpt_ne_budget || value > 255)
        return KMOD_LPT_IOERR;
    --lpt_ne_budget;
    return lpt_emit(value);
}

/* Both services draw from the same attempt budget, not a byte-success
 * budget. An invalid call does not touch hardware or read the source. */
unsigned int __attribute__((__cdecl__)) kmod_lpt_ne_write(unsigned int off,
    unsigned int seg, unsigned int count)
{
    unsigned int i, status = KMOD_LPT_SENT;
    if (!count || count > lpt_ne_budget ||
        !kmod_ne_lpt_datarange(seg,off,count))
        return KMOD_LPT_REPLY(0,KMOD_LPT_IOERR);
    for (i=0; i<count; ++i) {
        --lpt_ne_budget;
        status = lpt_emit(peekb(off+i,seg));
        if (status != KMOD_LPT_SENT)
            break;
    }
    return KMOD_LPT_REPLY(i,status);
}
#endif

static size_t lpt_buffered_write(struct file *file, char *buffer, size_t count)
{
    unsigned int i, written;
    int status, error = -EIO;
    jiff_t start;
    struct wait_queue wait = {0};

    if (!count)
        return 0;
    if (count > KMOD_LPT_BATCH)
        count = KMOD_LPT_BATCH;
    if ((unsigned int)buffer > 0xffffU - count ||
        verify_area(VERIFY_READ, buffer, count))
        return -EFAULT;
    if (lpt_writing)
        return -EBUSY;
    lpt_writing = 1;
    written = 0;
    if (lpt_op(KMOD_LPT_RESET, 0))
        goto done;
    for (i = 0; i < count; ++i)
        if (lpt_op(KMOD_LPT_APPEND, get_user_char(buffer + i)))
            goto done;
    start = jiffies();
    for (;;) {
        status = lpt_op(KMOD_LPT_PUMP, 0);
        if (status != KMOD_LPT_BUSY) {
            if (status == KMOD_LPT_PAPER)
                error = -ENOSPC;
            break;
        }
        if (file->f_flags & O_NONBLOCK || jiffies() - start >= HZ) {
            error = -EAGAIN;
            break;
        }
        if (current->signal) {
            error = -EINTR;
            break;
        }
        prepare_to_wait_interruptible(&wait);
        current->timeout = jiffies() + 1;
        if (!current->timeout)
            current->timeout = 1;
        do_wait();
        current->timeout = 0;
        finish_wait(&wait);
    }
    status = lpt_op(KMOD_LPT_COUNT, 0);
    if (status >= 0 && status <= count)
        written = status;
done:
    /* Do not retain a suffix after a short write or error. User retries
     * from the reported count; close cannot silently lose accepted bytes. */
    lpt_op(KMOD_LPT_RESET, 0);
    lpt_writing = 0;
    return written ? written : error;
}
#endif

#ifdef KMOD_MOUSE_STREAM
static segment_s *mouse_text;
static module_entry_t mouse_entry;
static unsigned int mouse_flags;
static unsigned char mouse_open;
static struct wait_queue mouse_wait;
static struct termios mouse_termios;
#if defined(CONFIG_CONSOLE_DIRECT) && defined(CONFIG_KEYBOARD_SCANCODE)
#define KMOD_MOUSE_KEYBOARD 1
extern int Current_VCminor;
static int mouse_vc;
static unsigned char mouse_keys;
static volatile unsigned char key_head,key_tail;
static unsigned char key_buf[32];

/* Called by the console keyboard IRQ, only for an Alt chord. Whole
 * packets are queued or dropped together, including both click edges. */
int kmodchar_mouse_key(unsigned int scan, unsigned int vc)
{
    unsigned char x=0,y=0,b=0,h=key_head;
    unsigned int n,used=(h-key_tail)&31;
    if (!mouse_keys || !mouse_open || mouse_vc != vc)
        return 0;
    switch(scan) {
    case 0x48: y=(unsigned char)-4; break;
    case 0x50: y=4; break;
    case 0x4b: x=(unsigned char)-4; break;
    case 0x4d: x=4; break;
    case 0x39: b=0x20; break; /* Alt+Space: left click */
    case 0x1c: b=0x10; break; /* Alt+Enter: right click */
    default: return 0;
    }
    n=b?6:3;
    if (used+n>=32)
        return 1;
    key_buf[h]=0x40|b|(x>>6)|((y>>4)&12);
    key_buf[(h+1)&31]=x&63;
    key_buf[(h+2)&31]=y&63;
    if (b) {
        key_buf[(h+3)&31]=0x40;
        key_buf[(h+4)&31]=key_buf[(h+5)&31]=0;
    }
    key_head=(h+n)&31;
    wake_up(&mouse_wait);
    return 1;
}
#endif

static void mouse_tick(void *unused);
static struct timer_list mouse_timer = { .tl_function = mouse_tick };

static void mouse_tick(void *unused)
{
    if (!mouse_open)
        return;
    if (mouse_entry(KMOD_MOUSE_TICK) > 0)
        wake_up(&mouse_wait);
    mouse_timer.tl_expires = jiffies + (HZ + 39) / 40;
    add_timer(&mouse_timer);
}

#ifdef CONFIG_NO_PS2_MOUSE
static void mouse_aux_irq(int irq, struct pt_regs *regs)
{
    if (mouse_open && mouse_entry(KMOD_MOUSE_TICK) > 0)
        wake_up(&mouse_wait);
}

static int mouse_aux_open(void)
{
    flag_t flags;
    int rc;

    if (!(sys_caps & CAP_IRQ8TO15))
        return -ENODEV;
    save_flags(flags);
    clr_irq();
    rc = request_irq(12, mouse_aux_irq, INT_GENERIC);
    if (!rc) {
        rc = mouse_entry(KMOD_MOUSE_OPEN);
        if (rc) {
            free_irq(12);
            rc = rc == 1 ? -ENODEV : -EBUSY;
        } else {
            mouse_termios.c_cflag = CS8 | CREAD;
            mouse_open = 1;
        }
    }
    restore_flags(flags);
    return rc;
}
#endif

#ifdef CONFIG_NO_PS2_MOUSE
static int is_mouse_dev(dev_t dev)
{
    return MINOR(dev) == KMODCHAR_MOUSE_MINOR || MINOR(dev) == KMODCHAR_AUX_MINOR;
}
#else
#define is_mouse_dev(dev) (MINOR(dev) == KMODCHAR_MOUSE_MINOR)
#endif

static int mouse_select(struct inode *inode, struct file *file, int type)
{
    if (!is_mouse_dev(inode->i_rdev))
        return 1;   /* preserve character-module fallback readiness */
    if (type != SEL_IN)
        return 0;
    select_wait(&mouse_wait);
#ifdef KMOD_MOUSE_KEYBOARD
    if (mouse_keys)
        return key_head!=key_tail;
#endif
    return mouse_entry(KMOD_MOUSE_READY) > 0;
}
#endif

#ifdef CONFIG_KMOD_DSP
static segment_s *sound_text;
int FARPROC sb_attach_module(sb_module_entry_t entry);
int FARPROC sb_detach_module(void);
#endif
#ifdef CONFIG_KMOD_LPT
static unsigned char module_lpt;
#if defined(KMOD_LPT_BUFFERED) && defined(CONFIG_KMOD_NE)
int kmod_lpt_ne_prepare(void)
{
    unsigned int port;
    if (module_lpt || lpt_ne)
        return -EBUSY;
    port = lpt_pick_port();
    if (!port)
        return -ENODEV;
    lpt_port = port;
    lpt_ne = 1;
    return 0;
}

int kmod_lpt_ne_detach(void)
{
    if (open_files || lpt_writing)
        return -EBUSY;
    lpt_ne = 0;
    lpt_port = 0;
    return 0;
}
#endif
#endif

#ifdef CONFIG_ARCH_PC98
static unsigned char module_bell;

static void bell_off(void *unused)
{
    flag_t flags;
    save_flags(flags);
    clr_irq();
    if (module_bell)
        module_read_byte(KMOD_PC98_BEEP_OFF);
    restore_flags(flags);
}

static struct timer_list bell_timer = {
    .tl_function = bell_off
};

void kmodchar_pc98_bell(void)
{
    flag_t flags;
    save_flags(flags);
    clr_irq();
    if (module_bell) {
        del_timer(&bell_timer);
        if (module_read_byte(KMOD_PC98_BEEP_ON)) {
            bell_off(NULL);
        } else {
            bell_timer.tl_expires = jiffies + HZ / 10;
            add_timer(&bell_timer);
        }
    }
    restore_flags(flags);
}
#endif

static unsigned int read_word(const unsigned char *p)
{
    return p[0] | ((unsigned int)p[1] << 8);
}

static int load_module(void *user_arg)
{
    unsigned char header[KMODCHAR_HEADER_LEN];
    unsigned int size, entry, output, bytes;
    segment_s *text;
#ifdef CONFIG_KMOD_DSP
    int error;
#endif

    if ((unsigned int)user_arg > 0xffffU - sizeof(unsigned int) ||
        verify_area(VERIFY_READ, user_arg, sizeof(unsigned int)))
        return -EFAULT;
    bytes = get_user(user_arg);
    if (bytes <= KMODCHAR_HEADER_LEN ||
        bytes > KMODCHAR_HEADER_LEN + KMODCHAR_MAX_CODE)
        return -EINVAL;
    if ((unsigned int)user_arg > 0xffffU - bytes - sizeof(unsigned int) ||
        verify_area(VERIFY_READ, user_arg, bytes + sizeof(unsigned int)))
        return -EFAULT;
    memcpy_fromfs(header, (char *)user_arg + sizeof(unsigned int), sizeof(header));
    if (header[0] != 'K' || header[1] != 'M' ||
        header[2] != 'C')
        return -EINVAL;
    size = read_word(header + 4);
    entry = read_word(header + 6);
    output = read_word(header + 8);
    if (size != bytes - KMODCHAR_HEADER_LEN || entry >= size)
        return -EINVAL;
    if (header[3] != '4' && size > (header[3] == '5' ? KMOD_SB_MAX_CODE : 512))
        return -EINVAL;
    switch (header[3]) {
#ifdef KMOD_MOUSE_STREAM
    case '4':
        if (mouse_text)
            return -EBUSY;
        if (output != 0 && output != KMOD_MOUSE_KEYS
#ifdef CONFIG_NO_PS2_MOUSE
            && output != KMOD_MOUSE_AUX
#endif
           )
            return -EINVAL;
        break;
#endif
#ifdef CONFIG_KMOD_STATEFUL
    case '6':
        if (output != KMOD_SERVICE_ABI)
            return -EINVAL;
        break;
#endif
#ifdef KMOD_LPT_BUFFERED
    case '7':
#ifdef CONFIG_KMOD_NE
        if (lpt_ne)
            return -EBUSY;
#endif
        if (output != KMOD_LPT_SERVICE_ABI)
            return -EINVAL;
        if (!lpt_pick_port())
            return -ENODEV;
        break;
#endif
    case '1':
        if (output == 0 || output > KMODCHAR_MAX_OUTPUT)
            return -EINVAL;
        break;
#ifdef CONFIG_KMOD_LPT
    case '2':
#if defined(KMOD_LPT_BUFFERED) && defined(CONFIG_KMOD_NE)
        if (lpt_ne)
            return -EBUSY;
#endif
        /* Verify that the BIOS actually advertises the requested base. */
        if (output != KMOD_LPT_PORT && output != KMOD_LPT_ALT_PORT)
            return -EINVAL;
        if (peekw(0x0008, 0x0040) != output &&
            peekw(0x000a, 0x0040) != output &&
            peekw(0x000c, 0x0040) != output)
            return -ENODEV;
        break;
#endif
#ifdef CONFIG_KMOD_DSP
    case '5':
        if (output != KMOD_SB_ABI)
            return -EINVAL;
        if (sound_text)
            return -EBUSY;
        break;
#endif
#ifdef CONFIG_ARCH_PC98
    case 'B':
        if (output != KMOD_PC98_BEEP_PORT)
            return -EINVAL;
        break;
#endif
    default:
        return -EINVAL;
    }

    if (header[3] != '4' && header[3] != '5' && module_text)
        return -EBUSY;

    /* No process owns this segment: it survives the loader process exit. */
    text = seg_alloc((size + 15) >> 4, SEG_FLAG_KMOD);
    if (!text)
        return -ENOMEM;
    fmemcpyb(0, text->base,
        (char *)user_arg + sizeof(unsigned int) + KMODCHAR_HEADER_LEN,
        current->t_regs.ds, size);
#ifdef KMOD_MOUSE_STREAM
    if (header[3] == '4') {
        mouse_entry = (module_entry_t)_MK_FP(text->base, entry);
        mouse_flags = output;
        mouse_text = text;
        return 0;
    }
#endif
#ifdef CONFIG_KMOD_DSP
    if (header[3] == '5') {
        error = sb_attach_module((sb_module_entry_t)_MK_FP(text->base, entry));
        if (error) {
            seg_put(text);
            return error;
        }
        sound_text = text;
        return 0;
    }
#endif
#ifdef CONFIG_KMOD_STATEFUL
    if (header[3] == '6') {
        module_state = seg_alloc(1, SEG_FLAG_KMOD);
        if (!module_state) {
            seg_put(text);
            return -ENOMEM;
        }
        fmemsetb(0, module_state->base, 0, 16);
        module_callback = (kmod_stateful_t)_MK_FP(text->base, entry);
        module_output = KMOD_SERVICE_OUTPUT;
        module_text = text;
        return 0;
    }
#endif
#ifdef KMOD_LPT_BUFFERED
    if (header[3] == '7') {
        lpt_state = seg_alloc(KMOD_LPT_STATE_SIZE / 16, SEG_FLAG_KMOD);
        if (!lpt_state) {
            seg_put(text);
            return -ENOMEM;
        }
        fmemsetb(0, lpt_state->base, 0, KMOD_LPT_STATE_SIZE);
        lpt_buffer = (kmod_lpt_buffered_t)_MK_FP(text->base, entry);
        lpt_port = lpt_pick_port();
        module_lpt = 1;
        module_text = text;
        return 0;
    }
#endif
    module_read_byte = (module_entry_t)_MK_FP(text->base, entry);
#ifdef CONFIG_KMOD_LPT
    module_lpt = header[3] == '2';
#endif
    module_output = output;
    module_text = text;
#ifdef CONFIG_ARCH_PC98
    module_bell = header[3] == 'B';
#endif
    return 0;
}

static int kmodchar_ioctl(struct inode *inode, struct file *file,
    unsigned int cmd, unsigned int arg)
{
    segment_s *text;
#ifdef CONFIG_KMOD_DSP
    int error;
#endif

#ifdef KMOD_MOUSE_STREAM
    if (is_mouse_dev(inode->i_rdev)) {
        if (cmd == TCGETS)
            return verified_memcpy_tofs((char *)arg, &mouse_termios, sizeof(mouse_termios));
        if (cmd == TCSETS || cmd == TCSETSW || cmd == TCSETSF)
            return verified_memcpy_fromfs(&mouse_termios, (char *)arg, sizeof(mouse_termios));
        return -EINVAL;
    }
#endif
    if (MINOR(inode->i_rdev) != KMODCHAR_CTL_MINOR)
        return -EINVAL;
    if (!suser())
        return -EPERM;
    switch (cmd) {
#ifdef CONFIG_KMOD_NE
    case KMODNE_LOAD_FAR:
    case KMODNE_LOAD: case KMODNE_UNLOAD: case KMODNE_CALL: case KMODNE_QUERY:
#if defined(KMOD_LPT_BUFFERED)
    case KMODNE_LPT_ATTACH: case KMODNE_LPT_DETACH:
#endif
        return kmod_ne_ioctl(cmd, arg);
#endif
    case KMODCHAR_LOAD:
        return load_module((void *)arg);
    case KMODCHAR_UNLOAD:
#ifdef CONFIG_KMOD_DSP
        if (!arg && sound_text)
            return -EINVAL; /* always specify the sound slot */
        if (arg == KMOD_UNLOAD_SOUND) {
            if (!sound_text)
                return -ENODEV;
            error = sb_detach_module();
            if (error)
                return error;
            text = sound_text;
            sound_text = NULL;
            seg_put(text);
            return 0;
        }
#endif
#ifdef KMOD_MOUSE_STREAM
        if (!arg && mouse_text && module_text)
            return -EINVAL; /* caller must choose; never unload both */
        if (arg == KMOD_UNLOAD_MOUSE || (!arg && mouse_text)) {
            if (!mouse_text)
                return -ENODEV;
            if (mouse_open)
                return -EBUSY;
            text = mouse_text;
            mouse_text = NULL;
            mouse_entry = NULL;
            mouse_flags = 0;
            seg_put(text);
            return 0;
        }
#endif
        if (arg && arg != KMOD_UNLOAD_DEVICE)
            return -EINVAL;
        if (!module_text)
            return -ENODEV;
        if (open_files)
            return -EBUSY;
#ifdef CONFIG_ARCH_PC98
        if (module_bell) {
            flag_t flags;
            save_flags(flags);
            clr_irq();
            del_timer(&bell_timer);
            bell_off(NULL);
            module_bell = 0;
            restore_flags(flags);
        }
#endif
        text = module_text;
        module_text = NULL;
#ifdef CONFIG_KMOD_STATEFUL
        if (module_state) {
            seg_put(module_state);
            module_state = NULL;
            module_callback = NULL;
        }
#endif
#ifdef KMOD_LPT_BUFFERED
        if (lpt_state) {
            seg_put(lpt_state);
            lpt_state = NULL;
            lpt_buffer = NULL;
            lpt_port = 0;
        }
#endif
        module_read_byte = NULL;
        module_output = 0;
#ifdef CONFIG_KMOD_LPT
        module_lpt = 0;
#endif
        seg_put(text);
        return 0;
    default:
        return -EINVAL;
    }
}

static int kmodchar_open(struct inode *inode, struct file *file)
{
    switch (MINOR(inode->i_rdev)) {
    case KMODCHAR_CTL_MINOR:
        return suser() ? 0 : -EPERM;
#ifdef KMOD_MOUSE_STREAM
    case KMODCHAR_MOUSE_MINOR:
#ifdef CONFIG_NO_PS2_MOUSE
    case KMODCHAR_AUX_MINOR:
#endif
        if (!mouse_text)
            return -ENODEV;
        if (!(file->f_mode & FMODE_READ))
            return -EACCES;
#ifdef CONFIG_NO_PS2_MOUSE
        if ((mouse_flags == KMOD_MOUSE_AUX) !=
            (MINOR(inode->i_rdev) == KMODCHAR_AUX_MINOR))
            return -ENODEV;
        if (mouse_flags == KMOD_MOUSE_AUX) {
            if (mouse_open)
                return -EBUSY;
            return mouse_aux_open();
        }
#endif
        if (file->f_mode != FMODE_READ)
            return -EACCES;
        if (mouse_open)
            return -EBUSY;
        {
            int result=mouse_entry(KMOD_MOUSE_OPEN);
#ifdef KMOD_MOUSE_KEYBOARD
            mouse_keys=result==1 && (mouse_flags & KMOD_MOUSE_KEYS) &&
                current->tty && current->tty->minor==Current_VCminor;
            if (mouse_keys) {
                key_head=key_tail=0;
                mouse_vc=Current_VCminor;
                mouse_termios.c_cflag=B1200 | CS7 | CREAD;
                mouse_open=1;
                printk("vmouse: no mouse found; Alt+arrows, Alt+Space/Enter active\n");
                return 0;
            }
#endif
            if (result)
                return result==1?-ENODEV:-EBUSY;
        }
        mouse_termios.c_cflag = B1200 | CS7 | CREAD;
        mouse_open = 1;
        mouse_timer.tl_expires = jiffies + 1;
        add_timer(&mouse_timer);
        return 0;
#endif
    case KMODCHAR_DEV_MINOR:
        if (!module_text)
            return -ENODEV;
#ifdef CONFIG_KMOD_LPT
        if (module_lpt)
            return -ENODEV;
#endif
#ifdef CONFIG_ARCH_PC98
        if (module_bell)
            return -ENODEV;    /* only the existing console BEL controls KMCB */
#endif
        open_files++;
        return 0;
#ifdef CONFIG_KMOD_LPT
    case KMODCHAR_PRINTER_MINOR:
        if (!module_lpt
#if defined(KMOD_LPT_BUFFERED) && defined(CONFIG_KMOD_NE)
            && !lpt_ne
#endif
            )
            return -ENODEV;
        if (file->f_mode != FMODE_WRITE)
            return -EACCES;
        if (open_files)
            return -EBUSY;
        open_files++;
        return 0;
#endif
    default:
        return -ENODEV;
    }
}

static void kmodchar_release(struct inode *inode, struct file *file)
{
#ifdef KMOD_MOUSE_STREAM
    if (is_mouse_dev(inode->i_rdev)) {
        mouse_open = 0;
#ifdef CONFIG_NO_PS2_MOUSE
        if (mouse_flags == KMOD_MOUSE_AUX) {
            flag_t flags;
            save_flags(flags);
            clr_irq();
            free_irq(12);
            mouse_entry(KMOD_MOUSE_CLOSE);
            restore_flags(flags);
            return;
        }
#endif
#ifdef KMOD_MOUSE_KEYBOARD
        if (mouse_keys) {
            mouse_keys=0;
            return;
        }
#endif
        del_timer(&mouse_timer);
        mouse_entry(KMOD_MOUSE_CLOSE);
        return;
    }
#endif
    if (MINOR(inode->i_rdev) == KMODCHAR_DEV_MINOR
#ifdef CONFIG_KMOD_LPT
        || MINOR(inode->i_rdev) == KMODCHAR_PRINTER_MINOR
#endif
       )
        open_files--;
}

static size_t kmodchar_read(struct inode *inode, struct file *file, char *buffer,
    size_t count)
{
    unsigned int i;

#ifdef KMOD_MOUSE_STREAM
    if (is_mouse_dev(inode->i_rdev)) {
        int v;
        if (!count)
            return 0;
        if (count > 16)
            count = 16;
        if ((unsigned int)buffer > 0xffffU - count ||
            verify_area(VERIFY_WRITE, buffer, count))
            return -EFAULT;
        for (i = 0; i < count; ++i) {
#ifdef KMOD_MOUSE_KEYBOARD
            if(mouse_keys) {
                unsigned char t=key_tail;
                if(t==key_head)
                    break;
                v=key_buf[t];
                key_tail=(t+1)&31;
            } else
#endif
            v = mouse_entry(KMOD_MOUSE_READ);
            if (v < 0 || v > 255)
                break;
            put_user_char(v, buffer + i);
        }
        return i ? i : -EAGAIN;
    }
#endif
    if (MINOR(inode->i_rdev) != KMODCHAR_DEV_MINOR)
        return -EINVAL;
#ifdef CONFIG_KMOD_LPT
    if (module_lpt)
        return -EINVAL;
#endif
    if (file->f_pos < 0)
        return -EINVAL;
    if (file->f_pos >= module_output)
        return 0;
    if (count > module_output - (unsigned int)file->f_pos)
        count = module_output - (unsigned int)file->f_pos;
    if ((unsigned int)buffer > 0xffffU - count ||
        verify_area(VERIFY_WRITE, buffer, count))
        return -EFAULT;
#ifdef CONFIG_KMOD_STATEFUL
    if (module_state) {
        for (i = 0; i < count; ++i) {
            int value = stateful_read_byte((unsigned int)file->f_pos + i);
            if (value < 0 || value > 255)
                break;
            put_user_char(value, buffer + i);
        }
        file->f_pos += i;
        return i || !count ? i : -EIO;
    }
#endif
    for (i = 0; i < count; ++i)
        put_user_char(module_read_byte((unsigned int)file->f_pos + i), buffer + i);
    file->f_pos += count;
    return count;
}

#ifdef CONFIG_KMOD_LPT
static size_t kmodchar_write(struct inode *inode, struct file *file, char *buffer,
    size_t count)
{
    unsigned int i;
    int error;

    if (MINOR(inode->i_rdev) != KMODCHAR_PRINTER_MINOR ||
        (!module_lpt
#if defined(KMOD_LPT_BUFFERED) && defined(CONFIG_KMOD_NE)
        && !lpt_ne
#endif
        ))
        return -EINVAL;
#ifdef KMOD_LPT_BUFFERED
    if (lpt_state
#ifdef CONFIG_KMOD_NE
        || lpt_ne
#endif
        )
        return lpt_buffered_write(file, buffer, count);
#endif
    /* Limit time spent in one non-sleeping file operation. */
    if (count > 64)
        count = 64;
    if ((unsigned int)buffer > 0xffffU - count ||
        verify_area(VERIFY_READ, buffer, count))
        return -EFAULT;
    for (i = 0; i < count; ++i) {
        switch (module_read_byte(get_user_char(buffer + i))) {
        case KMOD_LPT_SENT:
            continue;
        case KMOD_LPT_BUSY:
            error = -EAGAIN;
            break;
        case KMOD_LPT_PAPER:
            error = -ENOSPC;
            break;
        default:
            error = -EIO;
            break;
        }
        return i ? i : error;
    }
    return count;
}
#endif

static struct file_operations kmodchar_fops = {
    .read = kmodchar_read,
#ifdef CONFIG_KMOD_LPT
    .write = kmodchar_write,
#endif
#ifdef KMOD_MOUSE_STREAM
    .select = mouse_select,
#endif
    .ioctl = kmodchar_ioctl,
    .open = kmodchar_open,
    .release = kmodchar_release
};

void INITPROC kmodchar_init(void)
{
    if (register_chrdev(KMOD_CHAR_MAJOR, "kmodchar", &kmodchar_fops))
        printk("kmodchar: cannot register device\n");
}
