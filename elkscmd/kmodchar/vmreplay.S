/* Synthetic KMC4 producer for emulator tests only. */
#include <kmodchar.h>
.arch i8086
.code16
.section .text
.ascii "KMC4"
.word text_end-text_start, handler-text_start, 0
text_start:
tick: .word 0
head: .byte 0
tail: .byte 0
packets:
    .byte 0x40, 4, 2
    .byte 0x60, 0, 0
    .byte 0x40, 0, 0
    .byte 0x40, 0, 0, 1, 0x40, 0, 0, 1   /* down, down */
    .byte 0x40, 0, 0, 0x0f, 0x40, 0, 0, 0x0f
handler:
    pushw %bp
    movw %sp,%bp
    pushw %bx
    movw 6(%bp),%bx
    xorw %ax,%ax
    cmpw $KMOD_MOUSE_OPEN,%bx
    jne 1f
    movw %ax,%cs:tick-text_start
    movb %al,%cs:head-text_start
    movb %al,%cs:tail-text_start
    jmp 6f
1:  cmpw $KMOD_MOUSE_CLOSE,%bx
    je 6f
    cmpw $KMOD_MOUSE_TICK,%bx
    jne 3f
    incw %cs:tick-text_start
    cmpw $160,%cs:tick-text_start
    jne 2f
    movb $9,%cs:head-text_start
2:  cmpw $320,%cs:tick-text_start
    jne 7f
    movb $17,%cs:head-text_start
7:  cmpw $540,%cs:tick-text_start
    jne 3f
    movb $25,%cs:head-text_start
3:  xorw %ax,%ax
    movb %cs:tail-text_start,%al
    cmpw $KMOD_MOUSE_READ,%bx
    je 4f
    cmpb %cs:head-text_start,%al
    movw $0,%ax
    jae 6f
    incw %ax
    jmp 6f
4:  cmpb %cs:head-text_start,%al
    jb 5f
    movw $-1,%ax
    jmp 6f
5:  movw %ax,%bx
    incb %cs:tail-text_start
    movb %cs:packets-text_start(%bx),%al
6:  popw %bx
    popw %bp
    lret
text_end:
