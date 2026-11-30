/* This stand-alone real-mode host service may be entered with a foreign DS.
 * Compile with -mno-callee-assume-ss-data-segment. It uses no host globals. */
unsigned int __far __attribute__((__cdecl__)) ne_service_inc(unsigned int n)
{
    return n+1;
}
