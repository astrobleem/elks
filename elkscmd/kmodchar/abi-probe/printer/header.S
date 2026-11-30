#include <kmodservices.h>
        .section .text
        .ascii "KMC7"
        .word end-payload, 0, KMOD_LPT_SERVICE_ABI
payload: .incbin "printer.bin"
end:
