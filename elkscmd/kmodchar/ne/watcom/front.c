extern unsigned __far __cdecl Bump(void);
extern unsigned __far __cdecl Explicit(void);
extern unsigned __far __cdecl Inc(unsigned);
static volatile unsigned series = 4;

unsigned __far __cdecl __export ByName(void)
{
    series += Bump();
    return Inc(series);
}

unsigned __far __cdecl __export ByOrdinal(void)
{
    series += Explicit();
    return series;
}
