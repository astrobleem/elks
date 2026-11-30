#include <kmodchar.h>
        .section .text
        .ascii "KMC5"
        .word end-payload, 0, KMOD_SB_ABI
payload: .incbin "sbtransport.bin"
end:
