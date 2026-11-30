/* PMR1 shared-memory input, presented as an IntelliMouse byte stream.
 * Trusted real-mode 8086 KMC4 module, opt-in and read-only to callers. */
#include <kmodchar.h>
.arch i8086
.code16
.section .text
.ascii "KMC4"
.word text_end-text_start, handler-text_start, KMOD_MOUSE_KEYS
text_start:
rom: .word 0
epoch: .byte 0
pos: .byte 4
extra: .byte 0
last_buttons: .byte 0
bytes: .space 4
desc:
  .byte 'P','M','R','1',1,16,0x20,0x0e,64,0,1,0,0,0,0,0

handler:
  pushw %bp
  movw %sp,%bp
  pushw %bx
  pushw %si
  pushw %di
  pushw %es
  movw 6(%bp),%di
  testw %di,%di
  jnz dispatch
  call open_pmr
  jmp done
dispatch:
  xorw %ax,%ax
  cmpw $0,%cs:rom-text_start
  je empty
  call validate
  jnz invalid
  cmpb $2,%es:0x0e27
  jne invalid
  cmpw $KMOD_MOUSE_CLOSE,%di
  jne status
  movb $0,%es:0x0e27
  jmp invalid
status:
  cmpb $3,%es:0x0e24
  jne empty
  cmpb $4,%cs:pos-text_start
  jb available
  cmpb $0,%cs:extra-text_start
  jne available
  movb %es:0x0e25,%cl
  xorw %ax,%ax
  movb %es:0x0e26,%al
  cmpb $16,%cl
  jae empty
  cmpb $16,%al
  jae empty
  cmpb %cl,%al
  je empty
available:
  cmpw $KMOD_MOUSE_READ,%di
  jne ready
  xorw %bx,%bx
  movb %cs:pos-text_start,%bl
  cmpb $4,%bl
  jb read_byte
  cmpb $0,%cs:extra-text_start
  je acquire
  movb $0,%cs:extra-text_start
  andb $0x70,%cs:bytes-text_start
  movw $0,%cs:bytes-text_start+1
  andb $0x10,%cs:bytes-text_start+3
  orb $1,%cs:bytes-text_start+3
  jmp start_read
acquire:
  xorw %bx,%bx
  movb %al,%bl
  movb %al,%ch
  shlw $1,%bx
  addw %ax,%bx  /* AL = tail, AH remains zero */
  movb %es:0x0e28(%bx),%al
  movb %es:0x0e29(%bx),%ah
  movb %es:0x0e2a(%bx),%dl
  incb %ch
  andb $15,%ch
  /* Collapse an already-queued motion burst into fewer serial reads.
     Keep wheel and button edges in their original packet and position. */
  testb $0xf0,%dl
  jnz check_lease
  cmpb %cs:last_buttons-text_start,%dl
  jne check_lease
  movb $7,%dh
batch_motion:
  cmpb %cl,%ch
  je check_lease
  xorw %bx,%bx
  movb %ch,%bl
  movw %bx,%si
  shlw $1,%bx
  addw %si,%bx
  cmpb %dl,%es:0x0e2a(%bx)
  jne check_lease
  movw %ax,%si
  addb %es:0x0e28(%bx),%al
  jo undo_motion
  addb %es:0x0e29(%bx),%ah
  jo undo_motion
  incb %ch
  andb $15,%ch
  decb %dh
  jnz batch_motion
  jmp check_lease
undo_motion:
  movw %si,%ax
check_lease:
  /* Recheck this lease before acknowledging any of the packets. */
  pushw %ax
  call validate
  popw %ax
  jnz invalid

  cmpb $2,%es:0x0e27
  jne invalid
  cmpb $3,%es:0x0e24
  jne invalid
  movb %ch,%es:0x0e26
  movb %dl,%bl
  andb $7,%bl
  movb %bl,%cs:last_buttons-text_start
  movb %al,%bl
  movb %ah,%bh
  andw $0x3f3f,%ax
  movw %ax,%cs:bytes-text_start+1
  movb $6,%cl
  shrb %cl,%bl
  andb $0xc0,%bh
  movb $4,%cl
  shrb %cl,%bh
  orb %bh,%bl
  orb $0x40,%bl
  testb $1,%dl
  jz 1f
  orb $0x20,%bl
