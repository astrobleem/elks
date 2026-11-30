static volatile unsigned count=7;
unsigned _far _cdecl _export Bump(void)
{
    count+=3;
    return count;
}

unsigned _far _cdecl _export _loadds Explicit(void)
{
    count+=4;
    return count;
}
