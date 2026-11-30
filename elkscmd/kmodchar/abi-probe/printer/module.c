#include <kmodchar.h>
#include <kmodservices.h>

struct batch {
    unsigned char end, sent, retries;
    unsigned char data[KMOD_LPT_BATCH];
};
typedef char fits_state[(sizeof(struct batch) <= KMOD_LPT_STATE_SIZE) ? 1 : -1];

int __far __attribute__((__cdecl__))
lpt_entry(void __far *state, const struct kmod_lpt_services __far *svc,
    unsigned int op, unsigned int arg)
{
    struct batch __far *b = state;
    unsigned int status;

    if (svc->version != KMOD_LPT_SERVICE_ABI || svc->bytes < sizeof(*svc))
        return -1;
    switch (op) {
    case KMOD_LPT_RESET:
        b->end = b->sent = b->retries = 0;
        return 0;
    case KMOD_LPT_APPEND:
        if (b->end == KMOD_LPT_BATCH)
            return -1;
        b->data[b->end++] = arg;
        return 0;
    case KMOD_LPT_COUNT:
        return b->sent;
    case KMOD_LPT_PUMP:
        while (b->sent < b->end) {
#ifdef SIMULATE_STALL
            return KMOD_LPT_BUSY;
#endif
#ifdef SIMULATE_BUSY
            /* Let the first byte actually reach LPT, then delay the rest. */
            if (b->sent == 1 && b->retries < 4) {
                ++b->retries;
                return KMOD_LPT_BUSY;
            }
#endif
            status = svc->emit(b->data[b->sent]);
            if (status != KMOD_LPT_SENT)
                return status;
            ++b->sent;
        }
        return KMOD_LPT_SENT;
    default:
        return -1;
    }
}
