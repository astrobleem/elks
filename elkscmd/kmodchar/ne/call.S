.arch i8086
.code16
.text
.globl call_ne
call_ne:
    push %bp
    mov %sp,%bp
    push %ds
    mov 8(%bp),%ax
    mov %ax,%ds
    lcall *4(%bp)
    pop %ds
    pop %bp
    ret
