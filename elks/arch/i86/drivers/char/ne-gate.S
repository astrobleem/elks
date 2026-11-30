#include <linuxmt/config.h>
/*
 * Keep SS on the kernel stack; change only DS to the DLL's DGROUP.
 * On a call back into the kernel, the service stub reloads kernel DS
 * before entering C and restores DLL DS before the far return.
 *
 * The saved kernel DS word lives in CS so either side can access it.
 * It belongs to one active invocation: no sleeping, IRQ entry, or
 * nested kernel-to-DLL calls. See the executing guard in kmodne.c.
 */
        .arch i8086
        .code16
        .text
        .globl kmod_ne_invoke
kmod_ne_invoke:
        pushw %bp
        movw %sp,%bp
        pushw %ds
        pushw %es
        pushw %si
        pushw %di
        movw %ds,%cs:ne_host_ds
        movw 8(%bp),%ax
        movw %ax,%ds
        lcall *4(%bp)
        popw %di
        popw %si
        popw %es
        popw %ds
        popw %bp
        ret

        /* Supported Win16 LibEntry: DI = slot handle, CX = no local
         * heap, ES:SI = empty command line. AX zero means init failed. */
        .globl kmod_ne_init
kmod_ne_init:
        pushw %bp
        movw %sp,%bp
        pushw %ds
        pushw %es
        pushw %si
        pushw %di
        movw %ds,%cs:ne_host_ds
        movw 8(%bp),%ax
        movw %ax,%ds
        movw 10(%bp),%di
        xorw %cx,%cx
        pushw %cs
        popw %es
        movw $ne_empty,%si
        lcall *4(%bp)
        popw %di
        popw %si
        popw %es
        popw %ds
        popw %bp
        ret

        /* Windows Exit Procedure: pass WEP_FREE_DLL (0). Reset the
         * outgoing argument slot even if an old WEP returns with plain RETF. */
        .globl kmod_ne_wep
kmod_ne_wep:
        pushw %bp
        movw %sp,%bp
        pushw %ds
        pushw %es
        pushw %si
        pushw %di
        movw %ds,%cs:ne_host_ds
        movw 8(%bp),%ax
        movw %ax,%ds
        xorw %ax,%ax
        pushw %ax
        lcall *4(%bp)
        leaw -8(%bp),%sp
        popw %di
        popw %si
        popw %es
        popw %ds
        popw %bp
        ret

        /* FAR C caller frame: saved BP, return IP:CS, one word argument.
         * The kernel implementation is a near C call. */
        .globl kmod_ne_inc
kmod_ne_inc:
        pushw %bp
        movw %sp,%bp
        pushw %ds
        pushw %es
        movw %cs:ne_host_ds,%ds
        pushw 6(%bp)
        call kmod_ne_inc_impl
        addw $2,%sp
        popw %es
        popw %ds
        popw %bp
        lret

#if defined(CONFIG_KMOD_LPT) && defined(CONFIG_KMOD_STATEFUL)
        /* The device callback has two cdecl words (op, value), pushed
         * right to left. The caller removes them after the far call. */
        .globl kmod_ne_invoke_lpt
kmod_ne_invoke_lpt:
        pushw %bp
        movw %sp,%bp
        pushw %ds
        pushw %es
        pushw %si
        pushw %di
        movw %ds,%cs:ne_host_ds
        movw 8(%bp),%ax
        movw %ax,%ds
        pushw 12(%bp)
        pushw 10(%bp)
        lcall *4(%bp)
        addw $4,%sp
        popw %di
        popw %si
        popw %es
        popw %ds
        popw %bp
        ret

        .globl kmod_ne_lpt_emit_gate
kmod_ne_lpt_emit_gate:
        pushw %bp
        movw %sp,%bp
        pushw %ds
        pushw %es
        movw %cs:ne_host_ds,%ds
        pushw 6(%bp)
        call kmod_lpt_ne_emit
        addw $2,%sp
        popw %es
        popw %ds
        popw %bp
        lret

        /* LPTWRITE1 (far data pointer, count): offset then segment
         * at +6/+8, count at +10. Pass words through the kernel's
         * cdecl ABI; do not dereference a DLL address using kernel DS. */
        .globl kmod_ne_lpt_write_gate
kmod_ne_lpt_write_gate:
        pushw %bp
        movw %sp,%bp
        pushw %ds
        pushw %es
        movw %cs:ne_host_ds,%ds
        pushw 10(%bp)
        pushw 8(%bp)
        pushw 6(%bp)
        call kmod_lpt_ne_write
        addw $6,%sp
        popw %es
        popw %ds
        popw %bp
        lret

#endif
ne_host_ds:
        .word 0
ne_empty:
        .byte 0
