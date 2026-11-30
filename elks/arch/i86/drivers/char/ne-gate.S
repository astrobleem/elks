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

ne_host_ds:
        .word 0
ne_empty:
        .byte 0