1:
  testb $2,%dl
  jz 2f
  orb $0x10,%bl
2:
  movb %bl,%cs:bytes-text_start
  movb %dl,%al
  shrb %cl,%al
  cmpb $8,%al
  jne 3f
  movb $1,%cs:extra-text_start
  movb $7,%al
  jmp 4f
3:
  negb %al
  andb $15,%al
4:
  testb $4,%dl
  jz 5f
  orb $0x10,%al
5:
  movb %al,%cs:bytes-text_start+3
start_read:
  xorw %bx,%bx
  movb %bl,%cs:pos-text_start
read_byte:
  xorw %ax,%ax
  movb %cs:bytes-text_start(%bx),%al
  incb %cs:pos-text_start
  jmp done
ready:
  movw $1,%ax
  jmp done
invalid:
  movw $0,%cs:rom-text_start
  movb $4,%cs:pos-text_start
  movb $0,%cs:extra-text_start
empty:
  xorw %ax,%ax
  cmpw $KMOD_MOUSE_READ,%di
  jne done
  decw %ax
done:
  popw %es
  popw %di
  popw %si
  popw %bx
  popw %bp
  lret

/* Ring lives in the RAM window ROM+16 KiB, at offset E20h there. */
validate:
  movw %cs:rom-text_start,%ax
  addw $0x400,%ax
  movw %ax,%es
  cmpw $0x4d50,%es:0x0e20
  jne 1f
  cmpw $0x0152,%es:0x0e22
  jne 1f
  movb %cs:epoch-text_start,%al
  cmpb %al,%es:3
  jne 1f
  cmpb %al,%es:0x0e5f
1:
  ret
open_pmr:
  xorw %dx,%dx
#ifdef PMR_QA_RAM
  movw $0x9800,%bx
#else
  movw $0xc000,%bx
#endif
scan:
  movw %bx,%es
  cmpw $0xaa55,%es:0
  jne next
  cmpb $32,%es:2
  jne next
  cmpw $0x4d50,%es:6
  jne next
  cmpw $0x4942,%es:8
  jne next
  cmpw $0x534f,%es:10
  jne next
  movw $0x3fc0,%si
  movw $(desc-text_start),%di
  movw $16,%cx
match:
  movb %es:(%si),%al
  cmpb %cs:(%di),%al
  jne next
  incw %si
  incw %di
  loop match
  testw %dx,%dx
  jnz fail
  xorw %ax,%ax
  xorw %si,%si
  movw $0x4000,%cx
sum:
  addb %es:(%si),%al
  incw %si
  loop sum
  testb %al,%al
  jnz fail
  movw %bx,%dx
next:
  addw $0x80,%bx
#ifdef PMR_QA_RAM
  cmpw $0x9880,%bx
#else
  cmpw $0xe880,%bx
#endif
  jne scan
  testw %dx,%dx
  jnz found_pmr
  movw $1,%ax
  ret
found_pmr:
  movw %dx,%cs:rom-text_start
  addw $0x400,%dx
  movw %dx,%es
  movb %es:3,%al
  movb %al,%cs:epoch-text_start
  call validate
  jnz fail
  cmpb $1,%es:0x0e24
  jne fail
  cmpb $0,%es:0x0e27
  jne fail
  movb %es:0x0e25,%al
  cmpb $16,%al
  jae fail
  cmpb %al,%es:0x0e26
  jne fail
  /* Optional attachment record, adjacent to but not inside the old ring. */
  cmpw $0x504d,%es:0x0e60
  jne lease
  movb %cs:epoch-text_start,%al
  cmpb %al,%es:0x0e62
  jne lease
  cmpb $0x80,%es:0x0e63
  jne lease
  movw $0,%cs:rom-text_start
  movw $1,%ax
  ret
lease:
  movb $4,%cs:pos-text_start
  movb $0,%cs:extra-text_start
  movb $0,%cs:last_buttons-text_start
  movb $2,%es:0x0e27
  xorw %ax,%ax
  ret
fail:
  movw $0,%cs:rom-text_start
  movw $2,%ax
  ret
text_end:
