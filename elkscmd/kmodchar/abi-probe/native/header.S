#include <kmodservices.h>
        .section .text
        .ascii "KMC6"
        .word end-payload, 0, KMOD_SERVICE_ABI
payload: .incbin "native-callback.bin"
end:
