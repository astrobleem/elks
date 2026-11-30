.arch i8086
.code16
.section .provider,"ax"
.globl provider, provider_dseg
provider:
    push %ds
    .byte 0xb8
provider_dseg:
    .word 0xffff
    mov %ax,%ds
    addw $3,0
    movw 0,%ax
    pop %ds
    lret

.section .consumer,"ax"
.globl consumer, consumer_view, consumer_ord, consumer_name, consumer_host
consumer:
    push %bx
    .byte 0x9a
consumer_ord:
    .word 0xffff,0
    mov %ax,%bx
    .byte 0x9a
consumer_name:
    .word 0xffff,0
    add %ax,%bx
    add 0,%bx
    push %bx
    .byte 0x9a
consumer_host:
    .word 0xffff,0
    add $2,%sp
    mov %ax,0
    incw 2
    pop %bx
    lret
consumer_view:
    movw 2,%ax
    lret
