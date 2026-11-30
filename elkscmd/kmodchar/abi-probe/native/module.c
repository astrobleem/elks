#include <kmodservices.h>

int __far __attribute__((__cdecl__))
stateful_entry(unsigned int __far *state,
    const struct kmod_services __far *services,
    const unsigned char __far *sample)
{
    if (services->version != KMOD_SERVICE_ABI || services->bytes < sizeof(*services))
        return -1;
    *state += services->sample(sample);
    return (unsigned char)*state;
}
