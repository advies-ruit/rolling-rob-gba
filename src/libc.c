/* The few C library functions gcc may call on its own (struct copies,
 * zeroing) and Maxmod's calloc (only mmInitDefault uses it; main.c calls
 * mmInit with its own buffers). */
#include "gba.h"
#include <stddef.h>

void *memcpy(void *d, const void *s, size_t n)
{
    u8 *a = d;
    const u8 *b = s;
    while(n--) *a++ = *b++;
    return d;
}

void *memset(void *d, int v, size_t n)
{
    u8 *a = d;
    while(n--) *a++ = (u8)v;
    return d;
}

void *calloc(size_t n, size_t size)
{
    (void)n;
    (void)size;
    return 0;
}
