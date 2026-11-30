#include <linuxmt/config.h>
/* Real-mode, syscall context only. No reentry, IRQ entry, or sleeping DLLs. */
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

#endif
ne_host_ds:
        .word 0
ne_empty:
        .byte 0
