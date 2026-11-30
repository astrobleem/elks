static volatile unsigned count=5;
extern unsigned _far _cdecl FromOrdinal(void);
extern unsigned _far _cdecl FromName(void);
unsigned _far _cdecl _export Run(void)
{
    count+=FromOrdinal();
    count+=FromName();
    return count;
}

extern unsigned _far _cdecl FromExplicit(void);
unsigned _far _cdecl _export RunExplicit(void)
{
    count+=FromExplicit();
    return count;
}
