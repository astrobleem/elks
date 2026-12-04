/*
 * 286/386+ real -> protected mode switch and auxillary routines.
 *
 * Called as last step in gdt_init(), after GDT initialization. enable_protected_mode()
 * is passed the two lgdt/lidt operands, which are the physical addresses of
 * the GDT and IDT.
 * The GDT kernel selectors used are:
 *     SEL_KCODE = GDT[1] kernel code, base = kernel_cs << 4
 *     SEL_KDATA = GDT[2] kernel data, base = kernel_ds << 4
 * Both bases equal the kernel's real-mode segments, so the same offsets resolve
 * to the same physical addresses across the switch (CS:IP and SS:SP stay valid).
 *
 * NOTE: enters PM with interrupts OFF.  gdt_init() has filled the IDT:
 * every vector points at pm_fault_stub (report on COM1 + halt) until irq_init()
 * installs the real IRQ/syscall handlers.  ftext has its own descriptor
 * and far-call selectors.
 */
#include <arch/segment.h>

        .arch   i286, nojumps
        .code16
        .text
        .global enable_protected_mode

// void pm_enable(struct dtr *gdtr, struct dtr *idtr);
enable_protected_mode:
        push    %bp
        mov     %sp,%bp
        cli                     // no interrupts before or after the transition
        pushf                   // save flag word w/interrupts disabled

        mov     4(%bp),%bx      // bx -> gdtr { word limit; long base }
        lgdt    (%bx)
        mov     6(%bp),%bx      // bx -> idtr (empty for now)
        lidt    (%bx)

        smsw    %ax             // 286: enter PM via LMSW (no mov-to-CR0)
        or      $1,%ax          // set PE
        lmsw    %ax             // *** now in protected mode ***

        ljmp    $SEL_KCODE,$pm_cs // load CS = kernel code selector, flush prefetch
pm_cs:
        mov     $SEL_KDATA,%ax  // kernel data selector
        mov     %ax,%ds
        mov     %ax,%es
        mov     %ax,%ss         // SS base = kernel_ds<<4 (same phys as real-mode SS)

        popf                    // restore flag word, interrupts remain disabled
        pop     %bp
        ret                     // return (in PM) to gdt_init -> crt0 -> start_kernel

// Unhandled PM faults: fixed-width stubs match idt_init()'s 8-byte stride.
// Normalize the error-code slot, preserve the interrupted segment registers,
// and call the fatal C reporter on a stack in the kernel data segment.
        .balign 2
        .global pm_fault_vector
        .extern pm_exception_handler
pm_fault_vector:
        .set    fltv, 0
        .rept   32              // first 32 IDT entries report vector numbers 0..31
        // CPU exceptions with an error word already have one on the stack.
        .if fltv == 8 || (fltv >= 10 && fltv <= 14) || fltv == 17
        nop; nop
        .else
        pushw   $0
        .endif
        pushw   $fltv
        .byte   0xe9
        .word   pm_fault_common - (. + 2)
        nop
        .set    fltv, fltv + 1
        .endr
        pushw   $0
        pushw   $0x00FF         // remainder vectors >= 32 report vector 255
pm_fault_common:
        push    %es
        push    %ds
        mov     %sp,%bx
        mov     %ss,%cx
        mov     $SEL_KDATA,%ax
        mov     %ax,%ds
        cmpb    $0,pm_fault_busy
        jne     pm_fault_halt
        movb    $1,pm_fault_busy
        mov     %cx,%es         // keep the original frame accessible
        mov     %ax,%ss
        mov     $pm_fault_stack_top,%sp
        // Push the seven normalized frame words as C arguments, right to left.
        pushw   %es:12(%bx)     // FLAGS
        pushw   %es:10(%bx)     // CS
        pushw   %es:8(%bx)      // IP
        pushw   %es:6(%bx)      // error
        pushw   %es:4(%bx)      // vector
        pushw   %es:2(%bx)      // original ES
        pushw   %es:(%bx)      // original DS
        mov     %ax,%es
        call    pm_exception_handler
pm_fault_halt:
        cli
1:      hlt
        jmp     1b

        .pushsection .bss
        .balign 2
pm_fault_busy:
        .zero   2
pm_fault_stack:
        .zero   1024
pm_fault_stack_top:
        .popsection

// send AL to COM1. Used as early_putchar before console init.
        .global putc_ser
putc_ser:
        push    %ax
        push    %dx
        mov     %al,%ah
8:      mov     $0x3FD,%dx      // LSR
        inb     %dx,%al
        test    $0x20,%al       // THR empty?
        jz      8b
        mov     $0x3F8,%dx      // THR
        mov     %ah,%al
        outb    %al,%dx
        pop     %dx
        pop     %ax
        ret
