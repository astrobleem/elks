/* AT auxiliary mouse, raw PS/2 bytes. Runs only with the built-in
 * driver omitted. CS-relative state; ELKS owns IRQ12 and wakeups. */
#include <kmodchar.h>
.arch i8086
.code16
.section .text
.ascii "KMC4"
.word end-base, entry-base, KMOD_MOUSE_AUX
base:
oldctl: .byte 0
head: .byte 0
tail: .byte 0
packet_len: .byte 0
packet: .space 3
queue: .space 32

entry:
  pushw %bp
  movw %sp,%bp
  pushw %bx
  movw 6(%bp),%ax
  cmpw $KMOD_MOUSE_OPEN,%ax
  je open
  cmpw $KMOD_MOUSE_CLOSE,%ax
  je close
  cmpw $KMOD_MOUSE_TICK,%ax
  je tick
  cmpw $KMOD_MOUSE_READ,%ax
  je read
ready:
  xorw %ax,%ax
  movb %cs:head-base,%bl
  cmpb %cs:tail-base,%bl
  je done
  incw %ax
done:
  popw %bx
  popw %bp
  lret

tick:
  movw $32,%cx
1:
  inb $0x64,%al
  andb $0x21,%al
  cmpb $0x21,%al
  jne ready
  inb $0x60,%al
  xorw %bx,%bx
  movb %cs:packet_len-base,%bl
  testb %bl,%bl
  jnz 3f
  testb $8,%al             /* PS/2 movement header */
  jz 2f
3:
  movb %al,%cs:packet-base(%bx)
  incb %bl
  cmpb $3,%bl
  jb 4f
  movb $0,%cs:packet_len-base
  movb %cs:head-base,%bl
  movb %bl,%dl
  subb %cs:tail-base,%dl
  andb $31,%dl
  cmpb $28,%dl
  ja 2f                    /* discard complete packet on overflow */
  movw %cx,%dx
  movw $3,%cx
  pushw %si
  xorw %si,%si
5:
  movb %cs:packet-base(%si),%al
  movb %al,%cs:queue-base(%bx)
  incb %bl
  andb $31,%bl
  incw %si
  loop 5b
  movb %bl,%cs:head-base
  popw %si
  movw %dx,%cx
  jmp 2f
4:
  movb %bl,%cs:packet_len-base
2:
  loop 1b
  jmp ready

read:
  xorw %bx,%bx
  movb %cs:tail-base,%bl
  movw $-1,%ax
  cmpb %cs:head-base,%bl
  je done
  xorw %ax,%ax
  movb %cs:queue-base(%bx),%al
  incb %bl
  andb $31,%bl
  movb %bl,%cs:tail-base
  jmp done

open:
  /* Do not drain pending keyboard bytes. Refuse busy controller. */
  inb $0x64,%al
  testb $3,%al
  jnz busy
  movb $0x20,%ah
  call command
  jc busy
  call output
  jc busy
  movb %al,%cs:oldctl-base
  movb $0,%cs:head-base
  movb $0,%cs:tail-base
  movb $0,%cs:packet_len-base
  movb $0xa8,%ah
  call command
  jc rollback
  movb $0xf4,%bl
  call aux
  jc rollback
  movb %cs:oldctl-base,%bl
  andb $0xdf,%bl
  orb $0x02,%bl
  call control
  jc rollback
  xorw %ax,%ax
  jmp done
rollback:
  call stop
busy:
  movw $2,%ax
  jmp done

close:
  call stop
  xorw %ax,%ax
  jmp done

stop:
  movb $0xf5,%bl
  call aux
  movb %cs:oldctl-base,%bl
  jmp control

/* Wait for input buffer (command/data accept) without reading output. */
input:
  movw $320,%cx
1:
  inb $0x64,%al
  testb $2,%al
  jz 2f
  loop 1b
  stc
  ret
2:
  clc
  ret
command:
  call input
  jc 1f
  movb %ah,%al
  outb %al,$0x64
1:
  ret
data:
  call input
  jc 1f
  movb %bl,%al
  outb %al,$0x60
1:
  ret
control:
  movb $0x60,%ah
  call command
  jc 1f
  call data
1:
  ret

/* Read the controller response, not an AUX byte. */
output:
  movw $2000,%cx
1:
  inb $0x64,%al
  testb $1,%al
  jnz 2f
  loop 1b
  stc
  ret
2:
  testb $0x20,%al
  jnz 3f
  inb $0x60,%al
  clc
  ret

3:
  stc
  ret

aux:
  movb $0xd4,%ah
  call command
  jc 2f
  call data
  jc 2f
  movw $2000,%cx
1:
  inb $0x64,%al
  andb $0x21,%al
  cmpb $0x21,%al
  je 3f
  testb $1,%al
  jnz 4f                  /* leave keyboard byte for IRQ1 */
  loop 1b
4:
  stc
2:
  ret
3:
  inb $0x60,%al
  cmpb $0xfa,%al
  jne 4b
  clc
  ret
end:
