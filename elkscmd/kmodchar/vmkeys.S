/* Explicit keyboard source for old PMR firmware with no USB presence signal. */
#include <kmodchar.h>
.arch i8086
.code16
.section .text
.ascii "KMC4"
.word end-entry, 0, KMOD_MOUSE_KEYS
entry:
  movw $1,%ax
  lret
end:
