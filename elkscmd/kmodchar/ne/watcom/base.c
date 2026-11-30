static volatile unsigned series = 8;

unsigned __far __cdecl __export Bump(void)
{
    series += 3;
    return series;
}

unsigned __far __cdecl __export __loadds Explicit(void)
{
    series += 4;
    return series;
}
